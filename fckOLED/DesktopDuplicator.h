// DXGI Desktop Duplication wrapper. GPU-resident only: no Map(), no staging, no CPU copies.
#pragma once

#include "DxContext.h"

class DesktopDuplicator {
public:
    HRESULT Init(ID3D11Device* device, IDXGIOutput1* output);
    void Destroy();

    bool Valid() const { return m_dupl != nullptr; }
    const DXGI_OUTDUPL_DESC& Desc() const { return m_desc; }

    // Returns DXGI_ERROR_WAIT_TIMEOUT when nothing new arrived (not an error).
    // On success the caller owns one acquired frame and MUST call ReleaseFrame().
    HRESULT Acquire(UINT timeoutMs, ComPtr<ID3D11Texture2D>& texture, DXGI_OUTDUPL_FRAME_INFO& info);
    void ReleaseFrame();

private:
    ComPtr<IDXGIOutputDuplication> m_dupl;
    DXGI_OUTDUPL_DESC m_desc{};
    bool m_frameHeld = false;
};

// Guarantees ReleaseFrame pairing on every exit path after a successful Acquire.
struct FrameGuard {
    DesktopDuplicator* dup;
    explicit FrameGuard(DesktopDuplicator* d) : dup(d) {}
    ~FrameGuard() { dup->ReleaseFrame(); }
    FrameGuard(const FrameGuard&) = delete;
    FrameGuard& operator=(const FrameGuard&) = delete;
};
