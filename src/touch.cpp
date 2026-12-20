// NightCode - touch input model. See touch.hpp for the rules and their sources.
#include "touch.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace nc {

namespace {

int axisDistance(int a, int b) { return std::abs(a - b); }

}  // namespace

TouchGesture::Finger *TouchGesture::find(int id) {
    for (Finger &finger : touches_) {
        if (finger.id == id) return &finger;
    }
    return nullptr;
}

void TouchGesture::pushSample(Finger &finger, long long nowMs, int x, int y) {
    if (finger.samples >= static_cast<int>(finger.times.size())) {
        for (int i = 1; i < finger.samples; ++i) {
            finger.times[i - 1] = finger.times[i];
            finger.xs[i - 1] = finger.xs[i];
            finger.ys[i - 1] = finger.ys[i];
        }
        finger.samples = static_cast<int>(finger.times.size()) - 1;
    }
    finger.times[finger.samples] = nowMs;
    finger.xs[finger.samples] = x;
    finger.ys[finger.samples] = y;
    ++finger.samples;
}

double TouchGesture::pinchDistance() const {
    if (touches_.size() < 2) return 0;
    const double dx = static_cast<double>(touches_[0].lastX - touches_[1].lastX);
    const double dy = static_cast<double>(touches_[0].lastY - touches_[1].lastY);
    return std::sqrt(dx * dx + dy * dy);
}

void TouchGesture::computePinch(std::vector<TouchEvent> &out) {
    const double distance = pinchDistance();
    if (pinchLast_ <= 0) {
        pinchLast_ = distance;
        return;
    }
    if (distance <= 0) return;
    const double scale = distance / pinchLast_;
    pinchLast_ = distance;
    if (std::abs(scale - 1.0) < 1e-6) return;
    TouchEvent event;
    event.type = TouchEventType::Pinch;
    event.id = touches_[0].id;
    event.x = (touches_[0].lastX + touches_[1].lastX) / 2;
    event.y = (touches_[0].lastY + touches_[1].lastY) / 2;
    event.scale = scale;
    out.push_back(event);
}

void TouchGesture::down(int id, int x, int y, long long nowMs,
                        std::vector<TouchEvent> &out) {
    if (find(id)) return;  // duplicated DOWN for a finger we already track
    // A finger that has produced no event for the hold delay is a leftover, not a
    // second finger: a modal menu (or a system gesture) took the rest of its
    // stream. Without this, the next tap would be read as a pinch and do nothing.
    if (!touches_.empty() && nowMs - lastEventMs_ >= config_.holdDelayMs) {
        touches_.clear();
        moved_ = false;
        pinched_ = false;
        pinchLast_ = 0;
    }
    if (touches_.empty()) {
        // A new gesture. `moved_` describes the gesture, not the finger.
        moved_ = false;
        pinched_ = false;
        pinchLast_ = 0;
        twoFingerTapCandidate_ = false;
        twoFingerTapPending_ = false;
    }
    Finger finger;
    finger.id = id;
    finger.startX = x;
    finger.startY = y;
    finger.lastX = x;
    finger.lastY = y;
    finger.startMs = nowMs;
    pushSample(finger, nowMs, x, y);
    touches_.push_back(finger);

    if (touches_.size() == 2) {
        // Two fingers means a pinch, and a pinch is never a tap. Both fingers may
        // still lift inside the hold delay without moving into a two-finger tap.
        pinchLast_ = pinchDistance();
        moved_ = true;
        pinched_ = true;
        twoFingerTapCandidate_ = true;
        twoFingerTapPending_ = false;
    } else if (touches_.size() > 2) {
        twoFingerTapCandidate_ = false;
        twoFingerTapPending_ = false;
    }

    TouchEvent event;
    event.type = TouchEventType::Start;
    event.id = id;
    event.x = x;
    event.y = y;
    out.push_back(event);
    lastEventMs_ = nowMs;
}

