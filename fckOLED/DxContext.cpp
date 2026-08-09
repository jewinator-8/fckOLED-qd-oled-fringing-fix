#include "DxContext.h"

#include <cstdarg>
#include <cstdio>

void LogLine(const wchar_t* fmt, ...) {
    wchar_t buf[512];
    va_list args;
    va_start(args, fmt);
    _vsnwprintf_s(buf, _TRUNCATE, fmt, args);
    va_end(args);
    OutputDebugStringW(buf);

    static const bool toFile = GetEnvironmentVariableW(L"FCKOLED_LOG", nullptr, 0) != 0;
    if (!toFile) return;

    wchar_t path[MAX_PATH];
    const DWORD n = GetTempPathW(MAX_PATH, path);
    if (!n || n > MAX_PATH - 16) return;
    wcscat_s(path, L"fckOLED.log");

    FILE* f = nullptr;
    if (_wfopen_s(&f, path, L"a, ccs=UTF-8") == 0 && f) {
        fputws(buf, f);
        fclose(f);
    }
}

std::wstring HrText(HRESULT hr) {
    wchar_t buf[256];
    swprintf_s(buf, L"HRESULT 0x%08X", static_cast<unsigned>(hr));
    std::wstring text = buf;

    LPWSTR sys = nullptr;
    const DWORD n = FormatMessageW(
        FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
        nullptr, static_cast<DWORD>(hr), 0, reinterpret_cast<LPWSTR>(&sys), 0, nullptr);
    if (n && sys) {
        text += L" - ";
        text += sys;
    }
    if (sys) LocalFree(sys);
    return text;
}

bool EnvFlag(const wchar_t* name) {
    return GetEnvironmentVariableW(name, nullptr, 0) != 0;
}

void FatalBox(const wchar_t* what, HRESULT hr) {
    std::wstring msg = what;
    if (hr != S_OK) {
        msg += L"\n\n";
        msg += HrText(hr);
    }
    MessageBoxW(nullptr, msg.c_str(), L"fckOLED - fatal error", MB_ICONERROR | MB_OK | MB_SETFOREGROUND);
}

HRESULT DxContext::CreateDeviceForPrimaryOutput() {
    const POINT origin{ 0, 0 };
    const HMONITOR primary = MonitorFromPoint(origin, MONITOR_DEFAULTTOPRIMARY);
    if (!primary) return E_FAIL;

    FCK_RETURN_IF_FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&m_factory)));

    // Do NOT assume adapter 0 owns the primary monitor: walk every adapter/output.
    ComPtr<IDXGIAdapter1> adapter;
    for (UINT a = 0; !m_output && m_factory->EnumAdapters1(a, &adapter) != DXGI_ERROR_NOT_FOUND; ++a) {
        ComPtr<IDXGIOutput> output;
        for (UINT o = 0; adapter->EnumOutputs(o, &output) != DXGI_ERROR_NOT_FOUND; ++o) {
            DXGI_OUTPUT_DESC desc{};
            if (SUCCEEDED(output->GetDesc(&desc)) && desc.Monitor == primary) {
                if (SUCCEEDED(output.As(&m_output))) {
                    m_adapter = adapter;
                    m_monitorRect = desc.DesktopCoordinates;
                }
                break;
            }
            output.Reset();
        }
        adapter.Reset();
    }
    if (!m_output || !m_adapter) return DXGI_ERROR_NOT_FOUND;

    // HDR / Advanced Color detection. v0.1 only handles plain SDR sRGB output.
    ComPtr<IDXGIOutput6> output6;
    if (SUCCEEDED(m_output.As(&output6))) {
        DXGI_OUTPUT_DESC1 desc1{};
        if (SUCCEEDED(output6->GetDesc1(&desc1)))
            m_advancedColor = desc1.ColorSpace != DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709;
    }

    UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
#if defined(_DEBUG)
    flags |= D3D11_CREATE_DEVICE_DEBUG;
#endif
    const D3D_FEATURE_LEVEL levels[] = { D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0 };

    // Explicit adapter => driver type MUST be UNKNOWN.
    HRESULT hr = D3D11CreateDevice(m_adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, flags,
                                   levels, ARRAYSIZE(levels), D3D11_SDK_VERSION,
                                   &m_device, nullptr, &m_context);
