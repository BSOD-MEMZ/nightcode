// NightCode - Win32 glue for WM_TOUCH.
//
// touch.hpp is the pure gesture model; this helper is the platform layer:
// TOUCHINPUT -> nc::TouchPoint -> per-window recogniser -> app callbacks. The
// child panels (chat, terminal, Markdown preview, hex and image viewers) share
// it so each gets the same tap / hold / pan / pinch / inertia behaviour without
// copying the Win32 decoding. Only the panel window registers for touch: a
// child EDIT stays unregistered so it keeps promoted mouse input.
#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <cstddef>
#include <functional>
#include <vector>

#include "touch.hpp"

namespace nc {

// Timer id for release inertia on the target window. The owner forwards
// WM_TIMER with this id to TouchWindow::tickInertia(); the helper arms it on
// the End event and kills it when the flick stops.
inline constexpr UINT_PTR kTouchInertiaTimerId = 0x7A01;

// MinGW's winuser.h (and the Windows SDK) has no WM_TOUCHCANCEL: a cancelled
// contact arrives as a final WM_TOUCH / TOUCHEVENTF_UP. Keep a shared fallback
// so the panels' cancel path compiles and a probe can exercise it with a
// window message; a future SDK definition wins.
#ifndef WM_TOUCHCANCEL
#define WM_TOUCHCANCEL 0x0245
#endif

// What a panel does with the recognised gestures. A callback left empty is a
// no-op: chat / terminal / preview set pan and event, and the image viewer also
// sets zoom.
struct TouchCallbacks {
    // One-finger drag frames and release-inertia frames, in client pixels.
    // dx/dy are finger travel; scrolling panels subtract dy, panning adds it.
    std::function<void(int dx, int dy)> pan;
    // Start, Tap, ContextMenu, Pinch and End events. Change frames go to pan.
    std::function<void(const TouchEvent &event)> event;
    // Pinch accumulated into whole zoom steps; x/y are the gesture midpoint.
    std::function<void(int steps, int x, int y)> zoom;
};

// One TouchGesture / TouchInertia / TouchPinch per window. `attach` registers
// the HWND with TWF_WANTPALM and binds the callbacks; WM_TOUCH decodes through
// GetTouchInputInfo and feeds `dispatch`, the same entry point synthetic
// probes use. No digitizer is needed for the synthetic path.
class TouchWindow {
public:
    TouchWindow() = default;
    ~TouchWindow();
    TouchWindow(const TouchWindow &) = delete;
    TouchWindow &operator=(const TouchWindow &) = delete;

    // Registers `hwnd` with RegisterTouchWindow(TWF_WANTPALM) and binds the
    // callbacks. Pass a null HWND to bind the recogniser without registering
    // anything (synthetic tests). Returns whether registration succeeded.
    bool attach(HWND hwnd, TouchCallbacks callbacks, const TouchConfig &config = {});
    void detach();

    HWND hwnd() const { return hwnd_; }
    bool attached() const { return hwnd_ != nullptr; }
    bool registered() const { return registered_; }

    void setConfig(const TouchConfig &config) { gesture_.setConfig(config); }
    const TouchConfig &config() const { return gesture_.config(); }

    // Handles WM_TOUCH (wParam = touch count, lParam = HTOUCHINPUT).
    bool handleTouchMessage(WPARAM wParam, LPARAM lParam);
    // WM_TOUCHCANCEL: forget the fingers and stop any glide.
    void cancel();

    // The path WM_TOUCH and probes share: feed samples at `nowMs`.
    void dispatch(const TouchPoint *points, size_t count, long long nowMs);
    void dispatch(const std::vector<TouchPoint> &points, long long nowMs) {
        dispatch(points.data(), points.size(), nowMs);
    }

    // One inertia frame. Returns true while the flick should keep its timer.
    bool tickInertia(long long nowMs);
    bool inertiaRunning() const { return inertia_.running(); }
    void setInertiaEnabled(bool enabled) { inertiaEnabled_ = enabled; }
    bool inertiaEnabled() const { return inertiaEnabled_; }

    const TouchGesture &gesture() const { return gesture_; }

private:
    void apply(const std::vector<TouchEvent> &events, long long nowMs);
    void stopInertia();

    HWND hwnd_ = nullptr;
    bool registered_ = false;
    bool inertiaEnabled_ = true;
    TouchGesture gesture_;
    TouchInertia inertia_;
    TouchPinch pinch_;
    TouchCallbacks callbacks_;
};

}  // namespace nc