void TouchGesture::move(int id, int x, int y, long long nowMs,
                        std::vector<TouchEvent> &out) {
    Finger *finger = find(id);
    if (!finger) return;
    const int dx = x - finger->lastX;
    const int dy = y - finger->lastY;
    finger->lastX = x;
    finger->lastY = y;
    if (dx == 0 && dy == 0) return;
    pushSample(*finger, nowMs, x, y);

    if (touches_.size() >= 2) {
        for (const Finger &f : touches_) {
            if (axisDistance(f.lastX, f.startX) >= config_.tapSlop ||
                axisDistance(f.lastY, f.startY) >= config_.tapSlop) {
                twoFingerTapCandidate_ = false;
                twoFingerTapPending_ = false;
                break;
            }
        }
        computePinch(out);
        return;
    }
    if (twoFingerTapPending_ &&
        (axisDistance(x, finger->startX) >= config_.tapSlop ||
         axisDistance(y, finger->startY) >= config_.tapSlop)) {
        twoFingerTapCandidate_ = false;
        twoFingerTapPending_ = false;
    }

    // VS Code compares each axis against the same 30 px slop (touch.ts:194).
    if (axisDistance(x, finger->startX) >= config_.tapSlop ||
        axisDistance(y, finger->startY) >= config_.tapSlop) {
        moved_ = true;
    }

    TouchEvent event;
    event.type = TouchEventType::Change;
    event.id = id;
    event.x = x;
    event.y = y;
    event.dx = dx;
    event.dy = dy;
    out.push_back(event);
    lastEventMs_ = nowMs;
}

void TouchGesture::up(int id, int x, int y, long long nowMs,
                      std::vector<TouchEvent> &out) {
    Finger *finger = find(id);
    if (!finger) return;
    lastEventMs_ = nowMs;
    const long long holdMs = nowMs - finger->startMs;
    const bool onlyFinger = touches_.size() == 1;
    const bool insideSlop = axisDistance(x, finger->startX) < config_.tapSlop &&
                            axisDistance(y, finger->startY) < config_.tapSlop;
    const bool twoFingerLift = twoFingerTapCandidate_ || twoFingerTapPending_;
    if (twoFingerTapCandidate_ && touches_.size() == 2) {
        // First of two fingers lifts. Wait for the second: only when it also lifts
        // inside the hold delay and slop does the pair become a two-finger tap.
        if (insideSlop && holdMs < config_.holdDelayMs) {
            int sumX = 0;
            int sumY = 0;
            for (const Finger &f : touches_) {
                sumX += (f.id == id) ? x : f.lastX;
                sumY += (f.id == id) ? y : f.lastY;
            }
            twoFingerTapX_ = sumX / 2;
            twoFingerTapY_ = sumY / 2;
            twoFingerTapPending_ = true;
        } else {
            twoFingerTapCandidate_ = false;
            twoFingerTapPending_ = false;
        }
    } else if (twoFingerTapPending_ && touches_.size() == 1) {
        if (insideSlop && holdMs < config_.holdDelayMs && twoFingerTapCandidate_) {
            TouchEvent event;
            event.type = TouchEventType::ContextMenu;
            event.id = id;
            event.x = twoFingerTapX_;
            event.y = twoFingerTapY_;
            out.push_back(event);
        }
        twoFingerTapCandidate_ = false;
        twoFingerTapPending_ = false;
    }

    // Release velocity, from the last few samples only (touch.ts:211-228).
    double vx = 0;
    double vy = 0;
    if (moved_ && onlyFinger && finger->samples >= 2) {
        const int last = finger->samples - 1;
        const double dt = static_cast<double>(finger->times[last] - finger->times[0]);
        if (dt > 0) {
            vx = static_cast<double>(finger->xs[last] - finger->xs[0]) / dt;
            vy = static_cast<double>(finger->ys[last] - finger->ys[0]) / dt;
        }
    }

    // VS Code decides Tap / Contextmenu on release. A gesture that scrolled is
    // never also a tap: it moved past the slop, and a click on top of a scroll
    // is the one thing a touch UI must not do.
    if (onlyFinger && !moved_ && insideSlop && !twoFingerLift) {
        TouchEvent event;
        event.type = holdMs < config_.holdDelayMs ? TouchEventType::Tap
                                                  : TouchEventType::ContextMenu;
        event.id = id;
        event.x = x;
        event.y = y;
        event.tapCount = holdMs < config_.holdDelayMs ? nextTapCount(nowMs) : 0;
        if (event.type == TouchEventType::Tap) {
            lastTapMs_ = nowMs;
            lastTapCount_ = event.tapCount;
            hasTap_ = true;
        }
        out.push_back(event);
    }

    touches_.erase(touches_.begin() + (finger - touches_.data()));
    if (touches_.empty()) {
        TouchEvent end;
        end.type = TouchEventType::End;
        end.id = id;
        end.x = x;
        end.y = y;
        end.vx = (moved_ && !pinched_) ? vx : 0.0;
        end.vy = (moved_ && !pinched_) ? vy : 0.0;
        out.push_back(end);
        moved_ = false;
        pinched_ = false;
        pinchLast_ = 0;
    } else {
        // A pinch that lost one finger stays a pinch until the hand is up.
        pinchLast_ = 0;
    }
}

