#include "App.h"

#include <cstdio>

namespace {

constexpr wchar_t kWindowClass[] = L"fckOLED_Overlay";
constexpr float   kDefaultShift = 0.597f;

// Short timeout while the settings window is open so slider dragging stays snappy.
constexpr UINT kAcquireTimeoutMs = 50;
constexpr UINT kAcquireTimeoutUiMs = 10;

// How often to retry capture while it is unavailable (locked session, etc).
constexpr ULONGLONG kRecoveryRetryMs = 500;

enum HotkeyId {
    kHotkeyUp = 1,
    kHotkeyDown,
    kHotkeyToggle,
    kHotkeyExit,
    kHotkeyTest0,
    kHotkeyTest1,
    kHotkeyTestHalf,
    kHotkeyDefault,
    kHotkeySettings,
    kHotkeyModeLinear,
    kHotkeyModeCatmull,
    kHotkeyModeLanczos,
    kHotkeyLinearLight,
    kHotkeyAntiRinging,
    kHotkeyTestPattern,
    kHotkeyLast = kHotkeyTestPattern,
};

}  // namespace

// -----------------------------------------------------------------------------
// window
// -----------------------------------------------------------------------------

LRESULT CALLBACK App::WndProcThunk(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
    App* self = reinterpret_cast<App*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lparam);
        self = static_cast<App*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }
    if (self) return self->WndProc(hwnd, msg, wparam, lparam);
    return DefWindowProcW(hwnd, msg, wparam, lparam);
}

LRESULT App::WndProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
    switch (msg) {
    case WM_NCHITTEST:
        // Secondary safeguard only. Cross-process click-through comes from
        // WS_EX_LAYERED | WS_EX_TRANSPARENT, not from this.
        return HTTRANSPARENT;

    case WM_MOUSEACTIVATE:
        return MA_NOACTIVATE;

    case WM_DISPLAYCHANGE:
        EnterRecovery(L"display change", true);
        return 0;

    case WM_HOTKEY:
        switch (static_cast<int>(wparam)) {
        case kHotkeyUp:       AdjustShift(+0.01f); break;
        case kHotkeyDown:     AdjustShift(-0.01f); break;
        case kHotkeyToggle:   SetEnabled(!m_enabled); break;
        case kHotkeyExit:     RequestQuit(); break;
        case kHotkeyTest0:    ApplyShift(0.0f); break;
        case kHotkeyTest1:    ApplyShift(1.0f); break;
        case kHotkeyTestHalf: ApplyShift(0.5f); break;
        case kHotkeyDefault:  ApplyShift(kDefaultShift); break;
        case kHotkeySettings: m_settings.Toggle(); break;
        case kHotkeyModeLinear:  SetInterpMode(InterpMode::Linear); break;
        case kHotkeyModeCatmull: SetInterpMode(InterpMode::CatmullRom); break;
        case kHotkeyModeLanczos: SetInterpMode(InterpMode::Lanczos4); break;
        case kHotkeyLinearLight: SetLinearLight(!m_linearLight); break;
        case kHotkeyAntiRinging: SetAntiRinging(!m_antiRinging); break;
        case kHotkeyTestPattern: ToggleTestPattern(); break;
        default: break;
        }
        return 0;

    case WM_DESTROY:
        m_running = false;
        PostQuitMessage(0);
        return 0;

    default:
        return DefWindowProcW(hwnd, msg, wparam, lparam);
    }
}

