#include "ModernPlatform.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

namespace Modern::Platform {

bool GameWindowFocused() {
#ifdef _WIN32
    HWND foreground = GetForegroundWindow();
    if (foreground == nullptr) {
        return false;
    }
    DWORD pid = 0;
    GetWindowThreadProcessId(foreground, &pid);
    return pid == GetCurrentProcessId();
#else
    return true;
#endif
}

} // namespace Modern::Platform
