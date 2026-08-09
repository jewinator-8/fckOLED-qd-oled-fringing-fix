#include "SettingsWindow.h"
#include "App.h"

#include <commctrl.h>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace {

constexpr wchar_t kClass[] = L"fckOLED_Settings";

enum ControlId {
    kIdEnabled = 1001,
    kIdSlider,
    kIdEdit,
    kIdCombo,
    kIdZero,
    kIdReset,
    kIdHide,
    kIdQuit,
    kIdLinearLight,
    kIdAntiRinging,
    kIdTestPattern,
    kIdStartup,
};

constexpr int kClientW = 340;
constexpr int kClientH = 424;

int Scale(int v, int dpi) { return MulDiv(v, dpi, 96); }

}  // namespace

LRESULT CALLBACK SettingsWindow::WndProcThunk(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
    auto* self = reinterpret_cast<SettingsWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lparam);
        self = static_cast<SettingsWindow*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }
    if (self) return self->WndProc(hwnd, msg, wparam, lparam);
    return DefWindowProcW(hwnd, msg, wparam, lparam);
}

HRESULT SettingsWindow::Create(HINSTANCE instance, App* app) {
    m_app = app;

    INITCOMMONCONTROLSEX icc{ sizeof(icc), ICC_BAR_CLASSES | ICC_STANDARD_CLASSES };
    InitCommonControlsEx(&icc);

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = &SettingsWindow::WndProcThunk;
    wc.hInstance = instance;
    wc.lpszClassName = kClass;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
    if (!RegisterClassExW(&wc)) return HRESULT_FROM_WIN32(GetLastError());

    // Not created visible: shown on demand (Ctrl+Alt+F10 or at startup).
    // No WS_EX_TRANSPARENT / WS_EX_NOACTIVATE here - this window must be usable.
    m_hwnd = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_CONTROLPARENT,
                             kClass, L"fckOLED", WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU,
                             CW_USEDEFAULT, CW_USEDEFAULT, kClientW, kClientH,
                             nullptr, nullptr, instance, this);
    if (!m_hwnd) return HRESULT_FROM_WIN32(GetLastError());

    // Never let the settings UI end up inside the duplicated desktop image.
    if (!SetWindowDisplayAffinity(m_hwnd, WDA_EXCLUDEFROMCAPTURE))
        return HRESULT_FROM_WIN32(GetLastError());

    const int dpi = static_cast<int>(GetDpiForWindow(m_hwnd));

    NONCLIENTMETRICSW ncm{ sizeof(ncm) };
    if (SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0, static_cast<UINT>(dpi)))
        m_font = CreateFontIndirectW(&ncm.lfMessageFont);

    RECT r{ 0, 0, Scale(kClientW, dpi), Scale(kClientH, dpi) };
    AdjustWindowRectExForDpi(&r, WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU, FALSE,
                             WS_EX_TOOLWINDOW | WS_EX_TOPMOST, static_cast<UINT>(dpi));
    SetWindowPos(m_hwnd, HWND_TOPMOST, 0, 0, r.right - r.left, r.bottom - r.top,
                 SWP_NOMOVE | SWP_NOACTIVATE);

    CreateControls(m_hwnd, dpi);
    return S_OK;
}