HRESULT App::CreateOverlayWindow(HINSTANCE instance) {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = &App::WndProcThunk;
    wc.hInstance = instance;
    wc.lpszClassName = kWindowClass;
    wc.hCursor = nullptr;
    wc.hbrBackground = nullptr;
    if (!RegisterClassExW(&wc)) return HRESULT_FROM_WIN32(GetLastError());

    const RECT& r = m_dx.MonitorRect();

    // WS_EX_LAYERED | WS_EX_TRANSPARENT with LWA_ALPHA 255: fully opaque, and the
    // only thing that makes a window click-through for OTHER processes.
    //
    // A plain opaque WS_DISABLED window was measured as an alternative, on the
    // theory that a layered window might be denied the efficient presentation
    // path. Both claims turned out to be false: the disabled window swallowed
    // input at all five probe points (WindowFromPoint returned the overlay), and
    // the layered window already presents as Hardware: Independent Flip, exactly
    // like the non-layered one. Layered stays.
    m_hwnd = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_LAYERED | WS_EX_TRANSPARENT,
        kWindowClass, L"fckOLED", WS_POPUP,
        r.left, r.top, r.right - r.left, r.bottom - r.top,
        nullptr, nullptr, instance, this);
    if (!m_hwnd) return HRESULT_FROM_WIN32(GetLastError());

    if (!SetLayeredWindowAttributes(m_hwnd, 0, 255, LWA_ALPHA))
        return HRESULT_FROM_WIN32(GetLastError());

    // Must happen before the window is ever visible, otherwise the correction
    // overlay is captured by its own Desktop Duplication (infinite recursion).
    if (!SetWindowDisplayAffinity(m_hwnd, WDA_EXCLUDEFROMCAPTURE))
        return HRESULT_FROM_WIN32(GetLastError());

    LogLine(L"[fckOLED] overlay exStyle=0x%08X\n",
            static_cast<unsigned>(GetWindowLongW(m_hwnd, GWL_EXSTYLE)));
    return S_OK;
}

// -----------------------------------------------------------------------------
// graphics lifetime
// -----------------------------------------------------------------------------

HRESULT App::InitGraphics() {
    FCK_RETURN_IF_FAILED(m_dx.CreateSwapChain(m_hwnd));
    FCK_RETURN_IF_FAILED(m_renderer.Init(m_dx.Device(), m_dx.Context(), m_dx.Width(), m_dx.Height()));
    m_renderer.SetShift(m_shift);
    m_renderer.SetMode(m_mode);
    FCK_RETURN_IF_FAILED(m_dupl.Init(m_dx.Device(), m_dx.Output()));
    m_firstFrameDone = false;
    return S_OK;
}

void App::DestroyGraphics() {
    m_dupl.Destroy();
    m_renderer.Destroy();
    m_dx.DestroySwapChain();
}

// Everything needed to prove there is no scaling anywhere in the chain.
void App::LogGeometry() {
    const RECT& mr = m_dx.MonitorRect();
    RECT cr{};
    GetClientRect(m_hwnd, &cr);

    DXGI_SWAP_CHAIN_DESC1 sd{};
    if (m_dx.SwapChain()) m_dx.SwapChain()->GetDesc1(&sd);
    const DXGI_OUTDUPL_DESC& dd = m_dupl.Desc();
    const D3D11_VIEWPORT& vp = m_renderer.Viewport();

    LogLine(L"[fckOLED] geometry: monitor %ldx%ld at (%ld,%ld) | overlay client %ldx%ld | "
            L"swapchain %ux%u fmt %u effect %u buffers %u flags 0x%X | "
            L"duplication %ux%u fmt %u rot %u | viewport %.0fx%.0f at (%.0f,%.0f) | "
            L"exStyle 0x%08X\n",
            mr.right - mr.left, mr.bottom - mr.top, mr.left, mr.top,
            cr.right - cr.left, cr.bottom - cr.top,
            sd.Width, sd.Height, static_cast<unsigned>(sd.Format),
            static_cast<unsigned>(sd.SwapEffect), sd.BufferCount, sd.Flags,
            dd.ModeDesc.Width, dd.ModeDesc.Height, static_cast<unsigned>(dd.ModeDesc.Format),
            static_cast<unsigned>(dd.Rotation),
            vp.Width, vp.Height, vp.TopLeftX, vp.TopLeftY,
            static_cast<unsigned>(GetWindowLongW(m_hwnd, GWL_EXSTYLE)));
}

// -----------------------------------------------------------------------------
// canonical state
// -----------------------------------------------------------------------------