void TouchGesture::cancel(std::vector<TouchEvent> &out) {
    if (touches_.empty()) return;
    TouchEvent end;
    end.type = TouchEventType::End;
    out.push_back(end);
    touches_.clear();
    moved_ = false;
    pinched_ = false;
    pinchLast_ = 0;
    twoFingerTapCandidate_ = false;
    twoFingerTapPending_ = false;
}

int TouchGesture::nextTapCount(long long nowMs) const {
    if (!hasTap_) return 1;
    if (nowMs - lastTapMs_ > config_.tapCountWindowMs) return 1;
    return 2;  // touch.ts:256-262 never counts past a double tap
}

void TouchInertia::start(double vx, double vy, long long nowMs, double friction) {
    dirX_ = vx > 0 ? 1.0 : (vx < 0 ? -1.0 : 0.0);
    dirY_ = vy > 0 ? 1.0 : (vy < 0 ? -1.0 : 0.0);
    speedX_ = std::abs(vx);
    speedY_ = std::abs(vy);
    friction_ = friction < 0 ? friction : -0.005;
    lastMs_ = nowMs;
    running_ = speedX_ > 0 || speedY_ > 0;
}

bool TouchInertia::step(long long nowMs, int &dx, int &dy) {
    dx = 0;
    dy = 0;
    if (!running_) return false;
    const long long elapsed = nowMs - lastMs_;
    if (elapsed <= 0) return running_;
    lastMs_ = nowMs;
    const double dt = static_cast<double>(elapsed);
    speedX_ += friction_ * dt;
    speedY_ += friction_ * dt;

    bool moving = false;
    if (speedX_ > 0) {
        dx = static_cast<int>(std::lround(dirX_ * speedX_ * dt));
        moving = true;
    }
    if (speedY_ > 0) {
        dy = static_cast<int>(std::lround(dirY_ * speedY_ * dt));
        moving = true;
    }
    if (!moving) running_ = false;
    return moving;
}

void TouchPinch::begin() {
    active_ = true;
    accumLog2_ = 0;
}

void TouchPinch::reset() {
    active_ = false;
    accumLog2_ = 0;
}

int TouchPinch::update(double scale, int stepPercent) {
    if (!active_) return 0;
    if (scale <= 0) return 0;
    const double step =
        std::log2(1.0 + static_cast<double>(stepPercent < 1 ? 1 : stepPercent) / 100.0);
    if (step <= 0) return 0;
    accumLog2_ += std::log2(scale);
    const int steps = static_cast<int>(accumLog2_ / step);
    accumLog2_ -= steps * step;
    // Keep the remainder bounded so a fast pinch does not bank a huge step.
    accumLog2_ = std::max(-step, std::min(step, accumLog2_));
    return steps;
}

}  // namespace nc
