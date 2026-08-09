// fckOLED - QD-OLED green-channel fringing correction
// DxContext: primary-monitor adapter/output discovery, D3D11 device, flip-model swap chain.
#pragma once

#include <windows.h>
#include <d3d11.h>
#include <dxgi1_6.h>
#include <wrl/client.h>
#include <string>

using Microsoft::WRL::ComPtr;

#ifndef WDA_EXCLUDEFROMCAPTURE
#define WDA_EXCLUDEFROMCAPTURE 0x00000011
#endif

// --- tiny shared helpers -----------------------------------------------------

std::wstring HrText(HRESULT hr);
void FatalBox(const wchar_t* what, HRESULT hr);

// OutputDebugStringW, plus a log file in %TEMP%\fckOLED.log when the environment
// variable FCKOLED_LOG is set (used to verify sizes/HRESULTs without a debugger).
void LogLine(const wchar_t* fmt, ...);

// Development-only switches, read once at startup. Never used in normal operation.
bool EnvFlag(const wchar_t* name);

#define FCK_RETURN_IF_FAILED(expr)                 \
    do {                                           \
        const HRESULT fck_hr_ = (expr);            \
        if (FAILED(fck_hr_)) return fck_hr_;       \
    } while (0)

// -----------------------------------------------------------------------------

class DxContext {
public:
    // Finds the DXGI output whose HMONITOR is the Windows primary monitor and
    // creates the D3D11 device on the adapter that actually owns that output.
    HRESULT CreateDeviceForPrimaryOutput();

    // Flip-model swap chain for the overlay window + cached RTV.
    HRESULT CreateSwapChain(HWND hwnd);

    void DestroySwapChain();
    void Destroy();

    bool AdvancedColorActive() const { return m_advancedColor; }

    // Diagnostic: IDXGIOutput6::CheckHardwareCompositionSupport for this output.
    void LogHardwareCompositionSupport() const;

    ID3D11Device* Device() const { return m_device.Get(); }
    ID3D11DeviceContext* Context() const { return m_context.Get(); }
    IDXGIOutput1* Output() const { return m_output.Get(); }
    IDXGISwapChain1* SwapChain() const { return m_swapChain.Get(); }
    ID3D11RenderTargetView* Rtv() const { return m_rtv.Get(); }
    HANDLE FrameLatencyWaitable() const { return m_waitable; }

    const RECT& MonitorRect() const { return m_monitorRect; }
    UINT Width() const { return static_cast<UINT>(m_monitorRect.right - m_monitorRect.left); }
    UINT Height() const { return static_cast<UINT>(m_monitorRect.bottom - m_monitorRect.top); }

private:
    ComPtr<IDXGIFactory2>        m_factory;
    ComPtr<IDXGIAdapter1>        m_adapter;
    ComPtr<IDXGIOutput1>         m_output;
    ComPtr<ID3D11Device>         m_device;
    ComPtr<ID3D11DeviceContext>  m_context;
    ComPtr<IDXGISwapChain1>      m_swapChain;
    ComPtr<ID3D11RenderTargetView> m_rtv;
    HANDLE m_waitable = nullptr;
    RECT   m_monitorRect{};
    bool   m_advancedColor = false;
};