void App::ApplyShift(float value) {
    if (value < -GreenShiftRenderer::kMaxShift) value = -GreenShiftRenderer::kMaxShift;
    if (value > GreenShiftRenderer::kMaxShift) value = GreenShiftRenderer::kMaxShift;
    m_shift = value;
    m_renderer.SetShift(value);   // constant buffer only
    m_settings.SyncShift(value);
    m_forceRedraw = true;         // the desktop may be static; repaint anyway
    m_tray.UpdateState(m_enabled, m_shift, !m_recovering);
    LogLine(L"[fckOLED] GreenShiftY = %.3f (%s)\n", m_shift, m_renderer.ActivePathName());
}

void App::AdjustShift(float delta) {
    ApplyShift(m_shift + delta);
}

void App::SetInterpMode(InterpMode mode) {
    m_mode = mode;
    m_renderer.SetMode(mode);     // shader selection only
    m_settings.SyncMode(mode);
    m_forceRedraw = true;
    LogLine(L"[fckOLED] interpolation = %s\n", m_renderer.ActivePathName());
}

void App::SetLinearLight(bool on) {
    m_linearLight = on;
    m_renderer.SetLinearLight(on);  // one constant buffer flag
    m_settings.SyncLinearLight(on);
    m_forceRedraw = true;
    LogLine(L"[fckOLED] linear-light filtering = %s\n", on ? L"ON" : L"OFF");
}

void App::SetAntiRinging(bool on) {
    m_antiRinging = on;
    m_renderer.SetAntiRinging(on);
    m_settings.SyncAntiRinging(on);
    m_forceRedraw = true;
    LogLine(L"[fckOLED] anti-ringing clamp = %s\n", on ? L"ON" : L"OFF");
}

void App::ToggleTestPattern() {
    m_testPattern.Toggle();
    LogLine(L"[fckOLED] test pattern = %s\n", m_testPattern.Visible() ? L"shown" : L"hidden");
}

void App::ShowSettings() {
    m_settings.Show(true);
}

// -----------------------------------------------------------------------------
// start with Windows (per-user Run key, no elevation, no service, no task)
// -----------------------------------------------------------------------------

namespace {

constexpr wchar_t kRunKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr wchar_t kRunValue[] = L"fckOLED";

// The Run key stores a command line, so the path is quoted: without quotes a
// path containing spaces would be parsed as an executable plus arguments.
std::wstring QuotedExePath() {
    wchar_t path[1024]{};
    const DWORD n = GetModuleFileNameW(nullptr, path, ARRAYSIZE(path));
    if (n == 0 || n >= ARRAYSIZE(path)) return {};
    return std::wstring(L"\"") + path + L"\"";
}

std::wstring ReadRunValue() {
    HKEY key{};
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunKey, 0, KEY_QUERY_VALUE, &key) != ERROR_SUCCESS)
        return {};

    wchar_t buf[1024]{};
    DWORD bytes = sizeof(buf);
    DWORD type = 0;
    const LSTATUS status = RegQueryValueExW(key, kRunValue, nullptr, &type,
                                            reinterpret_cast<LPBYTE>(buf), &bytes);
    RegCloseKey(key);
    if (status != ERROR_SUCCESS || type != REG_SZ) return {};

    buf[ARRAYSIZE(buf) - 1] = L'\0';  // the stored string need not be terminated
    return buf;
}

}  // namespace

bool App::RunAtStartup() const {
    return !ReadRunValue().empty();
}

