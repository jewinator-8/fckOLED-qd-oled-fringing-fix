#include "GreenShiftRenderer.h"
#include "Shaders.h"

#include <d3dcompiler.h>

#include <cmath>
#include <cstdio>
#include <utility>

namespace {

constexpr float kEpsilon = 1e-6f;

bool NearlyEqual(float a, float b) { return std::fabs(a - b) < kEpsilon; }

// Normalized sinc: sin(pi*x)/(pi*x), 1 at x == 0.
double Sinc(double x) {
    if (std::fabs(x) < 1e-9) return 1.0;
    const double px = 3.14159265358979323846 * x;
    return std::sin(px) / px;
}

HRESULT CompileShader(const char* src, size_t len, const char* target, ID3DBlob** blob) {
    UINT flags = D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3;
#if defined(_DEBUG)
    flags |= D3DCOMPILE_DEBUG;
#endif
    ComPtr<ID3DBlob> errors;
    const HRESULT hr = D3DCompile(src, len, nullptr, nullptr, nullptr, "main", target, flags, 0, blob, &errors);
    if (FAILED(hr) && errors)
        OutputDebugStringA(static_cast<const char*>(errors->GetBufferPointer()));
    return hr;
}

}  // namespace

HRESULT GreenShiftRenderer::Init(ID3D11Device* device, ID3D11DeviceContext* context, UINT width, UINT height) {
    Destroy();
    m_device = device;
    m_context = context;
    m_width = width;
    m_height = height;

    ComPtr<ID3DBlob> blob;
    FCK_RETURN_IF_FAILED(CompileShader(kVertexShaderHlsl, sizeof(kVertexShaderHlsl) - 1, "vs_5_0", &blob));
    FCK_RETURN_IF_FAILED(m_device->CreateVertexShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr, &m_vs));

    blob.Reset();
    FCK_RETURN_IF_FAILED(CompileShader(kPixelShaderZeroHlsl, sizeof(kPixelShaderZeroHlsl) - 1, "ps_5_0", &blob));
    FCK_RETURN_IF_FAILED(m_device->CreatePixelShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr, &m_psZero));

    blob.Reset();
    FCK_RETURN_IF_FAILED(CompileShader(kPixelShaderLinearHlsl, sizeof(kPixelShaderLinearHlsl) - 1, "ps_5_0", &blob));
    FCK_RETURN_IF_FAILED(m_device->CreatePixelShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr, &m_psLinear));

    blob.Reset();
    FCK_RETURN_IF_FAILED(CompileShader(kPixelShaderCatmullHlsl, sizeof(kPixelShaderCatmullHlsl) - 1, "ps_5_0", &blob));
    FCK_RETURN_IF_FAILED(m_device->CreatePixelShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr, &m_psCatmull));

    blob.Reset();
    FCK_RETURN_IF_FAILED(CompileShader(kPixelShaderLanczosHlsl, sizeof(kPixelShaderLanczosHlsl) - 1, "ps_5_0", &blob));
    FCK_RETURN_IF_FAILED(m_device->CreatePixelShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr, &m_psLanczos));

    Params params{};
    params.shiftY = m_shift;
    params.width = m_width;
    params.height = m_height;
    ComputeLanczosCoefficients(params);

    D3D11_BUFFER_DESC cbDesc{};
    cbDesc.ByteWidth = sizeof(Params);
    cbDesc.Usage = D3D11_USAGE_DEFAULT;
    cbDesc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    const D3D11_SUBRESOURCE_DATA cbInit{ &params, 0, 0 };
    FCK_RETURN_IF_FAILED(m_device->CreateBuffer(&cbDesc, &cbInit, &m_cb));
    m_constantsDirty = false;

    // Cull NONE so the oversized fullscreen triangle never depends on winding.
    D3D11_RASTERIZER_DESC rs{};
    rs.FillMode = D3D11_FILL_SOLID;
    rs.CullMode = D3D11_CULL_NONE;
    rs.DepthClipEnable = TRUE;
    FCK_RETURN_IF_FAILED(m_device->CreateRasterizerState(&rs, &m_raster));

    m_viewport.Width = static_cast<float>(m_width);
    m_viewport.Height = static_cast<float>(m_height);
    m_viewport.MaxDepth = 1.0f;

    BindStaticState();
    return S_OK;
}

void GreenShiftRenderer::ResetFrameCache() {
    for (size_t i = 0; i < kSrvCache; ++i) {
        m_cacheTex[i].Reset();
        m_cacheSrv[i].Reset();
    }
    m_cacheCount = 0;
    m_lastSrv.Reset();
}

void GreenShiftRenderer::Destroy() {
    ResetFrameCache();
    m_copySrv.Reset();
    m_copyTexture.Reset();
    m_raster.Reset();
    m_cb.Reset();
    m_psZero.Reset();
    m_psLinear.Reset();
    m_psCatmull.Reset();
    m_psLanczos.Reset();
    m_boundPs = nullptr;
    m_vs.Reset();
    m_context.Reset();
    m_device.Reset();
}

