// Plain GDI test pattern for judging the correction by eye and with a macro lens.
//
// Deliberately NOT excluded from capture: this window must go through Desktop
// Duplication so the correction is applied to it, and it is not topmost so the
// overlay stays above it.
#pragma once

#include "DxContext.h"

class TestPatternWindow {
public:
    HRESULT Create(HINSTANCE instance);
    void Destroy();

    void Show(bool show);
    void Toggle() { Show(!Visible()); }
    bool Visible() const { return m_hwnd && IsWindowVisible(m_hwnd); }
    HWND Hwnd() const { return m_hwnd; }

private:
    static LRESULT CALLBACK WndProcThunk(HWND, UINT, WPARAM, LPARAM);
    LRESULT WndProc(HWND, UINT, WPARAM, LPARAM);
    void Paint(HDC dc, const RECT& client, int dpi);

    HWND  m_hwnd = nullptr;
    HFONT m_text = nullptr;
    HFONT m_small = nullptr;
};
