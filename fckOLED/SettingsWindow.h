// Small ordinary Win32 control window. No GPU work, no D3D, no third-party UI.
#pragma once

#include "DxContext.h"
#include "GreenShiftRenderer.h"

class App;

class SettingsWindow {
public:
    HRESULT Create(HINSTANCE instance, App* app);
    void Destroy();

    void Show(bool show);
    void Toggle() { Show(!Visible()); }
    bool Visible() const { return m_hwnd && IsWindowVisible(m_hwnd); }
    HWND Hwnd() const { return m_hwnd; }

    // One-way pushes from the canonical state in App (never fire notifications back).
    void SyncShift(float shift);
    void SyncEnabled(bool enabled);
    void SyncMode(InterpMode mode);
    void SyncLinearLight(bool on);
    void SyncAntiRinging(bool on);
    void SyncRunAtStartup(bool on);
    void SetStatus(const wchar_t* text);  // at most ~1 Hz

private:
    static LRESULT CALLBACK WndProcThunk(HWND, UINT, WPARAM, LPARAM);
    LRESULT WndProc(HWND, UINT, WPARAM, LPARAM);
    void CreateControls(HWND hwnd, int dpi);
    void CommitEditValue();

    App*  m_app = nullptr;
    HWND  m_hwnd = nullptr;
    HWND  m_chkEnabled = nullptr;
    HWND  m_slider = nullptr;
    HWND  m_valueText = nullptr;
    HWND  m_edit = nullptr;
    HWND  m_combo = nullptr;
    HWND  m_chkLinearLight = nullptr;
    HWND  m_chkAntiRinging = nullptr;
    HWND  m_chkStartup = nullptr;
    HWND  m_status = nullptr;
    HFONT m_font = nullptr;
    bool  m_syncing = false;  // suppresses control notifications while pushing state
};
