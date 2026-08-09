// One fullscreen triangle, one constant buffer, three specialized pixel shaders.
#pragma once

#include "DxContext.h"

enum class InterpMode {
    Linear = 0,      // 2 taps
    CatmullRom = 1,  // 4 green taps
    Lanczos4 = 2,    // 8 green taps, CPU-computed coefficients
};

class GreenShiftRenderer {
public:
    HRESULT Init(ID3D11Device* device, ID3D11DeviceContext* context, UINT width, UINT height);
    void Destroy();

    // Rebinds the persistent pipeline state (shaders, cbuffer, topology, raster).
    void BindStaticState();

    void SetShift(float shiftY);
    float Shift() const { return m_shift; }

    void SetMode(InterpMode mode);
    InterpMode Mode() const { return m_mode; }

    // Filter in linear light: decode sRGB per tap, filter, re-encode. The
    // physically correct domain for recombining subpixel emission.
    void SetLinearLight(bool on);
    bool LinearLight() const { return m_linearLight; }

    // Clamp the filtered green to the two rows bracketing the sample position.
    void SetAntiRinging(bool on);
    bool AntiRinging() const { return m_antiRinging; }

    // Largest shift the tap layout supports: beyond this the Lanczos window no
    // longer contains offset 0, which the shader reuses as the center texel.
    static constexpr float kMaxShift = 2.0f;

    // True while the exact one-Load reference path is in use (shift == 0).
    bool ZeroShiftPath() const;
    // True for any exact whole-pixel shift: a whole-row move needs no interpolation.
    bool IntegerShiftPath() const;
    // Name of the shader actually running right now (for logs and the status line).
    const wchar_t* ActivePathName() const;

    UINT Width() const { return m_width; }
    UINT Height() const { return m_height; }
    const D3D11_VIEWPORT& Viewport() const { return m_viewport; }

    // Steady-state path: pick/create SRV for the acquired texture, draw 3 vertices.
    HRESULT Render(ID3D11Texture2D* frame, ID3D11RenderTargetView* rtv);

    // Repaints from the surface used by the previous Render. Only valid while that
    // duplication frame is still acquired - the sole caller is the overlay's
    // first-show path, which runs inside the same tick, before ReleaseFrame.
    HRESULT RenderLast(ID3D11RenderTargetView* rtv);
    bool HasLastFrame() const { return m_lastSrv != nullptr; }

    // Drops references to duplication surfaces (call when duplication is recreated).
    void ResetFrameCache();

    bool UsingCopyFallback() const { return m_copyTexture != nullptr; }

private:
    HRESULT SrvForFrame(ID3D11Texture2D* frame, ID3D11ShaderResourceView** srv);
    // Matches the HLSL cbuffer exactly: 16 bytes of scalars, then float4 W0123,
    // W4567, int4 O0123, O4567. Only the Lanczos shader declares the tail.
    enum ParamFlags : UINT {
        kFlagLinearLight = 1,
        kFlagAntiRinging = 2,
    };

    struct Params {
        float  shiftY;
        UINT   width;
        UINT   height;
        UINT   flags;
        float  weights[8];
        INT32  offsets[8];
        INT32  bracket[4];  // [0],[1]: rows bracketing the source position
    };
    static_assert(sizeof(Params) % 16 == 0, "constant buffer must be 16-byte aligned");

    void UpdateConstants();
    ID3D11PixelShader* ActivePixelShader() const;
    void Draw(ID3D11ShaderResourceView* srv, ID3D11RenderTargetView* rtv);
    void ComputeLanczosCoefficients(Params& params) const;

    ComPtr<ID3D11Device>          m_device;
    ComPtr<ID3D11DeviceContext>   m_context;
    ComPtr<ID3D11VertexShader>    m_vs;
    ComPtr<ID3D11PixelShader>     m_psZero;
    ComPtr<ID3D11PixelShader>     m_psLinear;
    ComPtr<ID3D11PixelShader>     m_psCatmull;
    ComPtr<ID3D11PixelShader>     m_psLanczos;
    ID3D11PixelShader*            m_boundPs = nullptr;  // weak: owned by the ComPtrs above
    ComPtr<ID3D11Buffer>          m_cb;
    ComPtr<ID3D11RasterizerState> m_raster;

    // Desktop Duplication rotates a small pool of surfaces, so SRVs are cached by
    // texture pointer. This is the only place a D3D object may be created outside
    // of init, and only when a surface is seen for the first time.
    static constexpr size_t kSrvCache = 4;
    ComPtr<ID3D11Texture2D>          m_cacheTex[kSrvCache];
    ComPtr<ID3D11ShaderResourceView> m_cacheSrv[kSrvCache];
    size_t m_cacheCount = 0;

    // Only used if the duplication surface cannot be bound as a shader resource
    // directly (created once, never per frame).
    ComPtr<ID3D11Texture2D>          m_copyTexture;
    ComPtr<ID3D11ShaderResourceView> m_copySrv;

    ComPtr<ID3D11ShaderResourceView> m_lastSrv;

    D3D11_VIEWPORT m_viewport{};
    UINT  m_width = 0;
    UINT  m_height = 0;
    float m_shift = 0.597f;
    InterpMode m_mode = InterpMode::Lanczos4;
    bool  m_linearLight = false;
    bool  m_antiRinging = false;
    bool  m_constantsDirty = true;
};
