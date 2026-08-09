#include "DesktopDuplicator.h"

HRESULT DesktopDuplicator::Init(ID3D11Device* device, IDXGIOutput1* output) {
    Destroy();

    // Preferred path: IDXGIOutput5::DuplicateOutput1 with an explicit format list.
    ComPtr<IDXGIOutput5> output5;
    if (SUCCEEDED(output->QueryInterface(IID_PPV_ARGS(&output5)))) {
        const DXGI_FORMAT formats[] = { DXGI_FORMAT_B8G8R8A8_UNORM };
        const HRESULT hr = output5->DuplicateOutput1(device, 0, ARRAYSIZE(formats), formats, &m_dupl);
        if (FAILED(hr) && hr != E_NOTIMPL && hr != E_INVALIDARG) return hr;
    }
    if (!m_dupl)
        FCK_RETURN_IF_FAILED(output->DuplicateOutput(device, &m_dupl));

    m_dupl->GetDesc(&m_desc);
    return S_OK;
}

void DesktopDuplicator::Destroy() {
    ReleaseFrame();
    m_dupl.Reset();
    m_desc = {};
}

HRESULT DesktopDuplicator::Acquire(UINT timeoutMs, ComPtr<ID3D11Texture2D>& texture, DXGI_OUTDUPL_FRAME_INFO& info) {
    if (!m_dupl) return E_FAIL;

    ComPtr<IDXGIResource> resource;
    info = {};
    const HRESULT hr = m_dupl->AcquireNextFrame(timeoutMs, &info, &resource);
    if (FAILED(hr)) return hr;

    m_frameHeld = true;
    // QueryInterface on the acquired resource - no copy, the pixels stay on the GPU.
    const HRESULT hrTex = resource.As(&texture);
    if (FAILED(hrTex)) {
        ReleaseFrame();
        return hrTex;
    }
    return S_OK;
}

void DesktopDuplicator::ReleaseFrame() {
    if (m_frameHeld && m_dupl) m_dupl->ReleaseFrame();
    m_frameHeld = false;
}
