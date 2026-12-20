// NightCode - Win32 touch glue. See touchwin.hpp and touch.hpp.
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#ifndef WINVER
#define WINVER 0x0A00
#endif

#include "touchwin.hpp"

#include <utility>
#include <vector>

namespace nc {

TouchWindow::~TouchWindow() { detach(); }

void TouchWindow::stopInertia() {
    inertia_.stop();
    if (hwnd_ && IsWindow(hwnd_)) KillTimer(hwnd_, kTouchInertiaTimerId);
}

bool TouchWindow::attach(HWND hwnd, TouchCallbacks callbacks, const TouchConfig &config) {
    if (hwnd_ && hwnd_ != hwnd) detach();
    hwnd_ = hwnd;
    callbacks_ = std::move(callbacks);
    gesture_.setConfig(config);
    registered_ = false;
    if (hwnd_) {
        // TWF_WANTPALM: a resting palm must not scroll the panel.
        registered_ = RegisterTouchWindow(hwnd_, TWF_WANTPALM) != FALSE;
    }
    return registered_;
}

void TouchWindow::detach() {
    stopInertia();
    if (hwnd_ && IsWindow(hwnd_)) {
        if (registered_) UnregisterTouchWindow(hwnd_);
    }
    registered_ = false;
    hwnd_ = nullptr;
    std::vector<TouchEvent> discarded;
    gesture_.cancel(discarded);
    pinch_.reset();
    callbacks_ = TouchCallbacks{};
}

void TouchWindow::cancel() {
    std::vector<TouchEvent> discarded;
    gesture_.cancel(discarded);
    stopInertia();
    pinch_.reset();
}

bool TouchWindow::handleTouchMessage(WPARAM wParam, LPARAM lParam) {
    const UINT count = static_cast<UINT>(wParam);
    if (!hwnd_ || count == 0) return false;
    std::vector<TOUCHINPUT> inputs(count);
    const BOOL ok = GetTouchInputInfo(reinterpret_cast<HTOUCHINPUT>(lParam), count,
                                      inputs.data(), sizeof(TOUCHINPUT));
    std::vector<TouchPoint> points;
    if (ok) {
        points.reserve(count);
        for (const TOUCHINPUT &input : inputs) {
            // TOUCHINPUT coordinates are screen pixels in hundredths.
            POINT point{TOUCH_COORD_TO_PIXEL(input.x), TOUCH_COORD_TO_PIXEL(input.y)};
            ScreenToClient(hwnd_, &point);
            TouchPoint sample;
            sample.id = static_cast<int>(input.dwID);
            sample.x = point.x;
            sample.y = point.y;
            if (input.dwFlags & TOUCHEVENTF_DOWN) {
                sample.phase = TouchPoint::Phase::Down;
            } else if (input.dwFlags & TOUCHEVENTF_UP) {
                sample.phase = TouchPoint::Phase::Up;
            } else {
                sample.phase = TouchPoint::Phase::Move;
            }
            points.push_back(sample);
        }
    }
    CloseTouchInputHandle(reinterpret_cast<HTOUCHINPUT>(lParam));
    if (!ok) return true;
    dispatch(points.data(), points.size(), static_cast<long long>(GetTickCount64()));
    return true;
}

void TouchWindow::dispatch(const TouchPoint *points, size_t count, long long nowMs) {
    if (!points || count == 0) return;
    std::vector<TouchEvent> events;
    events.reserve(count * 2);
    for (size_t i = 0; i < count; ++i) {
        const TouchPoint &point = points[i];
        switch (point.phase) {
            case TouchPoint::Phase::Down:
                gesture_.down(point.id, point.x, point.y, nowMs, events);
                break;
            case TouchPoint::Phase::Move:
                gesture_.move(point.id, point.x, point.y, nowMs, events);
                break;
            case TouchPoint::Phase::Up:
                gesture_.up(point.id, point.x, point.y, nowMs, events);
                break;
        }
    }
    apply(events, nowMs);
}

void TouchWindow::apply(const std::vector<TouchEvent> &events, long long nowMs) {
    for (const TouchEvent &event : events) {
        switch (event.type) {
            case TouchEventType::Start:
                stopInertia();
                pinch_.reset();
                if (callbacks_.event) callbacks_.event(event);
                break;
            case TouchEventType::Change:
                if (callbacks_.pan) callbacks_.pan(event.dx, event.dy);
                break;
            case TouchEventType::Tap:
            case TouchEventType::ContextMenu:
                if (callbacks_.event) callbacks_.event(event);
                break;
            case TouchEventType::Pinch:
                if (callbacks_.zoom) {
                    if (!pinch_.active()) pinch_.begin();
                    const int steps =
                        pinch_.update(event.scale, gesture_.config().pinchStepPercent);
                    if (steps != 0) callbacks_.zoom(steps, event.x, event.y);
                }
                if (callbacks_.event) callbacks_.event(event);
                break;
            case TouchEventType::End:
                pinch_.reset();
                if (callbacks_.event) callbacks_.event(event);
                if (inertiaEnabled_ && (event.vx != 0.0 || event.vy != 0.0)) {
                    inertia_.start(event.vx, event.vy, nowMs, gesture_.config().scrollFriction);
                    if (inertia_.running() && hwnd_ && IsWindow(hwnd_)) {
                        SetTimer(hwnd_, kTouchInertiaTimerId, 16, nullptr);
                    }
                }
                break;
        }
    }
}

bool TouchWindow::tickInertia(long long nowMs) {
    int dx = 0;
    int dy = 0;
    if (!inertia_.step(nowMs, dx, dy)) {
        if (hwnd_ && IsWindow(hwnd_)) KillTimer(hwnd_, kTouchInertiaTimerId);
        return false;
    }
    if ((dx != 0 || dy != 0) && callbacks_.pan) callbacks_.pan(dx, dy);
    return true;
}

}  // namespace nc
