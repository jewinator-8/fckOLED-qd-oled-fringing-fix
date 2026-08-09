// fckOLED v0.1 - QD-OLED green subpixel fringing correction (Green Y only).
#include "App.h"

#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "d3dcompiler.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "comctl32.lib")  // trackbar for the settings window
#pragma comment(lib, "shell32.lib")   // Shell_NotifyIcon for the tray icon

int WINAPI wWinMain(_In_ HINSTANCE instance, _In_opt_ HINSTANCE, _In_ LPWSTR, _In_ int) {
    // Only one instance may own the overlay for the primary monitor.
    HANDLE once = CreateMutexW(nullptr, TRUE, L"Local\\fckOLED_SingleInstance");
    if (once && GetLastError() == ERROR_ALREADY_EXISTS) {
        CloseHandle(once);
        return 0;
    }

    App app;
    const int rc = app.Run(instance);

    if (once) CloseHandle(once);
    return rc;
}