void App::SetRunAtStartup(bool on) {
    HKEY key{};
    LSTATUS status = RegCreateKeyExW(HKEY_CURRENT_USER, kRunKey, 0, nullptr,
                                     REG_OPTION_NON_VOLATILE, KEY_SET_VALUE, nullptr, &key, nullptr);
    if (status == ERROR_SUCCESS) {
        if (on) {
            const std::wstring cmd = QuotedExePath();
            if (cmd.empty()) {
                status = ERROR_BAD_PATHNAME;
            } else {
                status = RegSetValueExW(key, kRunValue, 0, REG_SZ,
                                        reinterpret_cast<const BYTE*>(cmd.c_str()),
                                        static_cast<DWORD>((cmd.size() + 1) * sizeof(wchar_t)));
            }
        } else {
            status = RegDeleteValueW(key, kRunValue);
            if (status == ERROR_FILE_NOT_FOUND) status = ERROR_SUCCESS;  // already absent
        }
        RegCloseKey(key);
    }

    if (status != ERROR_SUCCESS)
        LogLine(L"[fckOLED] could not %s start-with-Windows: %s\n",
                on ? L"enable" : L"disable", HrText(HRESULT_FROM_WIN32(status)).c_str());
    else
        LogLine(L"[fckOLED] start with Windows = %s\n", on ? L"ON" : L"OFF");

    m_settings.SyncRunAtStartup(RunAtStartup());  // reflect what the registry really says
}

void App::SetEnabled(bool enabled) {
    if (m_enabled == enabled) return;
    m_enabled = enabled;
    m_settings.SyncEnabled(enabled);

    if (!m_enabled) {
        // Hide immediately: no more Draw, no more Present, the real desktop shows.
        ShowWindow(m_hwnd, SW_HIDE);
        m_windowShown = false;
        m_forceRedraw = false;
    } else {
        // Keep the duplication object alive: tearing it down and recreating it on
        // every toggle is slow, can fail transiently, and lengthens the time the
        // uncorrected desktop is visible (rapid toggling looked like flashing).
        // The next acquired frame - pointer-only updates included, and the mouse
        // is moving because the user just clicked - is rendered and presented
        // before the overlay is shown again, so it is never stale.
        m_firstFrameDone = false;
        m_forceRedraw = true;
    }
    m_tray.UpdateState(m_enabled, m_shift, !m_recovering);
    LogLine(L"[fckOLED] correction %s\n", m_enabled ? L"ON" : L"OFF");
}

void App::RequestQuit() {
    m_running = false;
    PostQuitMessage(0);
}

// -----------------------------------------------------------------------------
// losing and regaining capture
// -----------------------------------------------------------------------------

void App::HideOverlay() {
    if (!m_windowShown) return;
    ShowWindow(m_hwnd, SW_HIDE);
    m_windowShown = false;
}

// Never fatal, never a message box. A modal box here would be invisible anyway:
// it is not topmost, so it would render underneath the fullscreen overlay while
// that overlay sat frozen on a stale frame over the whole desktop.
void App::EnterRecovery(const wchar_t* why, bool rebuildDevice) {
    HideOverlay();  // show the real desktop rather than a frozen snapshot of it
    m_dupl.Destroy();
    m_renderer.ResetFrameCache();
    m_firstFrameDone = false;
    m_forceRedraw = false;

    m_rebuildDevice = m_rebuildDevice || rebuildDevice;
    if (!m_recovering) {
        m_recovering = true;
        m_retries = 0;
        m_tray.UpdateState(m_enabled, m_shift, false);
        LogLine(L"[fckOLED] capture lost (%s) - overlay hidden, retrying\n", why);
    }
    m_nextRetryTick = GetTickCount64() + kRecoveryRetryMs;
}

