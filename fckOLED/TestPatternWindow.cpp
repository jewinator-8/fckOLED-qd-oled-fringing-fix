#include "TestPatternWindow.h"

namespace {

constexpr wchar_t kClass[] = L"fckOLED_TestPattern";
constexpr int kClientW = 940;
constexpr int kClientH = 660;

int Scale(int v, int dpi) { return MulDiv(v, dpi, 96); }

// Sample text chosen for horizontal edges: baselines, bars, underscores,
// punctuation and thin horizontals are what QD-OLED green fringing hits hardest.
constexpr wchar_t kSample1[] = L"Handgloves Etaoin Shrdlu ———— ==== ____ .,;:'\"!|1lI0O";
constexpr wchar_t kSample2[] = L"The quick brown fox jumps over the lazy dog 0123456789";

}  // namespace

LRESULT CALLBACK TestPatternWindow::WndProcThunk(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
    auto* self = reinterpret_cast<TestPatternWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lparam);
        self = static_cast<TestPatternWindow*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }
    if (self) return self->WndProc(hwnd, msg, wparam, lparam);
    return DefWindowProcW(hwnd, msg, wparam, lparam);
}

HRESULT TestPatternWindow::Create(HINSTANCE instance) {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = &TestPatternWindow::WndProcThunk;
    wc.hInstance = instance;
    wc.lpszClassName = kClass;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(GetStockObject(WHITE_BRUSH));
    if (!RegisterClassExW(&wc)) return HRESULT_FROM_WIN32(GetLastError());

    m_hwnd = CreateWindowExW(0, kClass, L"fckOLED test pattern",
                             WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU,
                             CW_USEDEFAULT, CW_USEDEFAULT, kClientW, kClientH,
                             nullptr, nullptr, instance, this);
    if (!m_hwnd) return HRESULT_FROM_WIN32(GetLastError());

    const int dpi = static_cast<int>(GetDpiForWindow(m_hwnd));
    RECT r{ 0, 0, Scale(kClientW, dpi), Scale(kClientH, dpi) };
    AdjustWindowRectExForDpi(&r, WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU, FALSE, 0,
                             static_cast<UINT>(dpi));
    SetWindowPos(m_hwnd, nullptr, 0, 0, r.right - r.left, r.bottom - r.top,
                 SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);

    LOGFONTW lf{};
    lf.lfHeight = -Scale(14, dpi);
    lf.lfQuality = CLEARTYPE_QUALITY;
    wcscpy_s(lf.lfFaceName, L"Segoe UI");
    m_text = CreateFontIndirectW(&lf);

    lf.lfHeight = -Scale(11, dpi);
    m_small = CreateFontIndirectW(&lf);
    return S_OK;
}

void TestPatternWindow::Destroy() {
    if (m_hwnd) { DestroyWindow(m_hwnd); m_hwnd = nullptr; }
    if (m_text) { DeleteObject(m_text); m_text = nullptr; }
    if (m_small) { DeleteObject(m_small); m_small = nullptr; }
}

void TestPatternWindow::Show(bool show) {
    if (!m_hwnd) return;
    if (show) {
        ShowWindow(m_hwnd, SW_SHOW);
        SetForegroundWindow(m_hwnd);
    } else {
        ShowWindow(m_hwnd, SW_HIDE);
    }
}

void TestPatternWindow::Paint(HDC dc, const RECT& client, int dpi) {
    const int w = client.right - client.left;
    const int half = (client.bottom - client.top) / 2;

    const HBRUSH white = reinterpret_cast<HBRUSH>(GetStockObject(WHITE_BRUSH));
    const HBRUSH black = reinterpret_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));

    SetBkMode(dc, TRANSPARENT);

    // Draws one polarity: rules, alternating rows and text.
    auto drawHalf = [&](int top, int bottom, COLORREF bg, COLORREF fg, const wchar_t* title) {
        RECT area{ 0, top, w, bottom };
        FillRect(dc, &area, bg == RGB(255, 255, 255) ? white : black);

        const HBRUSH ink = (fg == RGB(255, 255, 255)) ? white : black;
        SetTextColor(dc, fg);

        int y = top + Scale(10, dpi);
        SelectObject(dc, m_small);
        RECT t{ Scale(16, dpi), y, w, y + Scale(20, dpi) };
        DrawTextW(dc, title, -1, &t, DT_LEFT | DT_SINGLELINE);
        y += Scale(22, dpi);

        // 1 px rules with growing gaps, then 2 px and 3 px rules for comparison.
        const int x0 = Scale(16, dpi), x1 = w - Scale(16, dpi);
        for (int gap = 1; gap <= 6; ++gap) {
            RECT line{ x0, y, x1, y + 1 };
            FillRect(dc, &line, ink);
            y += 1 + gap;
        }
        y += Scale(6, dpi);
        for (int thick = 2; thick <= 3; ++thick) {
            RECT line{ x0, y, x1, y + thick };
            FillRect(dc, &line, ink);
            y += thick + Scale(5, dpi);
        }

        // Maximum vertical frequency: alternating single-pixel rows.
        y += Scale(4, dpi);
        const int stripeTop = y;
        for (int i = 0; i < Scale(24, dpi); i += 2) {
            RECT line{ x0, stripeTop + i, x0 + Scale(280, dpi), stripeTop + i + 1 };
            FillRect(dc, &line, ink);
        }
        // Same, two-pixel period, for a second reference.
        for (int i = 0; i < Scale(24, dpi); i += 4) {
            RECT line{ x0 + Scale(300, dpi), stripeTop + i, x0 + Scale(580, dpi), stripeTop + i + 2 };
            FillRect(dc, &line, ink);
        }
        y = stripeTop + Scale(30, dpi);

        SelectObject(dc, m_text);
        RECT r1{ x0, y, w - Scale(16, dpi), y + Scale(26, dpi) };
        DrawTextW(dc, kSample1, -1, &r1, DT_LEFT | DT_SINGLELINE);
        y += Scale(26, dpi);

        SelectObject(dc, m_small);
        RECT r2{ x0, y, w - Scale(16, dpi), y + Scale(22, dpi) };
        DrawTextW(dc, kSample2, -1, &r2, DT_LEFT | DT_SINGLELINE);
    };

    drawHalf(client.top, client.top + half, RGB(255, 255, 255), RGB(0, 0, 0),
             L"BLACK ON WHITE - 1px rules, alternating rows, text");
    drawHalf(client.top + half, client.bottom, RGB(0, 0, 0), RGB(255, 255, 255),
             L"WHITE ON BLACK - 1px rules, alternating rows, text");
}

LRESULT TestPatternWindow::WndProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
    switch (msg) {
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        const HDC dc = BeginPaint(hwnd, &ps);
        RECT client{};
        GetClientRect(hwnd, &client);
        Paint(dc, client, static_cast<int>(GetDpiForWindow(hwnd)));
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;  // Paint covers every pixel
    case WM_CLOSE:
        Show(false);
        return 0;
    case WM_DESTROY:
        m_hwnd = nullptr;
        return 0;
    default:
        return DefWindowProcW(hwnd, msg, wparam, lparam);
    }
}
