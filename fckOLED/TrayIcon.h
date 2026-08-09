// Notification-area icon with a right-click menu.
//
// Owned by its own tiny hidden window rather than the overlay: the overlay is
// WS_EX_NOACTIVATE and cannot be brought to the foreground, which TrackPopupMenu
// needs in order to dismiss the menu correctly.
#pragma once

#include "DxContext.h"

class App;

class TrayIcon {
public:
    HRESULT Create(HINSTANCE instance, App* app);
    void Destroy();

    // Refreshes the tooltip and the Enabled check mark.
    void UpdateState(bool enabled, float shift, bool capturing);

private:
    static LRESULT CALLBACK WndProcThunk(HWND, UINT, WPARAM, LPARAM);
    LRESULT WndProc(HWND, UINT, WPARAM, LPARAM);
    void ShowMenu();
    bool AddIcon();
    static HICON CreateAppIcon();

    App*  m_app = nullptr;
    HWND  m_hwnd = nullptr;
    HICON m_icon = nullptr;
    UINT  m_taskbarCreated = 0;  // re-add the icon when Explorer restarts
    bool  m_added = false;
    bool  m_enabled = true;
};