void App::TryRecover() {
    ++m_retries;

    HRESULT hr = S_OK;
    if (m_rebuildDevice) {
        DestroyGraphics();
        m_dx.Destroy();
        hr = m_dx.CreateDeviceForPrimaryOutput();
        if (SUCCEEDED(hr)) {
            const RECT& r = m_dx.MonitorRect();
            SetWindowPos(m_hwnd, HWND_TOPMOST, r.left, r.top, r.right - r.left, r.bottom - r.top,
                         SWP_NOACTIVATE);
            hr = InitGraphics();
        }
    } else {
        hr = m_dupl.Init(m_dx.Device(), m_dx.Output());
        // The device itself can be the casualty; promote to a full rebuild.
        if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET ||
            hr == E_ACCESSDENIED || hr == DXGI_ERROR_UNSUPPORTED) {
            if (m_retries > 8) m_rebuildDevice = true;
        }
    }

    if (SUCCEEDED(hr)) {
        m_recovering = false;
        m_rebuildDevice = false;
        m_firstFrameDone = false;   // next acquired frame is rendered, then shown
        m_tray.UpdateState(m_enabled, m_shift, true);
        LogLine(L"[fckOLED] capture restored after %u attempt(s)\n", m_retries);
        LogGeometry();
        return;
    }

    // Locked sessions and secure desktops legitimately refuse duplication, so
    // this is expected to fail for as long as the session is away. Log sparsely.
    if (m_retries == 1 || m_retries % 20 == 0)
        LogLine(L"[fckOLED] capture still unavailable (attempt %u): %s\n",
                m_retries, HrText(hr).c_str());
    m_nextRetryTick = GetTickCount64() + kRecoveryRetryMs;
}

// -----------------------------------------------------------------------------
// capture-driven frame
// -----------------------------------------------------------------------------

void App::Tick() {
    ComPtr<ID3D11Texture2D> frame;
    DXGI_OUTDUPL_FRAME_INFO info{};

    const UINT timeout = m_settings.Visible() ? kAcquireTimeoutUiMs : kAcquireTimeoutMs;
    const HRESULT hr = m_dupl.Acquire(timeout, frame, info);
    if (hr == DXGI_ERROR_WAIT_TIMEOUT) {
        // No desktop update: no GPU work at all.
        //
        // A pending settings change is deliberately NOT repainted here. The frame
        // was handed back with ReleaseFrame, so its surface belongs to DXGI again
        // and may already be recycled or half-rewritten - drawing from it produced
        // stale/garbage full-screen frames (visible as fast flashing while dragging
        // the slider). m_forceRedraw stays pending instead and is applied to the
        // next acquired frame, including pointer-only ones.
        ++m_timedOut;
        return;
    }

    // Locking the session, fast user switching, a UAC secure desktop, a mode
    // change or a driver reset all land here. All of them are recoverable.
    if (hr == DXGI_ERROR_ACCESS_LOST) {
        EnterRecovery(L"access lost", false);
        return;
    }
    if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET) {
        EnterRecovery(L"device removed or reset", true);
        return;
    }
    if (FAILED(hr)) {
        EnterRecovery(HrText(hr).c_str(), false);
        return;
    }

    FrameGuard guard(&m_dupl);
    ++m_acquired;

    // Pointer-only updates carry no new desktop image: skip rendering entirely.
    if (info.LastPresentTime.QuadPart == 0 && m_firstFrameDone && !m_forceRedraw) {
        ++m_emptyFrames;
        return;
    }

    // Change metadata: diagnostics today, and it also catches "presented but
    // nothing actually changed" frames, which are skipped like pointer-only ones.
    FrameChangeStats change;
    const HRESULT hrMeta = m_dupl.ReadChangeStats(info, change);
    if (SUCCEEDED(hrMeta)) {
        m_dirtyRects += change.dirtyRects;
        m_moveRects += change.moveRects;
        m_dirtyPixels += change.dirtyPixels;
        if (hrMeta == S_FALSE && m_firstFrameDone && !m_forceRedraw) {
            ++m_emptyFrames;
            return;
        }
    }

    if (HANDLE waitable = m_dx.FrameLatencyWaitable())
        WaitForSingleObjectEx(waitable, 1000, TRUE);

    if (FAILED(m_renderer.Render(frame.Get(), m_dx.Rtv()))) return;
    ++m_rendered;
    PresentFrame();
}

