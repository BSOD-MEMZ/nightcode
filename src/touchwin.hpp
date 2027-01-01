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

// WM_POINTERDOWN and friends are Windows 8 messages, so the Windows 7-targeted
// headers do not define them. The numbers are stable and the handlers only run
// when the OS actually delivers such a message (Windows 8+); defining them
// keeps the pointer path compiled without a static import.
#ifndef WM_POINTERDOWN
#define WM_POINTERDOWN 0x0246
#endif
#ifndef WM_POINTERUPDATE
#define WM_POINTERUPDATE 0x0245
#endif
#ifndef WM_POINTERUP
#define WM_POINTERUP 0x0247
#endif
#ifndef WM_POINTERCAPTURECHANGED
#define WM_POINTERCAPTURECHANGED 0x024c
#endif

namespace nc {

// Timer id for release inertia on the target window. The owner forwards
// WM_TIMER with this id to TouchWindow::tickInertia(); the helper arms it on
// the End event and kills it when the flick stops.
inline constexpr UINT_PTR kTouchInertiaTimerId = 0x7A01;

// NOTE: there is no WM_TOUCHCANCEL in Win32. An earlier fallback defined it as
// 0x0245, which is WM_POINTERUPDATE: every touch move on Windows 10/11 was
// swallowed by the "cancel" case, which is why the preview/image/hex/chat/
// terminal panels ignored touch scrolling. Pointer input is handled explicitly
// through WM_POINTER now.

// True when a mouse message was synthesised from a touch contact (the
// GetMessageExtraInfo tablet signature with the touch bit set). Windows posts
// these even to windows registered for touch, so a touch drag would otherwise
// run both the WM_TOUCH/WM_POINTER handler and Scintilla's/panel's mouse
// handler (selecting text while scrolling, double-activating links, double
// panning). Panels drop them at the top of their window proc.
bool isTouchPromotedMouseInput();

// True for the mouse messages a touch contact can be promoted into.
inline bool isTouchMouseMessage(UINT msg) {
    return msg == WM_MOUSEMOVE || msg == WM_LBUTTONDOWN || msg == WM_LBUTTONUP ||
           msg == WM_LBUTTONDBLCLK || msg == WM_RBUTTONDOWN || msg == WM_RBUTTONUP ||
           msg == WM_RBUTTONDBLCLK || msg == WM_MOUSEWHEEL;
}

// While a touch handler replays a synthetic mouse click with SendMessage the
// thread's "last message" extra info still belongs to the touch, which would
// make the replayed click look touch-promoted. Constructing this guard around
// the replay keeps isTouchPromotedMouseInput() false for it.
class TouchReplayGuard {
public:
    TouchReplayGuard();
    ~TouchReplayGuard();
    TouchReplayGuard(const TouchReplayGuard &) = delete;
    TouchReplayGuard &operator=(const TouchReplayGuard &) = delete;
};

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
    // Handles WM_POINTERDOWN / UPDATE / UP / CAPTURECHANGED. Windows 10/11
    // delivers touch as pointer messages (GetPointerInfo gives the client
    // position); once a touch pointer is seen the panel stops consuming
    // WM_TOUCH so one contact is never fed to the recogniser twice. Falls back
    // to WM_TOUCH alone on systems that do not send pointer messages.
    bool handlePointerMessage(UINT msg, WPARAM wParam, LPARAM lParam);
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
    // Pointer input path (WM_POINTER). pointerSeen_ latches on the first touch
    // pointer so WM_TOUCH duplicates of the same contacts are ignored.
    bool pointerSeen_ = false;
    struct ActivePointer {
        UINT32 id;
        POINT last;
    };
    std::vector<ActivePointer> activePointers_;
    TouchGesture gesture_;
    TouchInertia inertia_;
    TouchPinch pinch_;
    TouchCallbacks callbacks_;
};

}  // namespace nc
