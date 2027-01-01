// NightCode - runtime selection of newer Windows APIs.
//
// The build targets Windows 7 (see build.ps1), so functions that only exist on
// Windows 8/8.1/10 must never be static imports: the loader resolves the whole
// import table before wWinMain runs and a missing entry point prevents the app
// from starting at all. This module resolves those functions with GetProcAddress
// once and exposes a tiny wrapper per call site.
//
// The modern implementation is always preferred. Windows 10/11 therefore keep
// calling GetDpiForWindow / GetSystemMetricsForDpi / SetProcessDpiAwarenessContext
// exactly as before; only a system that lacks the export reaches a fallback.
#pragma once

#include <windows.h>

#include <cstdint>

namespace nc::wincompat {

// Windows 8+ only; the members are copied verbatim from the SDK's POINTER_INFO
// so GetPointerInfo can fill it on an OS that has the function even though the
// build's target headers do not declare the type.
struct PointerInfo {
    DWORD pointerType;
    std::uint32_t pointerId;
    std::uint32_t frameId;
    std::uint32_t pointerFlags;
    HANDLE sourceDevice;
    HWND hwndTarget;
    POINT ptPixelLocation;
    POINT ptHimetricLocation;
    POINT ptPixelLocationRaw;
    POINT ptHimetricLocationRaw;
    DWORD dwTime;
    std::uint32_t historyCount;
    std::int32_t inputData;
    DWORD dwKeyStates;
    std::uint64_t performanceCount;
    std::int32_t buttonChangeType;
};
#if defined(_WIN64)
static_assert(sizeof(PointerInfo) == 96, "POINTER_INFO ABI");
#endif

// Values of the POINTER_INPUT_TYPE enum (winuser.h); only touch and pen are
// interesting to the touch layer.
enum : DWORD {
    PointerTypeTouch = 2,
    PointerTypePen = 3,
};

// Which of the newer entry points this Windows offers. A false value means
// the wrapper is using the Windows 7 fallback described next to it.
struct Capabilities {
    bool getDpiForWindow = false;
    bool getSystemMetricsForDpi = false;
    bool setProcessDpiAwarenessContext = false;
    bool getPointerInfo = false;
    bool getDpiForMonitor = false;
    bool setProcessDpiAwareness = false;
    UINT systemDpi = 96;
};

// System DPI (96 on Windows 7 at the default scaling).
UINT systemDpi();

// DPI of the monitor a window is on. Windows 7 only has a system-wide DPI, so
// the historical GetDeviceCaps result is used there; Windows 8.1 gets
// GetDpiForMonitor and Windows 10 1607+ the window's own GetDpiForWindow.
UINT dpiForWindow(HWND hwnd);

// GetSystemMetrics scaled for a DPI. Windows 10 1607+ calls
// GetSystemMetricsForDpi; older systems scale the system metric by the ratio
// against the system DPI (which is 1:1 on Windows 7).
int systemMetricsForDpi(int index, UINT dpi);

// Per-monitor-v2 awareness on Windows 10 1703+, per-monitor awareness on 8.1,
// system awareness on Windows 7 (SetProcessDPIAware, Vista+).
void setProcessDpiAwareness();

// Windows 8+; on Windows 7, where no WM_POINTER messages exist, always false.
bool getPointerInfo(std::uint32_t id, PointerInfo &info);

Capabilities capabilities();

}  // namespace nc::wincompat
