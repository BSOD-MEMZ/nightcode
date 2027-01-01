#include "wincompat.hpp"

#include <cstdint>

namespace nc::wincompat {
namespace {

using GetDpiForWindowFn = UINT(WINAPI *)(HWND);
using GetDpiForSystemFn = UINT(WINAPI *)();
using GetSystemMetricsForDpiFn = int(WINAPI *)(int, UINT);
using GetDpiForMonitorFn = HRESULT(WINAPI *)(HMONITOR, int, UINT *, UINT *);
using SetProcessDpiAwarenessContextFn = BOOL(WINAPI *)(void *);
using SetProcessDpiAwarenessFn = HRESULT(WINAPI *)(int);
using GetPointerInfoFn = BOOL(WINAPI *)(std::uint32_t, void *);

HMODULE gUser32 = nullptr;
HMODULE gShcore = nullptr;
GetDpiForWindowFn gGetDpiForWindow = nullptr;
GetDpiForSystemFn gGetDpiForSystem = nullptr;
GetSystemMetricsForDpiFn gGetSystemMetricsForDpi = nullptr;
GetDpiForMonitorFn gGetDpiForMonitor = nullptr;
SetProcessDpiAwarenessContextFn gSetProcessDpiAwarenessContext = nullptr;
SetProcessDpiAwarenessFn gSetProcessDpiAwareness = nullptr;
GetPointerInfoFn gGetPointerInfo = nullptr;
UINT gSystemDpi = 96;
bool gLoaded = false;

template <typename Fn>
Fn resolve(HMODULE module, const char *name) {
    if (!module) return nullptr;
    return reinterpret_cast<Fn>(GetProcAddress(module, name));
}

void load() {
    if (gLoaded) return;
    gLoaded = true;

    gUser32 = GetModuleHandleW(L"user32.dll");
    gGetDpiForWindow = resolve<GetDpiForWindowFn>(gUser32, "GetDpiForWindow");
    gGetDpiForSystem = resolve<GetDpiForSystemFn>(gUser32, "GetDpiForSystem");
    gGetSystemMetricsForDpi =
        resolve<GetSystemMetricsForDpiFn>(gUser32, "GetSystemMetricsForDpi");
    gSetProcessDpiAwarenessContext =
        resolve<SetProcessDpiAwarenessContextFn>(gUser32, "SetProcessDpiAwarenessContext");
    gGetPointerInfo = resolve<GetPointerInfoFn>(gUser32, "GetPointerInfo");

    if (gGetDpiForSystem) {
        gSystemDpi = gGetDpiForSystem();
    } else {
        // Windows 7 (and Windows 8 before 1607): the system-wide DPI.
        HDC dc = GetDC(nullptr);
        gSystemDpi = dc ? static_cast<UINT>(GetDeviceCaps(dc, LOGPIXELSX)) : 96;
        if (dc) ReleaseDC(nullptr, dc);
    }
    if (gSystemDpi == 0) gSystemDpi = 96;

    // shcore.dll is where Windows 8.1 puts GetDpiForMonitor and
    // SetProcessDpiAwareness. Do not touch it on Windows 10, where both APIs
    // the app wants already came from user32.
    if (!gGetDpiForWindow || !gSetProcessDpiAwarenessContext) {
        gShcore = LoadLibraryW(L"shcore.dll");
        if (gShcore) {
            gGetDpiForMonitor =
                resolve<GetDpiForMonitorFn>(gShcore, "GetDpiForMonitor");
            gSetProcessDpiAwareness =
                resolve<SetProcessDpiAwarenessFn>(gShcore, "SetProcessDpiAwareness");
        }
    }
}

}  // namespace

UINT systemDpi() {
    load();
    return gSystemDpi;
}

UINT dpiForWindow(HWND hwnd) {
    load();
    if (!hwnd) return gSystemDpi;
    if (gGetDpiForWindow) return gGetDpiForWindow(hwnd);
    if (gGetDpiForMonitor) {
        const HMONITOR monitor = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
        UINT dpiX = 0;
        UINT dpiY = 0;
        if (gGetDpiForMonitor(monitor, 0 /*MDT_EFFECTIVE_DPI*/, &dpiX, &dpiY) == S_OK &&
            dpiX > 0) {
            return dpiX;
        }
    }
    return gSystemDpi;
}

int systemMetricsForDpi(int index, UINT dpi) {
    load();
    if (gGetSystemMetricsForDpi) return gGetSystemMetricsForDpi(index, dpi);
    const int value = GetSystemMetrics(index);
    if (dpi == 0 || gSystemDpi == 0 || dpi == gSystemDpi) return value;
    return MulDiv(value, static_cast<int>(dpi), static_cast<int>(gSystemDpi));
}

void setProcessDpiAwareness() {
    load();
    if (gSetProcessDpiAwarenessContext) {
        // DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2 is the handle value -4.
        gSetProcessDpiAwarenessContext(reinterpret_cast<void *>(static_cast<std::intptr_t>(-4)));
        return;
    }
    if (gSetProcessDpiAwareness) {
        // PROCESS_PER_MONITOR_DPI_AWARE = 2.
        gSetProcessDpiAwareness(2);
        return;
    }
    // Windows 7: system DPI awareness, the best the OS has.
    SetProcessDPIAware();
}

bool getPointerInfo(std::uint32_t id, PointerInfo &info) {
    load();
    info = {};
    if (!gGetPointerInfo) return false;
    return gGetPointerInfo(id, &info) != FALSE;
}

Capabilities capabilities() {
    load();
    Capabilities result;
    result.getDpiForWindow = gGetDpiForWindow != nullptr;
    result.getSystemMetricsForDpi = gGetSystemMetricsForDpi != nullptr;
    result.setProcessDpiAwarenessContext = gSetProcessDpiAwarenessContext != nullptr;
    result.getPointerInfo = gGetPointerInfo != nullptr;
    result.getDpiForMonitor = gGetDpiForMonitor != nullptr;
    result.setProcessDpiAwareness = gSetProcessDpiAwareness != nullptr;
    result.systemDpi = gSystemDpi;
    return result;
}

}  // namespace nc::wincompat