void App::PresentFrame() {
    const HRESULT hr = m_dx.SwapChain()->Present(1, 0);
    if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET) {
        EnterRecovery(L"device removed while presenting", true);
        return;
    }
    if (!m_firstFrameDone)
        LogLine(L"[fckOLED] first Present returned 0x%08X\n", static_cast<unsigned>(hr));

    ++m_presented;
    m_firstFrameDone = true;
    m_forceRedraw = false;

    if (!m_windowShown) {
        // Present first, then show: no black flash. The second present makes sure
        // the now-visible window really owns a corrected front buffer.
        ShowWindow(m_hwnd, SW_SHOWNA);
        m_windowShown = true;
        if (SUCCEEDED(m_renderer.RenderLast(m_dx.Rtv())))
            m_dx.SwapChain()->Present(1, 0);
        if (m_settings.Visible())  // keep settings above the overlay
            SetWindowPos(m_settings.Hwnd(), HWND_TOPMOST, 0, 0, 0, 0,
                         SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }
}

void App::ReportStats() {
    const ULONGLONG now = GetTickCount64();
    if (m_statsTick == 0) m_statsTick = now;
    const ULONGLONG elapsed = now - m_statsTick;
    if (elapsed < 1000) return;

    const double seconds = static_cast<double>(elapsed) / 1000.0;
    m_lastAcquiredFps = static_cast<unsigned>(m_acquired / seconds + 0.5);
    m_lastRenderedFps = static_cast<unsigned>(m_rendered / seconds + 0.5);
    m_lastPresentedFps = static_cast<unsigned>(m_presented / seconds + 0.5);

    LogLine(L"[fckOLED] acq %u/s  render %u/s  present %u/s  idle %u/s  shift %.3f  %s  %ux%u  fmt %u%s\n",
            m_lastAcquiredFps, m_lastRenderedFps, m_lastPresentedFps,
            static_cast<unsigned>(m_timedOut / seconds + 0.5), m_shift,
            m_renderer.ActivePathName(),
            m_dx.Width(), m_dx.Height(),
            static_cast<unsigned>(m_dupl.Desc().ModeDesc.Format),
            m_renderer.UsingCopyFallback() ? L"  [copy-fallback]" : L"");

    const double screenPixels = static_cast<double>(m_dx.Width()) * m_dx.Height();
    LogLine(L"[fckOLED] change: %u dirty rects/s  %u move rects/s  %.2f Mpixel/s  "
            L"%.1f%% of the screen per second  %u empty frames/s\n",
            static_cast<unsigned>(m_dirtyRects / seconds + 0.5),
            static_cast<unsigned>(m_moveRects / seconds + 0.5),
            static_cast<double>(m_dirtyPixels) / seconds / 1e6,
            screenPixels > 0 ? static_cast<double>(m_dirtyPixels) / seconds / screenPixels * 100.0 : 0.0,
            static_cast<unsigned>(m_emptyFrames / seconds + 0.5));

    m_statsTick = now;
    m_acquired = m_rendered = m_presented = m_timedOut = m_emptyFrames = 0;
    m_dirtyRects = m_moveRects = 0;
    m_dirtyPixels = 0;
    UpdateStatusText();
}

void App::UpdateStatusText() {
    if (!m_settings.Visible()) return;  // no work when nobody is looking

    wchar_t buf[320];
    swprintf_s(buf,
               L"%s | %u x %u | BGRA8 SDR | %s\n%s light | anti-ringing %s\n"
               L"%u acq / %u rendered / %u presented fps%s",
               m_enabled ? L"Correction active" : L"Disabled",
               m_dx.Width(), m_dx.Height(),
               m_renderer.ActivePathName(),
               m_linearLight ? L"Linear" : L"Gamma-encoded",
               m_antiRinging ? L"on" : L"off",
               m_lastAcquiredFps, m_lastRenderedFps, m_lastPresentedFps,
               m_renderer.UsingCopyFallback() ? L"\nCopy fallback active" : L"");
    m_settings.SetStatus(buf);
}

// -----------------------------------------------------------------------------
// run
// -----------------------------------------------------------------------------

