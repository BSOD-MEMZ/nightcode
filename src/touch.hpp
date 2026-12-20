// NightCode - touch input model.
//
// Windows delivers touch as WM_TOUCH with one TOUCHINPUT per finger; nothing in
// Scintilla or in a plain Win32 window turns those into scrolling, tapping or
// zooming. This file is the pure part of the adaptation: it turns a finger
// sequence into the gesture events the shell acts on, and models the release
// inertia. No Win32 here, so tests/touch_test.cpp can drive it with fake
// timestamps.
//
// The gesture rules are not invented: the thresholds mirror VS Code's own
// `Gesture` (src/vs/base/browser/touch.ts) so that a finger behaves the same way
// it does in the editor this project is a clone of:
//
//   HOLD_DELAY           700 ms   touch.ts:73
//   tap slop             30 px    touch.ts:194-203 ("< 30" on both axes)
//   double-tap window    400 ms   touch.ts:84  CLEAR_TAP_COUNT_TIME
//   inertia friction  -0.005 px/ms touch.ts:71  SCROLL_FRICTION
//
// VS Code dispatches Tap / Contextmenu on touch *end* (not while held), and the
// inertia starts from the last few samples, not the whole gesture; both are
// reproduced here so the platform-specific wiring in main.cpp stays dumb.
#pragma once

#include <array>
#include <vector>

namespace nc {

// One finger sample, in window client pixels (device pixels; the shell only
// needs them for children it owns, so logical pixels are not involved).
struct TouchPoint {
    enum class Phase { Down, Move, Up };
    int id = 0;
    int x = 0;
    int y = 0;
    Phase phase = Phase::Down;
};

// Thresholds. The defaults are VS Code's; the shell overrides hold/slop/window
// from themes/tokens.json (they are metrics, like every other number the UI
// uses) and keeps the friction here because it is a physics constant, not a
// layout one.
struct TouchConfig {
    int holdDelayMs = 700;           // touch.ts:73 HOLD_DELAY
    int tapSlop = 30;                // touch.ts:194-203
    int tapCountWindowMs = 400;      // touch.ts:84 CLEAR_TAP_COUNT_TIME
    double scrollFriction = -0.005;  // touch.ts:71 SCROLL_FRICTION (px/ms per ms)
    int pinchStepPercent = 20;       // inferred: 20 % pinch spread = one zoom step
};

enum class TouchEventType {
    Start,       // a finger went down
    Change,      // translation while one finger is down (dx/dy)
    Tap,         // released without moving; tapCount says 1 or 2 (touch.ts)
    ContextMenu, // held for holdDelayMs without moving, then released
    Pinch,       // two fingers: scale is this move's distance ratio
    End,         // last finger lifted; vx/vy carry the release velocity
};

struct TouchEvent {
    TouchEventType type = TouchEventType::End;
    int id = 0;
    int x = 0;
    int y = 0;
    int dx = 0;
    int dy = 0;
    int tapCount = 0;     // Tap only: 1 = single, 2 = double
    double scale = 1.0;   // Pinch only: distance ratio for this move
    double vx = 0;        // End only: px/ms, signed
    double vy = 0;
};

// Recognises the gestures of one window. A gesture belongs to the window the
// finger went down on, so the shell keeps one of these per touch target.
class TouchGesture {
public:
    TouchGesture() = default;
    explicit TouchGesture(TouchConfig config) : config_(config) {}

    void setConfig(const TouchConfig &config) { config_ = config; }
    const TouchConfig &config() const { return config_; }

    void down(int id, int x, int y, long long nowMs, std::vector<TouchEvent> &out);
    void move(int id, int x, int y, long long nowMs, std::vector<TouchEvent> &out);
    void up(int id, int x, int y, long long nowMs, std::vector<TouchEvent> &out);

    // Forget every finger without emitting a gesture (the window was hidden,
    // another window took the touch, the app is closing).
    void cancel(std::vector<TouchEvent> &out);

    bool active() const { return !touches_.empty(); }
    int activeCount() const { return static_cast<int>(touches_.size()); }
    // The current gesture moved further than the tap slop, i.e. it is a pan.
    bool panned() const { return moved_; }
    // tapCount that the next Tap would carry (1, or 2 within the window).
    int nextTapCount(long long nowMs) const;

private:
    struct Finger {
        int id = 0;
        int startX = 0;
        int startY = 0;
        int lastX = 0;
        int lastY = 0;
        long long startMs = 0;
        // VS Code keeps the last four samples to average the release speed.
        std::array<long long, 4> times{};
        std::array<int, 4> xs{};
        std::array<int, 4> ys{};
        int samples = 0;
    };

    Finger *find(int id);
    void pushSample(Finger &finger, long long nowMs, int x, int y);
    void computePinch(std::vector<TouchEvent> &out);
    double pinchDistance() const;

    TouchConfig config_{};
    std::vector<Finger> touches_;
    double pinchLast_ = 0;
    bool moved_ = false;
    bool pinched_ = false;  // the gesture was a pinch: never a tap, never inertia
    bool hasTap_ = false;
    long long lastTapMs_ = 0;
    int lastTapCount_ = 0;
    long long lastEventMs_ = 0;
    // Two-finger tap: both fingers down and up within the hold delay without
    // leaving the tap slop or spreading into a pinch. It emits the same
    // ContextMenu event as a single-finger hold.
    bool twoFingerTapCandidate_ = false;
    bool twoFingerTapPending_ = false;
    int twoFingerTapX_ = 0;
    int twoFingerTapY_ = 0;
};

// Release inertia. VS Code's model: speed is |Δposition| / Δtime of the
// gesture's last samples, then friction is added every frame and the remaining
// speed is multiplied by the frame's duration (touch.ts:298-330).
class TouchInertia {
public:
    void start(double vx, double vy, long long nowMs, double friction);
    // Advances one frame; returns false once the flick has stopped. dx/dy are
    // the pixels to scroll this frame.
    bool step(long long nowMs, int &dx, int &dy);
    bool running() const { return running_; }
    void stop() { running_ = false; }

private:
    bool running_ = false;
    double speedX_ = 0;
    double speedY_ = 0;
    double dirX_ = 0;
    double dirY_ = 0;
    double friction_ = -0.005;
    long long lastMs_ = 0;
};

// Accumulates pinch distance changes into whole zoom steps, so a slow pinch does
// not jitter the font size one point at a time.
class TouchPinch {
public:
    // Starts a pinch; the accumulator is cleared.
    void begin();
    // `scale` is this move's distance ratio (current / previous). Returns the
    // number of zoom steps to apply now (negative = zoom out) and consumes them.
    int update(double scale, int stepPercent);
    void reset();
    bool active() const { return active_; }

private:
    bool active_ = false;
    double accumLog2_ = 0;
};

}  // namespace nc
