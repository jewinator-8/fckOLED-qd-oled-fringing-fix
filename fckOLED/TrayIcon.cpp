#include "TrayIcon.h"
#include "App.h"

#include <shellapi.h>

namespace {

constexpr wchar_t kClass[] = L"fckOLED_Tray";
constexpr UINT kTrayIconId = 1;
constexpr UINT WM_TRAY = WM_APP + 1;

enum MenuId {
    kMenuEnabled = 100,
    kMenuSettings,
    kMenuTestPattern,
    kMenuLinearLight,
    kMenuAntiRinging,
    kMenuQuit,
};

}  // namespace

// A 32x32 icon drawn at runtime, so the project needs no .ico or .rc: a dark tile
// with a green bar sitting one step below a magenta bar - the fringe being corrected.
HICON TrayIcon::CreateAppIcon() {
    constexpr int kSize = 32;

    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
    bi.bmiHeader.biWidth = kSize;
    bi.bmiHeader.biHeight = -kSize;  // top-down
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;

    void* bits = nullptr;
    const HDC screen = GetDC(nullptr);
    const HBITMAP color = CreateDIBSection(screen, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    ReleaseDC(nullptr, screen);
    if (!color || !bits) {
        if (color) DeleteObject(color);
        return LoadIconW(nullptr, IDI_APPLICATION);
    }

    auto* px = static_cast<UINT32*>(bits);
    for (int y = 0; y < kSize; ++y) {
        for (int x = 0; x < kSize; ++x) {
            UINT32 c = 0xFF101014;                                   // background
            if (x >= 5 && x < 27) {
                if (y >= 9 && y < 14)  c = 0xFFFF3CC8;                // magenta bar
                if (y >= 18 && y < 23) c = 0xFF3CFF64;                // green bar, offset down
            }
            px[y * kSize + x] = c;
        }
    }

    const HBITMAP mask = CreateBitmap(kSize, kSize, 1, 1, nullptr);  // fully opaque
    ICONINFO ii{};
    ii.fIcon = TRUE;
    ii.hbmColor = color;
    ii.hbmMask = mask;
    const HICON icon = CreateIconIndirect(&ii);

    DeleteObject(color);
    DeleteObject(mask);
    return icon ? icon : LoadIconW(nullptr, IDI_APPLICATION);
}

LRESULT CALLBACK TrayIcon::WndProcThunk(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
    auto* self = reinterpret_cast<TrayIcon*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lparam);
        self = static_cast<TrayIcon*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }
    if (self) return self->WndProc(hwnd, msg, wparam, lparam);
    return DefWindowProcW(hwnd, msg, wparam, lparam);
}

HRESULT TrayIcon::Create(HINSTANCE instance, App* app) {
    m_app = app;

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = &TrayIcon::WndProcThunk;
    wc.hInstance = instance;
    wc.lpszClassName = kClass;
    if (!RegisterClassExW(&wc)) return HRESULT_FROM_WIN32(GetLastError());

    m_hwnd = CreateWindowExW(0, kClass, L"fckOLED", WS_POPUP, 0, 0, 0, 0,
                             nullptr, nullptr, instance, this);
    if (!m_hwnd) return HRESULT_FROM_WIN32(GetLastError());

    m_taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
    m_icon = CreateAppIcon();
    return AddIcon() ? S_OK : HRESULT_FROM_WIN32(GetLastError());
}

bool TrayIcon::AddIcon() {
    NOTIFYICONDATAW nid{};
    nid.cbSize = sizeof(nid);
    nid.hWnd = m_hwnd;
    nid.uID = kTrayIconId;
    nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    nid.uCallbackMessage = WM_TRAY;
    nid.hIcon = m_icon;
    wcscpy_s(nid.szTip, L"fckOLED");
    m_added = Shell_NotifyIconW(NIM_ADD, &nid) != FALSE;
    return m_added;
}