#if defined(_DEBUG)
    if (FAILED(hr)) {  // debug layer may be missing
        flags &= ~static_cast<UINT>(D3D11_CREATE_DEVICE_DEBUG);
        hr = D3D11CreateDevice(m_adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, flags,
                               levels, ARRAYSIZE(levels), D3D11_SDK_VERSION,
                               &m_device, nullptr, &m_context);
    }
#endif
    return hr;
}

void DxContext::LogHardwareCompositionSupport() const {
    ComPtr<IDXGIOutput6> output6;
    if (FAILED(m_output.As(&output6))) {
        LogLine(L"[fckOLED] CheckHardwareCompositionSupport: IDXGIOutput6 unavailable\n");
        return;
    }
    UINT flags = 0;
    const HRESULT hr = output6->CheckHardwareCompositionSupport(&flags);
    if (FAILED(hr)) {
        LogLine(L"[fckOLED] CheckHardwareCompositionSupport failed: %s\n", HrText(hr).c_str());
        return;
    }
    LogLine(L"[fckOLED] CheckHardwareCompositionSupport = 0x%X (fullscreen=%s windowed=%s "
            L"cursor-stretched=%s)\n",
            flags,
            (flags & DXGI_HARDWARE_COMPOSITION_SUPPORT_FLAG_FULLSCREEN) ? L"yes" : L"no",
            (flags & DXGI_HARDWARE_COMPOSITION_SUPPORT_FLAG_WINDOWED) ? L"yes" : L"no",
            (flags & DXGI_HARDWARE_COMPOSITION_SUPPORT_FLAG_CURSOR_STRETCHED) ? L"yes" : L"no");
}

HRESULT DxContext::CreateSwapChain(HWND hwnd) {
    DXGI_SWAP_CHAIN_DESC1 desc{};
    desc.Width = Width();
    desc.Height = Height();
    desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    desc.BufferCount = 2;
    desc.Scaling = DXGI_SCALING_NONE;
    desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    desc.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
    desc.Flags = DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT;

    HRESULT hr = m_factory->CreateSwapChainForHwnd(m_device.Get(), hwnd, &desc, nullptr, nullptr, &m_swapChain);
    if (FAILED(hr)) {
        desc.Flags = 0;  // waitable object unsupported here; keep going without it
        FCK_RETURN_IF_FAILED(m_factory->CreateSwapChainForHwnd(m_device.Get(), hwnd, &desc, nullptr, nullptr, &m_swapChain));
    }
    m_factory->MakeWindowAssociation(hwnd, DXGI_MWA_NO_ALT_ENTER | DXGI_MWA_NO_WINDOW_CHANGES);

    if (desc.Flags & DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT) {
        ComPtr<IDXGISwapChain2> sc2;
        if (SUCCEEDED(m_swapChain.As(&sc2))) {
            sc2->SetMaximumFrameLatency(1);
            m_waitable = sc2->GetFrameLatencyWaitableObject();
        }
    }

    ComPtr<ID3D11Texture2D> backBuffer;
    FCK_RETURN_IF_FAILED(m_swapChain->GetBuffer(0, IID_PPV_ARGS(&backBuffer)));
    // Flip-model D3D11 only exposes buffer 0 and rotates it internally, so this
    // RTV stays valid for the lifetime of the swap chain.
    return m_device->CreateRenderTargetView(backBuffer.Get(), nullptr, &m_rtv);
}

void DxContext::DestroySwapChain() {
    if (m_context) {
        m_context->OMSetRenderTargets(0, nullptr, nullptr);
        m_context->ClearState();
        m_context->Flush();
    }
    m_rtv.Reset();
    m_swapChain.Reset();
    if (m_waitable) {
        CloseHandle(m_waitable);
        m_waitable = nullptr;
    }
}

void DxContext::Destroy() {
    DestroySwapChain();
    m_context.Reset();
    m_device.Reset();
    m_output.Reset();
    m_adapter.Reset();
    m_factory.Reset();
}
