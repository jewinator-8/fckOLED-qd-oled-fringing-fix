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

HRESULT DesktopDuplicator::ReadChangeStats(const DXGI_OUTDUPL_FRAME_INFO& info, FrameChangeStats& stats) {
    stats = {};
    if (!m_dupl || !m_frameHeld) return E_FAIL;
    if (info.TotalMetadataBufferSize == 0) return S_FALSE;  // nothing changed

    if (m_metadata.size() < info.TotalMetadataBufferSize)
        m_metadata.resize(info.TotalMetadataBufferSize);  // only grows, never per frame

    UINT moveBytes = 0;
    FCK_RETURN_IF_FAILED(m_dupl->GetFrameMoveRects(
        static_cast<UINT>(m_metadata.size()),
        reinterpret_cast<DXGI_OUTDUPL_MOVE_RECT*>(m_metadata.data()), &moveBytes));
    stats.moveRects = moveBytes / sizeof(DXGI_OUTDUPL_MOVE_RECT);

    UINT dirtyBytes = 0;
    auto* dirty = reinterpret_cast<RECT*>(m_metadata.data() + moveBytes);
    FCK_RETURN_IF_FAILED(m_dupl->GetFrameDirtyRects(
        static_cast<UINT>(m_metadata.size()) - moveBytes, dirty, &dirtyBytes));
    stats.dirtyRects = dirtyBytes / sizeof(RECT);

    for (UINT i = 0; i < stats.dirtyRects; ++i) {
        const RECT& r = dirty[i];
        stats.dirtyPixels += static_cast<UINT64>(r.right - r.left) *
                             static_cast<UINT64>(r.bottom - r.top);
    }
    return S_OK;
}

void DesktopDuplicator::ReleaseFrame() {
    if (m_frameHeld && m_dupl) m_dupl->ReleaseFrame();
    m_frameHeld = false;
}