void GreenShiftRenderer::BindStaticState() {
    if (!m_context) return;
    ID3D11Buffer* cb = m_cb.Get();
    m_context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    m_context->IASetInputLayout(nullptr);
    m_context->VSSetShader(m_vs.Get(), nullptr, 0);
    m_context->PSSetConstantBuffers(0, 1, &cb);
    m_context->RSSetState(m_raster.Get());
    m_context->RSSetViewports(1, &m_viewport);
    m_boundPs = nullptr;  // forced rebind on the next draw
}

bool GreenShiftRenderer::ZeroShiftPath() const { return NearlyEqual(m_shift, 0.0f); }

bool GreenShiftRenderer::IntegerShiftPath() const {
    return !ZeroShiftPath() && NearlyEqual(m_shift, std::round(m_shift));
}

ID3D11PixelShader* GreenShiftRenderer::ActivePixelShader() const {
    // Exact integer shifts need no interpolation at all:
    //   0  -> one Load, pixel returned untouched
    //  +-1 -> the 2-tap shader with an interpolation weight of exactly 1, i.e.
    //         green taken verbatim from the neighbouring row (2 Loads, exact).
    if (ZeroShiftPath()) return m_psZero.Get();
    if (IntegerShiftPath()) return m_psLinear.Get();

    switch (m_mode) {
    case InterpMode::CatmullRom: return m_psCatmull.Get();
    case InterpMode::Lanczos4:   return m_psLanczos.Get();
    default:                     return m_psLinear.Get();
    }
}

const wchar_t* GreenShiftRenderer::ActivePathName() const {
    if (ZeroShiftPath()) return L"zero (1 load)";
    if (IntegerShiftPath()) return L"whole-pixel row copy";
    switch (m_mode) {
    case InterpMode::CatmullRom: return L"Catmull-Rom (4 taps)";
    case InterpMode::Lanczos4:   return L"Lanczos-4 (8 taps)";
    default:                     return L"Linear (2 taps)";
    }
}

void GreenShiftRenderer::SetShift(float shiftY) {
    if (shiftY < -kMaxShift) shiftY = -kMaxShift;
    if (shiftY > kMaxShift) shiftY = kMaxShift;
    if (shiftY == m_shift) return;
    m_shift = shiftY;
    m_constantsDirty = true;  // constant buffer only - no GPU objects are rebuilt
}

void GreenShiftRenderer::SetMode(InterpMode mode) {
    if (mode == m_mode) return;
    m_mode = mode;            // shader selection only; nothing is created or destroyed
    m_constantsDirty = true;  // so the Lanczos coefficients get logged on the switch
}

void GreenShiftRenderer::SetLinearLight(bool on) {
    if (on == m_linearLight) return;
    m_linearLight = on;
    m_constantsDirty = true;  // one uniform in the constant buffer, nothing rebuilt
}

void GreenShiftRenderer::SetAntiRinging(bool on) {
    if (on == m_antiRinging) return;
    m_antiRinging = on;
    m_constantsDirty = true;
}

// Lanczos-4 fractional-delay coefficients. Runs on the CPU only when the shift
// (or the mode) changes - never per frame, never in the shader.
void GreenShiftRenderer::ComputeLanczosCoefficients(Params& params) const {
    constexpr int kA = 4;  // Lanczos radius

    const double src = -static_cast<double>(m_shift);  // desired source coord, relative to the output row
    const int first = static_cast<int>(std::floor(src)) - (kA - 1);

    double w[8]{};
    int off[8]{};
    double rawSum = 0.0;
    for (int i = 0; i < 8; ++i) {
        off[i] = first + i;
        const double d = src - off[i];
        w[i] = (std::fabs(d) < kA) ? Sinc(d) * Sinc(d / kA) : 0.0;
        rawSum += w[i];
    }

    if (std::fabs(rawSum) < 1e-9) {  // numerically degenerate: fall back to a pure copy
        for (int i = 0; i < 8; ++i) { w[i] = 0.0; off[i] = 0; }
        w[0] = 1.0;
        rawSum = 1.0;
    } else {
        for (double& v : w) v /= rawSum;  // preserve DC brightness
    }

    // The shader reuses tap 0 as the center texel for R and B, so move the tap
    // whose offset is 0 into slot 0. The 8-tap window spans [floor(src)-3,
    // floor(src)+4], which still contains 0 for every |shift| <= kMaxShift.
    int center = -1;
    for (int i = 0; i < 8; ++i)
        if (off[i] == 0) { center = i; break; }
    if (center > 0) {
        std::swap(off[0], off[center]);
        std::swap(w[0], w[center]);
    } else if (center < 0) {
        off[0] = 0;
        w[0] = 0.0;  // unreachable while the shift is clamped to +/-kMaxShift
    }

    // The anti-ringing range is the pair of rows bracketing the source position.
    // Passed explicitly rather than as tap slots, because past one pixel of shift
    // neither of them is the center row.
    const int bracketLow = static_cast<int>(std::floor(src));
    params.bracket[0] = bracketLow;
    params.bracket[1] = bracketLow + 1;

    double normSum = 0.0;
    for (int i = 0; i < 8; ++i) {
        params.offsets[i] = off[i];
        params.weights[i] = static_cast<float>(w[i]);
        normSum += w[i];
    }

    if (m_mode == InterpMode::Lanczos4 && !ZeroShiftPath() && !IntegerShiftPath()) {
        LogLine(L"[fckOLED] Lanczos4 shift=%.3f offsets=%d,%d,%d,%d,%d,%d,%d,%d "
                L"weights=%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f sum=%.6f (raw sum before "
                L"normalization %.6f)\n",
                m_shift, off[0], off[1], off[2], off[3], off[4], off[5], off[6], off[7],
                w[0], w[1], w[2], w[3], w[4], w[5], w[6], w[7], normSum, rawSum);
    }
}

