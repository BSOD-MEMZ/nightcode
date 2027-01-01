// TouchWindow glue: WM_TOUCH's decode path needs a digitizer, but the
// per-window recogniser callbacks and inertia stepping are pure enough to drive
// with synthetic nc::TouchPoint samples, the same way the panels' probes do.
// deps: touch.cpp wincompat.cpp
#include "../src/touchwin.hpp"

#include <cstdio>
#include <vector>

namespace {

int failures = 0;

void check(bool condition, const char *what) {
    if (!condition) {
        std::printf("FAIL: %s\n", what);
        ++failures;
    }
}

struct Recorder {
    int panX = 0;
    int panY = 0;
    int panFrames = 0;
    int starts = 0;
    int ends = 0;
    int taps = 0;
    int tapCount = 0;
    int holds = 0;
    int pinchEvents = 0;
    int zoomSteps = 0;
    int zoomX = 0;
    int zoomY = 0;

    nc::TouchCallbacks callbacks() {
        nc::TouchCallbacks cb;
        cb.pan = [this](int dx, int dy) {
            panX += dx;
            panY += dy;
            ++panFrames;
        };
        cb.event = [this](const nc::TouchEvent &event) {
            switch (event.type) {
                case nc::TouchEventType::Start: ++starts; break;
                case nc::TouchEventType::End: ++ends; break;
                case nc::TouchEventType::Tap:
                    ++taps;
                    tapCount = event.tapCount;
                    break;
                case nc::TouchEventType::ContextMenu: ++holds; break;
                case nc::TouchEventType::Pinch: ++pinchEvents; break;
                case nc::TouchEventType::Change: break;
            }
        };
        cb.zoom = [this](int steps, int x, int y) {
            zoomSteps += steps;
            zoomX = x;
            zoomY = y;
        };
        return cb;
    }
};

void feed(nc::TouchWindow &touch, int id, int x, int y, nc::TouchPoint::Phase phase,
          long long nowMs) {
    nc::TouchPoint point{id, x, y, phase};
    touch.dispatch(&point, 1, nowMs);
}

}  // namespace

int main() {
    // A tap is one Tap callback and nothing else; the recogniser is bound
    // without a window, which is how the synthetic probe path works.
    {
        nc::TouchWindow touch;
        Recorder rec;
        touch.attach(nullptr, rec.callbacks());
        feed(touch, 1, 100, 100, nc::TouchPoint::Phase::Down, 0);
        feed(touch, 1, 103, 102, nc::TouchPoint::Phase::Up, 100);
        check(rec.taps == 1, "tap callback fires once");
        check(rec.tapCount == 1, "first tap carries tapCount 1");
        check(rec.panFrames == 0, "a tap emits no pan");
        check(rec.holds == 0, "a tap is not a hold");
        check(rec.starts == 1 && rec.ends == 1, "tap has one Start and one End");
    }

    // A drag sends pan frames and no Tap, then inertia glides and stops.
    {
        nc::TouchWindow touch;
        Recorder rec;
        touch.attach(nullptr, rec.callbacks());
        feed(touch, 1, 200, 300, nc::TouchPoint::Phase::Down, 5000);
        for (int i = 1; i <= 4; ++i) {
            feed(touch, 1, 200, 300 - i * 20, nc::TouchPoint::Phase::Move, 5000 + i * 16);
        }
        feed(touch, 1, 200, 220, nc::TouchPoint::Phase::Up, 5080);
        check(rec.panFrames == 4, "each drag sample is one pan frame");
        check(rec.panY == -80, "pan deltas accumulate to the finger travel");
        check(rec.taps == 0, "a drag is never a tap");
        check(touch.inertiaRunning(), "a fast release starts inertia");
        int frames = 0;
        long long now = 5096;
        while (frames < 1000 && touch.tickInertia(now)) {
            now += 16;
            ++frames;
        }
        check(frames > 0, "inertia steps at least once");
        check(rec.panY < -80, "inertia continues the scroll");
        check(!touch.inertiaRunning(), "inertia stops by itself");
    }

    // A hold longer than the delay is a ContextMenu, not a Tap.
    {
        nc::TouchWindow touch;
        Recorder rec;
        touch.attach(nullptr, rec.callbacks());
        feed(touch, 1, 50, 50, nc::TouchPoint::Phase::Down, 100);
        feed(touch, 1, 50, 50, nc::TouchPoint::Phase::Up, 850);
        check(rec.holds == 1, "hold emits ContextMenu");
        check(rec.taps == 0, "hold is not a tap");
    }

    // Two fingers spread into a pinch: whole zoom steps and the midpoint are
    // reported, and a pinch never starts inertia or a tap.
    {
        nc::TouchWindow touch;
        Recorder rec;
        nc::TouchConfig config;
        config.pinchStepPercent = 20;
        touch.attach(nullptr, rec.callbacks(), config);
        feed(touch, 1, 100, 100, nc::TouchPoint::Phase::Down, 1000);
        feed(touch, 2, 200, 100, nc::TouchPoint::Phase::Down, 1010);
        feed(touch, 2, 300, 100, nc::TouchPoint::Phase::Move, 1020);
        feed(touch, 2, 300, 100, nc::TouchPoint::Phase::Up, 1030);
        feed(touch, 1, 100, 100, nc::TouchPoint::Phase::Up, 1040);
        check(rec.pinchEvents == 1, "the spread is one Pinch event");
        check(rec.zoomSteps == 3, "a doubling spread is three 20% zoom steps");
        check(rec.zoomX == 200 && rec.zoomY == 100, "pinch reports the gesture midpoint");
        check(rec.panFrames == 0, "a pinch emits no pan");
        check(rec.taps == 0, "a pinch is not a tap");
        check(!touch.inertiaRunning(), "a pinch starts no inertia");
    }

    // A borrowed finger stream (WM_TOUCHCANCEL) is forgotten without a tap.
    {
        nc::TouchWindow touch;
        Recorder rec;
        touch.attach(nullptr, rec.callbacks());
        feed(touch, 1, 10, 10, nc::TouchPoint::Phase::Down, 100);
        feed(touch, 1, 10, 100, nc::TouchPoint::Phase::Move, 200);
        touch.cancel();
        feed(touch, 1, 10, 100, nc::TouchPoint::Phase::Up, 300);
        check(rec.taps == 0, "a cancelled gesture cannot become a tap");
        check(!touch.inertiaRunning(), "cancel leaves no inertial glide");
    }

    if (failures == 0) {
        std::printf("all touchwin tests passed\n");
        return 0;
    }
    std::printf("%d touchwin test(s) failed\n", failures);
    return 1;
}