void TrayIcon::Destroy() {
    if (m_added) {
        NOTIFYICONDATAW nid{};
        nid.cbSize = sizeof(nid);
        nid.hWnd = m_hwnd;
        nid.uID = kTrayIconId;
        Shell_NotifyIconW(NIM_DELETE, &nid);
        m_added = false;
    }
    if (m_hwnd) { DestroyWindow(m_hwnd); m_hwnd = nullptr; }
    if (m_icon) { DestroyIcon(m_icon); m_icon = nullptr; }
}

void TrayIcon::UpdateState(bool enabled, float shift, bool capturing) {
    m_enabled = enabled;
    if (!m_added) return;

    NOTIFYICONDATAW nid{};
    nid.cbSize = sizeof(nid);
    nid.hWnd = m_hwnd;
    nid.uID = kTrayIconId;
    nid.uFlags = NIF_TIP;
    if (!enabled)
        swprintf_s(nid.szTip, L"fckOLED - disabled");
    else if (!capturing)
        swprintf_s(nid.szTip, L"fckOLED - waiting for capture");
    else
        swprintf_s(nid.szTip, L"fckOLED - Green Y %+.3f px", shift);
    Shell_NotifyIconW(NIM_MODIFY, &nid);
}

void TrayIcon::ShowMenu() {
    const HMENU menu = CreatePopupMenu();
    if (!menu) return;

    AppendMenuW(menu, MF_STRING | (m_enabled ? MF_CHECKED : 0), kMenuEnabled, L"&Enabled\tCtrl+Alt+F9");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, kMenuSettings, L"&Settings...\tCtrl+Alt+F10");
    AppendMenuW(menu, MF_STRING, kMenuTestPattern, L"&Test pattern\tCtrl+Alt+T");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING | (m_app->LinearLight() ? MF_CHECKED : 0), kMenuLinearLight,
                L"&Linear-light filtering\tCtrl+Alt+G");
    AppendMenuW(menu, MF_STRING | (m_app->AntiRinging() ? MF_CHECKED : 0), kMenuAntiRinging,
                L"&Anti-ringing clamp\tCtrl+Alt+R");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, kMenuQuit, L"&Quit\tCtrl+Alt+F12");

    POINT pt{};
    GetCursorPos(&pt);
    SetForegroundWindow(m_hwnd);  // documented requirement for tray menus
    const int cmd = TrackPopupMenu(menu, TPM_RIGHTBUTTON | TPM_RETURNCMD | TPM_NONOTIFY,
                                   pt.x, pt.y, 0, m_hwnd, nullptr);
    PostMessageW(m_hwnd, WM_NULL, 0, 0);  // so the menu closes properly
    DestroyMenu(menu);

    switch (cmd) {
    case kMenuEnabled:     m_app->SetEnabled(!m_app->Enabled()); break;
    case kMenuSettings:    m_app->ShowSettings(); break;
    case kMenuTestPattern: m_app->ToggleTestPattern(); break;
    case kMenuLinearLight: m_app->SetLinearLight(!m_app->LinearLight()); break;
    case kMenuAntiRinging: m_app->SetAntiRinging(!m_app->AntiRinging()); break;
    case kMenuQuit:        m_app->RequestQuit(); break;
    default: break;
    }
}

LRESULT TrayIcon::WndProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
    if (msg == m_taskbarCreated && m_taskbarCreated != 0) {
        m_added = false;  // Explorer restarted and forgot about us
        AddIcon();
        return 0;
    }

    switch (msg) {
    case WM_TRAY:
        switch (LOWORD(lparam)) {
        case WM_LBUTTONDBLCLK:
        case WM_LBUTTONUP:
            m_app->ShowSettings();
            return 0;
        case WM_RBUTTONUP:
        case WM_CONTEXTMENU:
            ShowMenu();
            return 0;
        default:
            return 0;
        }
    default:
        return DefWindowProcW(hwnd, msg, wparam, lparam);
    }
}
