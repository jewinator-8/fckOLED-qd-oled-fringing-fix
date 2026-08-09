// Win32 windows, hotkeys, message pump and capture-driven render loop.
// App owns the single canonical state: enabled, GreenShiftY, interpolation mode.
#pragma once

#include "DxContext.h"
#include "DesktopDuplicator.h"
#include "GreenShiftRenderer.h"
#include "SettingsWindow.h"
#include "TestPatternWindow.h"

class App {
public:
    int Run(HINSTANCE instance);

    // Canonical state changes. Hotkeys and the settings UI both go through these,
    // and every one of them pushes the new value back into the settings controls.
    void ApplyShift(float value);
    void SetEnabled(bool enabled);
    void SetInterpMode(InterpMode mode);
    void SetLinearLight(bool on);
    void SetAntiRinging(bool on);
    void ToggleTestPattern();
    void RequestQuit();

    float Shift() const { return m_shift; }
    bool Enabled() const { return m_enabled; }
    InterpMode Mode() const { return m_mode; }
    bool LinearLight() const { return m_linearLight; }
    bool AntiRinging() const { return m_antiRinging; }

private:
    static LRESULT CALLBACK WndProcThunk(HWND, UINT, WPARAM, LPARAM);
    LRESULT WndProc(HWND, UINT, WPARAM, LPARAM);

    HRESULT CreateOverlayWindow(HINSTANCE instance);
    HRESULT InitGraphics();
    void DestroyGraphics();
    HRESULT RecreateGraphics();
    void LogGeometry();

    void Tick();
    void PresentFrame();
    void AdjustShift(float delta);
    void ReportStats();
    void UpdateStatusText();

    HINSTANCE m_instance = nullptr;
    HWND      m_hwnd = nullptr;

    DxContext          m_dx;
    DesktopDuplicator  m_dupl;
    GreenShiftRenderer m_renderer;
    SettingsWindow     m_settings;
    TestPatternWindow  m_testPattern;

    float      m_shift = 0.597f;
    InterpMode m_mode = InterpMode::Linear;
    bool m_linearLight = false;
    bool m_antiRinging = false;
    bool m_enabled = true;

    bool m_running = true;
    bool m_windowShown = false;
    bool m_firstFrameDone = false;
    bool m_needRecreate = false;
    bool m_forceRedraw = false;  // repaint once even without a new captured frame

    bool m_freezeAfterFirstFrame = false;  // FCKOLED_FREEZE, diagnostic only

    // stats, aggregated and emitted about once per second
    ULONGLONG m_statsTick = 0;
    unsigned  m_acquired = 0;
    unsigned  m_rendered = 0;
    unsigned  m_presented = 0;
    unsigned  m_timedOut = 0;   // acquire timeouts: ticks that did no GPU work at all
    unsigned  m_emptyFrames = 0;  // acquired frames whose desktop image did not change
    unsigned  m_dirtyRects = 0;
    unsigned  m_moveRects = 0;
    UINT64    m_dirtyPixels = 0;
    unsigned  m_lastAcquiredFps = 0;
    unsigned  m_lastRenderedFps = 0;
    unsigned  m_lastPresentedFps = 0;
};