void GreenShiftRenderer::UpdateConstants() {
    Params params{};
    params.shiftY = m_shift;
    params.width = m_width;
    params.height = m_height;

    // Whole-pixel shifts copy a row verbatim; running it through a decode/encode
    // round trip could only lose exactness, so linear light is skipped there.
    if (m_linearLight && !IntegerShiftPath()) params.flags |= kFlagLinearLight;
    if (m_antiRinging) params.flags |= kFlagAntiRinging;

    ComputeLanczosCoefficients(params);
    m_context->UpdateSubresource(m_cb.Get(), 0, nullptr, &params, 0, 0);
    m_constantsDirty = false;
}

HRESULT GreenShiftRenderer::SrvForFrame(ID3D11Texture2D* frame, ID3D11ShaderResourceView** srv) {
    for (size_t i = 0; i < m_cacheCount; ++i) {
        if (m_cacheTex[i].Get() == frame) {
            *srv = m_cacheSrv[i].Get();
            return S_OK;
        }
    }

    D3D11_TEXTURE2D_DESC desc{};
    frame->GetDesc(&desc);

    if (!(desc.BindFlags & D3D11_BIND_SHADER_RESOURCE)) {
        // Fallback: the duplication surface is not shader-readable on this driver,
        // so one full-resolution GPU->GPU copy per frame is unavoidable.
        if (!m_copyTexture) {
            D3D11_TEXTURE2D_DESC copyDesc = desc;
            copyDesc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
            copyDesc.MiscFlags = 0;
            copyDesc.CPUAccessFlags = 0;
            copyDesc.Usage = D3D11_USAGE_DEFAULT;
            FCK_RETURN_IF_FAILED(m_device->CreateTexture2D(&copyDesc, nullptr, &m_copyTexture));
            FCK_RETURN_IF_FAILED(m_device->CreateShaderResourceView(m_copyTexture.Get(), nullptr, &m_copySrv));
            OutputDebugStringW(L"[fckOLED] duplication surface not SRV-capable, using copy fallback\n");
        }
        m_context->CopyResource(m_copyTexture.Get(), frame);
        *srv = m_copySrv.Get();
        return S_OK;
    }

    ComPtr<ID3D11ShaderResourceView> created;
    FCK_RETURN_IF_FAILED(m_device->CreateShaderResourceView(frame, nullptr, &created));

    if (m_cacheCount == kSrvCache) {  // surfaces are not being recycled; start over
        for (size_t i = 0; i < kSrvCache; ++i) {
            m_cacheTex[i].Reset();
            m_cacheSrv[i].Reset();
        }
        m_cacheCount = 0;
    }
    m_cacheTex[m_cacheCount] = frame;
    m_cacheSrv[m_cacheCount] = created;
    ++m_cacheCount;

    *srv = created.Get();
    return S_OK;
}

void GreenShiftRenderer::Draw(ID3D11ShaderResourceView* srv, ID3D11RenderTargetView* rtv) {
    if (m_constantsDirty) UpdateConstants();

    ID3D11PixelShader* ps = ActivePixelShader();
    if (ps != m_boundPs) {
        m_context->PSSetShader(ps, nullptr, 0);
        m_boundPs = ps;
    }

    m_context->OMSetRenderTargets(1, &rtv, nullptr);
    m_context->PSSetShaderResources(0, 1, &srv);
    m_context->Draw(3, 0);  // no clear: every destination pixel is written

    ID3D11ShaderResourceView* nullSrv = nullptr;
    m_context->PSSetShaderResources(0, 1, &nullSrv);
}

HRESULT GreenShiftRenderer::Render(ID3D11Texture2D* frame, ID3D11RenderTargetView* rtv) {
    ID3D11ShaderResourceView* srv = nullptr;
    FCK_RETURN_IF_FAILED(SrvForFrame(frame, &srv));
    m_lastSrv = srv;
    Draw(srv, rtv);
    return S_OK;
}

HRESULT GreenShiftRenderer::RenderLast(ID3D11RenderTargetView* rtv) {
    if (!m_lastSrv) return E_FAIL;
    Draw(m_lastSrv.Get(), rtv);
    return S_OK;
}