int App::Run(HINSTANCE instance) {
    m_instance = instance;
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    // Diagnostic switch: present one corrected frame, then submit no GPU work at
    // all while the overlay stays on screen. Used to measure pure composition cost.
    m_freezeAfterFirstFrame = EnvFlag(L"FCKOLED_FREEZE");

    HRESULT hr = m_dx.CreateDeviceForPrimaryOutput();
    if (FAILED(hr)) {
        FatalBox(L"Could not find the primary monitor's DXGI output or create a D3D11 device on its adapter.", hr);
        return 1;
    }
    if (m_dx.AdvancedColorActive()) {
        FatalBox(L"HDR / Advanced Color is enabled on the primary monitor.\n\n"
                 L"fckOLED v0.1 only supports SDR (8-bit sRGB) output and would display wrong colors.\n"
                 L"Disable HDR for this display and run again.", S_OK);
        return 1;
    }

    hr = CreateOverlayWindow(instance);
    if (FAILED(hr)) {
        FatalBox(L"Could not create the overlay window, or WDA_EXCLUDEFROMCAPTURE was rejected "
                 L"(Windows 10 2004 or newer is required).", hr);
        return 1;
    }

    hr = InitGraphics();
    if (FAILED(hr)) {
        FatalBox(L"Could not initialize the swap chain, shaders or Desktop Duplication.\n\n"
                 L"If this started after WS_EX_LAYERED was added to the overlay, the flip-model "
                 L"swap chain is incompatible with a layered window on this system.", hr);
        return 1;
    }
    LogGeometry();
    m_dx.LogHardwareCompositionSupport();

    // Settings window is created after the overlay so it sits above it in the
    // topmost band, and it is excluded from capture as well.
    hr = m_settings.Create(instance, this);
    if (FAILED(hr)) {
        FatalBox(L"Could not create the settings window.", hr);
        return 1;
    }
    hr = m_testPattern.Create(instance);
    if (FAILED(hr)) {
        FatalBox(L"Could not create the test pattern window.", hr);
        return 1;
    }

    hr = m_tray.Create(instance, this);
    if (FAILED(hr)) {
        FatalBox(L"Could not create the notification area icon.", hr);
        return 1;
    }
    m_tray.UpdateState(m_enabled, m_shift, true);

    m_settings.SyncEnabled(m_enabled);
    m_settings.SyncShift(m_shift);
    m_settings.SyncMode(m_mode);
    m_settings.SyncLinearLight(m_linearLight);
    m_settings.SyncAntiRinging(m_antiRinging);

    // If the executable was moved since it was registered, the stored command is
    // stale and would silently fail to start. Refresh it rather than leave it broken.
    if (RunAtStartup() && ReadRunValue() != QuotedExePath())
        SetRunAtStartup(true);
    m_settings.SyncRunAtStartup(RunAtStartup());
    // The settings window starts HIDDEN on purpose. It is topmost and sits above
    // the correction overlay, which forces DWM to composite the whole 5120x1440
    // desktop instead of scanning the overlay out directly. Measured on this
    // machine: settings hidden = Hardware: Independent Flip, ~13% total GPU;
    // settings visible = Composed: Flip, ~47% total GPU. It is only worth that
    // while actually tuning, so it is opened on demand with Ctrl+Alt+F10.
    LogLine(L"[fckOLED] settings window hidden at startup - press Ctrl+Alt+F10 to open it\n");

    // Hotkeys can be owned by another process; report that instead of failing silently.
    constexpr UINT kCtrlAlt = MOD_CONTROL | MOD_ALT | MOD_NOREPEAT;
    const struct { int id; UINT mods; UINT vk; const wchar_t* name; } hotkeys[] = {
        { kHotkeyUp,          kCtrlAlt,             VK_UP,   L"Ctrl+Alt+Up" },
        { kHotkeyDown,        kCtrlAlt,             VK_DOWN, L"Ctrl+Alt+Down" },
        { kHotkeyToggle,      kCtrlAlt,             VK_F9,   L"Ctrl+Alt+F9 (enable/disable)" },
        { kHotkeyExit,        kCtrlAlt,             VK_F12,  L"Ctrl+Alt+F12 (quit)" },
        { kHotkeyTest0,       kCtrlAlt,             '0',     L"Ctrl+Alt+0 (shift 0)" },
        { kHotkeyTestHalf,    kCtrlAlt,             '5',     L"Ctrl+Alt+5 (shift 0.5)" },
        { kHotkeyTest1,       kCtrlAlt | MOD_SHIFT, '1',     L"Ctrl+Alt+Shift+1 (shift 1.0)" },
        { kHotkeyDefault,     kCtrlAlt,             VK_F8,   L"Ctrl+Alt+F8 (reset 0.597)" },
        { kHotkeySettings,    kCtrlAlt,             VK_F10,  L"Ctrl+Alt+F10 (settings)" },
        { kHotkeyModeLinear,  kCtrlAlt,             '1',     L"Ctrl+Alt+1 (Linear)" },
        { kHotkeyModeCatmull, kCtrlAlt,             '2',     L"Ctrl+Alt+2 (Catmull-Rom)" },
        { kHotkeyModeLanczos, kCtrlAlt,             '3',     L"Ctrl+Alt+3 (Lanczos-4)" },
        { kHotkeyLinearLight, kCtrlAlt,             'G',     L"Ctrl+Alt+G (linear light)" },
        { kHotkeyAntiRinging, kCtrlAlt,             'R',     L"Ctrl+Alt+R (anti-ringing)" },
        { kHotkeyTestPattern, kCtrlAlt,             'T',     L"Ctrl+Alt+T (test pattern)" },
    };
    for (const auto& hk : hotkeys) {
        if (!RegisterHotKey(m_hwnd, hk.id, hk.mods, hk.vk))
            LogLine(L"[fckOLED] WARNING: hotkey %s is already taken by another program (error %lu)\n",
                    hk.name, GetLastError());
    }

    LogLine(L"[fckOLED] started, GreenShiftY = %.3f, %ux%u\n", m_shift, m_dx.Width(), m_dx.Height());

    int exitCode = 0;
    while (m_running) {
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) {
                exitCode = static_cast<int>(msg.wParam);
                m_running = false;
                break;
            }
            // Tab/Enter/arrow navigation inside the settings window.
            if (m_settings.Hwnd() && IsDialogMessageW(m_settings.Hwnd(), &msg)) continue;
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (!m_running) break;

        if (m_recovering) {
            // Overlay is hidden and the desktop is fully usable while we wait.
            const ULONGLONG now = GetTickCount64();
            if (now >= m_nextRetryTick) {
                TryRecover();
            } else {
                MsgWaitForMultipleObjectsEx(0, nullptr, static_cast<DWORD>(m_nextRetryTick - now),
                                            QS_ALLINPUT, MWMO_INPUTAVAILABLE);
            }
            continue;
        }

        if (m_freezeAfterFirstFrame && m_firstFrameDone) {
            // Diagnostic: one corrected frame was presented, now submit nothing at
            // all - no AcquireNextFrame, no Draw, no Present - while the overlay
            // stays on screen. Whatever GPU is still being burned is composition.
            MsgWaitForMultipleObjectsEx(0, nullptr, INFINITE, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
        } else if (m_enabled) {
            Tick();                 // blocks inside AcquireNextFrame until the timeout
            ReportStats();
        } else {
            // Disabled: zero Draws, zero Presents, no AcquireNextFrame polling -
            // the thread just sleeps in the kernel until a message arrives.
            MsgWaitForMultipleObjectsEx(0, nullptr, INFINITE, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
        }
    }

    for (int id = kHotkeyUp; id <= kHotkeyLast; ++id) UnregisterHotKey(m_hwnd, id);
    m_tray.Destroy();
    m_testPattern.Destroy();
    m_settings.Destroy();
    DestroyGraphics();
    m_dx.Destroy();
    if (m_hwnd) DestroyWindow(m_hwnd);
    return exitCode;
}