void SettingsWindow::CreateControls(HWND hwnd, int dpi) {
    const HINSTANCE inst = reinterpret_cast<HINSTANCE>(GetWindowLongPtrW(hwnd, GWLP_HINSTANCE));

    auto make = [&](const wchar_t* cls, const wchar_t* text, DWORD style,
                    int x, int y, int w, int h, int id) -> HWND {
        HWND c = CreateWindowExW(0, cls, text, WS_CHILD | WS_VISIBLE | style,
                                 Scale(x, dpi), Scale(y, dpi), Scale(w, dpi), Scale(h, dpi),
                                 hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), inst, nullptr);
        if (c && m_font) SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(m_font), TRUE);
        return c;
    };

    m_chkEnabled = make(L"BUTTON", L"Enabled", BS_AUTOCHECKBOX | WS_TABSTOP, 14, 12, 150, 20, kIdEnabled);

    make(L"STATIC", L"Green Y:", SS_LEFT, 14, 42, 100, 18, -1);
    m_slider = make(TRACKBAR_CLASSW, L"", TBS_HORZ | TBS_NOTICKS | WS_TABSTOP, 12, 62, 316, 30, kIdSlider);
    // 0.001 px per step, over the full range the tap layout supports.
    const int range = static_cast<int>(GreenShiftRenderer::kMaxShift * 1000.0f);
    SendMessageW(m_slider, TBM_SETRANGE, TRUE, MAKELPARAM(-range, range));
    SendMessageW(m_slider, TBM_SETPAGESIZE, 0, 10);

    m_valueText = make(L"STATIC", L"+0.597 px", SS_CENTER, 14, 96, 312, 20, -1);

    make(L"STATIC", L"Exact value:", SS_LEFT, 14, 124, 90, 18, -1);
    m_edit = make(L"EDIT", L"0.597", ES_LEFT | ES_AUTOHSCROLL | WS_BORDER | WS_TABSTOP, 108, 121, 90, 22, kIdEdit);

    make(L"STATIC", L"Interpolation:", SS_LEFT, 14, 154, 90, 18, -1);
    m_combo = make(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, 108, 151, 218, 200, kIdCombo);
    SendMessageW(m_combo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Linear - 2 tap"));
    SendMessageW(m_combo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Catmull-Rom - 4 tap"));
    SendMessageW(m_combo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Lanczos-4 - 8 tap"));
    SendMessageW(m_combo, CB_SETCURSEL, static_cast<WPARAM>(InterpMode::Lanczos4), 0);

    m_chkLinearLight = make(L"BUTTON", L"Linear-light filtering (gamma correct)",
                            BS_AUTOCHECKBOX | WS_TABSTOP, 14, 186, 312, 20, kIdLinearLight);
    m_chkAntiRinging = make(L"BUTTON", L"Anti-ringing clamp",
                            BS_AUTOCHECKBOX | WS_TABSTOP, 14, 210, 312, 20, kIdAntiRinging);

    m_chkStartup = make(L"BUTTON", L"Start with Windows",
                        BS_AUTOCHECKBOX | WS_TABSTOP, 14, 234, 312, 20, kIdStartup);

    make(L"BUTTON", L"Zero", BS_PUSHBUTTON | WS_TABSTOP, 14, 264, 80, 26, kIdZero);
    make(L"BUTTON", L"Reset 0.597", BS_PUSHBUTTON | WS_TABSTOP, 102, 264, 110, 26, kIdReset);
    make(L"BUTTON", L"Test pattern", BS_PUSHBUTTON | WS_TABSTOP, 220, 264, 106, 26, kIdTestPattern);

    m_status = make(L"STATIC", L"Status: starting...", SS_LEFT, 14, 300, 312, 60, -1);

    make(L"BUTTON", L"Hide", BS_PUSHBUTTON | WS_TABSTOP, 160, 374, 80, 26, kIdHide);
    make(L"BUTTON", L"Quit", BS_PUSHBUTTON | WS_TABSTOP, 246, 374, 80, 26, kIdQuit);
}

void SettingsWindow::Destroy() {
    if (m_hwnd) {
        DestroyWindow(m_hwnd);
        m_hwnd = nullptr;
    }
    if (m_font) {
        DeleteObject(m_font);
        m_font = nullptr;
    }
}

void SettingsWindow::Show(bool show) {
    if (!m_hwnd) return;
    if (show) {
        // Topmost band, above the correction overlay, and focusable.
        SetWindowPos(m_hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
        SetForegroundWindow(m_hwnd);
        SetFocus(m_hwnd);
    } else {
        ShowWindow(m_hwnd, SW_HIDE);
    }
}

void SettingsWindow::SyncShift(float shift) {
    if (!m_hwnd) return;
    m_syncing = true;

    SendMessageW(m_slider, TBM_SETPOS, TRUE, static_cast<LPARAM>(lroundf(shift * 1000.0f)));

    wchar_t buf[64];
    swprintf_s(buf, L"%+.3f px", shift);
    SetWindowTextW(m_valueText, buf);

    if (GetFocus() != m_edit) {  // don't fight the user while they are typing
        swprintf_s(buf, L"%.3f", shift);
        SetWindowTextW(m_edit, buf);
    }
    m_syncing = false;
}

void SettingsWindow::SyncEnabled(bool enabled) {
    if (!m_hwnd) return;
    m_syncing = true;
    SendMessageW(m_chkEnabled, BM_SETCHECK, enabled ? BST_CHECKED : BST_UNCHECKED, 0);
    m_syncing = false;
}

void SettingsWindow::SyncMode(InterpMode mode) {
    if (!m_hwnd) return;
    m_syncing = true;
    SendMessageW(m_combo, CB_SETCURSEL, static_cast<WPARAM>(mode), 0);
    m_syncing = false;
}

void SettingsWindow::SyncLinearLight(bool on) {
    if (!m_hwnd) return;
    m_syncing = true;
    SendMessageW(m_chkLinearLight, BM_SETCHECK, on ? BST_CHECKED : BST_UNCHECKED, 0);
    m_syncing = false;
}

void SettingsWindow::SyncAntiRinging(bool on) {
    if (!m_hwnd) return;
    m_syncing = true;
    SendMessageW(m_chkAntiRinging, BM_SETCHECK, on ? BST_CHECKED : BST_UNCHECKED, 0);
    m_syncing = false;
}

void SettingsWindow::SyncRunAtStartup(bool on) {
    if (!m_hwnd) return;
    m_syncing = true;
    SendMessageW(m_chkStartup, BM_SETCHECK, on ? BST_CHECKED : BST_UNCHECKED, 0);
    m_syncing = false;
}

void SettingsWindow::SetStatus(const wchar_t* text) {
    if (m_status) SetWindowTextW(m_status, text);
}

void SettingsWindow::CommitEditValue() {
    wchar_t buf[64]{};
    GetWindowTextW(m_edit, buf, ARRAYSIZE(buf));

    wchar_t* end = nullptr;
    const float value = wcstof(buf, &end);
    if (end == buf) {  // unparseable: put the canonical value back
        SyncShift(m_app->Shift());
        return;
    }
    m_app->ApplyShift(value);  // clamps and pushes back into the UI
}

LRESULT SettingsWindow::WndProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
    switch (msg) {
    case WM_CTLCOLORSTATIC: {
        auto dc = reinterpret_cast<HDC>(wparam);
        SetBkColor(dc, GetSysColor(COLOR_BTNFACE));
        return reinterpret_cast<LRESULT>(GetSysColorBrush(COLOR_BTNFACE));
    }

    case WM_HSCROLL:
        if (reinterpret_cast<HWND>(lparam) == m_slider && !m_syncing) {
            const int pos = static_cast<int>(SendMessageW(m_slider, TBM_GETPOS, 0, 0));
            m_app->ApplyShift(static_cast<float>(pos) / 1000.0f);
        }
        return 0;

    case WM_COMMAND: {
        const int id = LOWORD(wparam);
        const int code = HIWORD(wparam);
        if (m_syncing) return 0;
        switch (id) {
        case kIdEnabled:
            if (code == BN_CLICKED)
                m_app->SetEnabled(SendMessageW(m_chkEnabled, BM_GETCHECK, 0, 0) == BST_CHECKED);
            return 0;
        case kIdCombo:
            if (code == CBN_SELCHANGE) {
                const int sel = static_cast<int>(SendMessageW(m_combo, CB_GETCURSEL, 0, 0));
                const InterpMode mode = (sel == 2)   ? InterpMode::Lanczos4
                                        : (sel == 1) ? InterpMode::CatmullRom
                                                     : InterpMode::Linear;
                m_app->SetInterpMode(mode);
            }
            return 0;
        case kIdEdit:
            if (code == EN_KILLFOCUS) CommitEditValue();
            return 0;
        case IDOK:  // Enter, routed here by IsDialogMessage
            CommitEditValue();
            return 0;
        case kIdLinearLight:
            if (code == BN_CLICKED)
                m_app->SetLinearLight(SendMessageW(m_chkLinearLight, BM_GETCHECK, 0, 0) == BST_CHECKED);
            return 0;
        case kIdAntiRinging:
            if (code == BN_CLICKED)
                m_app->SetAntiRinging(SendMessageW(m_chkAntiRinging, BM_GETCHECK, 0, 0) == BST_CHECKED);
            return 0;
        case kIdStartup:
            if (code == BN_CLICKED)
                m_app->SetRunAtStartup(SendMessageW(m_chkStartup, BM_GETCHECK, 0, 0) == BST_CHECKED);
            return 0;
        case kIdTestPattern: m_app->ToggleTestPattern(); return 0;
        case kIdZero:   m_app->ApplyShift(0.0f); return 0;
        case kIdReset:  m_app->ApplyShift(0.597f); return 0;
        case kIdHide:   Show(false); return 0;
        case kIdQuit:   m_app->RequestQuit(); return 0;
        default: break;
        }
        return 0;
    }

    case WM_CLOSE:  // the X button hides the settings, it never quits the corrector
        Show(false);
        return 0;

    case WM_DESTROY:
        m_hwnd = nullptr;
        return 0;

    default:
        return DefWindowProcW(hwnd, msg, wparam, lparam);
    }
}
