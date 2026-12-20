// Touch gesture model: tap / hold / pan / pinch / release inertia. No window:
// the recogniser is fed synthetic samples so the thresholds VS Code uses
// (700 ms hold, 30 px slop, 400 ms double-tap window) are pinned down here.
#include "../src/touch.hpp"

#include <cmath>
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

int countType(const std::vector<nc::TouchEvent> &events, nc::TouchEventType type) {
    int n = 0;
    for (const nc::TouchEvent &event : events) {
        if (event.type == type) ++n;
    }
    return n;
}

const nc::TouchEvent *findType(const std::vector<nc::TouchEvent> &events,
                               nc::TouchEventType type) {
    for (const nc::TouchEvent &event : events) {
        if (event.type == type) return &event;
    }
    return nullptr;
}

}  // namespace

int main() {
    // A tap: finger down, tiny drift, released before the hold delay.
    {
        nc::TouchGesture gesture;
        std::vector<nc::TouchEvent> events;
        gesture.down(1, 100, 100, 1000, events);
        gesture.up(1, 103, 102, 1100, events);
        const nc::TouchEvent *tap = findType(events, nc::TouchEventType::Tap);
        check(tap != nullptr, "short still press is a tap");
        check(tap && tap->tapCount == 1, "first tap counts as one");
        check(tap && tap->x == 103 && tap->y == 102, "tap reports the release point");
        check(countType(events, nc::TouchEventType::Change) == 0, "a tap emits no Change");
        check(!gesture.active(), "tap releases the finger");
    }

    // A second tap within 400 ms is a double tap (touch.ts:84).
    {
        nc::TouchGesture gesture;
        std::vector<nc::TouchEvent> events;
        gesture.down(1, 10, 10, 2000, events);
        gesture.up(1, 10, 10, 2060, events);
        gesture.down(1, 12, 11, 2150, events);
        gesture.up(1, 12, 11, 2200, events);
        int taps = 0;
        int second = 0;
        for (const nc::TouchEvent &event : events) {
            if (event.type != nc::TouchEventType::Tap) continue;
            ++taps;
            if (taps == 2) second = event.tapCount;
        }
        check(taps == 2, "two quick presses are two taps");
        check(second == 2, "the second tap within the window counts as a double tap");
    }

    // The window expires: a slow second tap is a single tap again.
    {
        nc::TouchGesture gesture;
        std::vector<nc::TouchEvent> events;
        gesture.down(1, 10, 10, 3000, events);
        gesture.up(1, 10, 10, 3050, events);
        gesture.down(1, 10, 10, 3600, events);
        gesture.up(1, 10, 10, 3650, events);
        int lastCount = 0;
        for (const nc::TouchEvent &event : events) {
            if (event.type == nc::TouchEventType::Tap) lastCount = event.tapCount;
        }
        check(lastCount == 1, "a tap after 400 ms starts the count again");
    }

    // Holding without moving is the context-menu gesture, and it is decided on
    // release, exactly like VS Code's HOLD_DELAY branch.
    {
        nc::TouchGesture gesture;
        std::vector<nc::TouchEvent> events;
        gesture.down(1, 200, 300, 4000, events);
        gesture.up(1, 202, 301, 4700, events);
        check(countType(events, nc::TouchEventType::ContextMenu) == 1,
              "a 700 ms hold asks for the context menu");
        check(countType(events, nc::TouchEventType::Tap) == 0, "a hold is not a tap");
    }

    // Dragging is a pan: Change events with translations, no tap, and the
    // release carries an inertia velocity.
    {
        nc::TouchGesture gesture;
        std::vector<nc::TouchEvent> events;
        gesture.down(1, 400, 400, 5000, events);
        int accumulated = 0;
        for (int i = 1; i <= 4; ++i) {
            gesture.move(1, 400, 400 - i * 20, 5000 + i * 16, events);
            accumulated += 20;
        }
        check(gesture.panned(), "a 80 px drag counts as a pan");
        check(countType(events, nc::TouchEventType::Change) == 4, "each move is a Change");
        int sum = 0;
        for (const nc::TouchEvent &event : events) sum += event.dy;
        check(sum == -accumulated, "Change translations accumulate to the finger travel");
        gesture.up(1, 400, 320, 5064, events);
        const nc::TouchEvent *end = findType(events, nc::TouchEventType::End);
        check(end != nullptr, "pan ends with an End event");
        check(end && end->vy < -0.5, "an upward flick reports an upward velocity");
        check(countType(events, nc::TouchEventType::Tap) == 0, "a pan is never a tap");
        check(!gesture.active(), "pan releases the finger");
    }

    // A small wiggle still leaves a tap; VS Code emits Change for every move.
    {
        nc::TouchGesture gesture;
        std::vector<nc::TouchEvent> events;
        gesture.down(1, 50, 50, 6000, events);
        gesture.move(1, 60, 58, 6010, events);
        gesture.up(1, 60, 58, 6040, events);
        check(countType(events, nc::TouchEventType::Change) == 1, "a small wiggle is a Change");
        check(countType(events, nc::TouchEventType::Tap) == 1, "a 10 px wiggle is still a tap");
        const nc::TouchEvent *end = findType(events, nc::TouchEventType::End);
        check(end && end->vx == 0.0 && end->vy == 0.0, "a tap starts no inertia");
    }

    // Two fingers are a pinch: the scale is the distance ratio, and there is
    // no tap and no inertia afterwards.
    {
        nc::TouchGesture gesture;
        std::vector<nc::TouchEvent> events;
        gesture.down(1, 300, 300, 7000, events);
        gesture.down(2, 400, 300, 7010, events);
        gesture.move(2, 500, 300, 7020, events);  // distance 100 -> 200
        gesture.up(2, 500, 300, 7030, events);
        gesture.up(1, 300, 300, 7040, events);
        const nc::TouchEvent *pinch = findType(events, nc::TouchEventType::Pinch);
        check(pinch != nullptr, "two-finger spread is a pinch");
        check(pinch && std::abs(pinch->scale - 2.0) < 0.001, "pinch reports the distance ratio");
        check(countType(events, nc::TouchEventType::Tap) == 0, "a pinch is not a tap");
        const nc::TouchEvent *end = findType(events, nc::TouchEventType::End);
        check(end && end->vx == 0.0 && end->vy == 0.0, "a pinch starts no inertia");
    }

    // Inertia mirrors touch.ts:298-330: friction is added per millisecond and
    // the remaining speed is multiplied by the frame duration.
    {
        nc::TouchInertia inertia;
        inertia.start(2.0, 0.0, 10000, -0.005);
        int dx = 0;
        int dy = 0;
        int total = 0;
        int frames = 0;
        long long now = 10000;
        while (frames < 400 && inertia.step(now, dx, dy)) {
            check(dx >= 0, "inertia keeps the flick direction");
            total += dx;
            now += 16;
            ++frames;
        }
        check(frames > 5, "a 2 px/ms flick runs for several frames");
        check(total > 100, "inertia carries the content further than the finger");
        check(!inertia.running(), "inertia stops by itself");

        // A leftward flick moves left.
        nc::TouchInertia left;
        left.start(-1.0, 0.0, 0, -0.005);
        int ldx = 0;
        int ldy = 0;
        check(left.step(16, ldx, ldy) && ldx < 0, "a leftward flick steps left");
    }

    // Pinch accumulation turns a spread into whole zoom steps.
    {
        nc::TouchPinch pinch;
        pinch.begin();
        check(pinch.update(1.10, 20) == 0, "a 10 % spread is below one 20 % step");
        check(pinch.update(1.4545, 20) == 2, "a 60 % spread is two steps");
        check(pinch.update(1.0, 20) == 0, "no movement, no steps");
        check(pinch.update(1.25, 20) == 1, "the remainder carries into the next step");
        pinch.reset();
        check(!pinch.active(), "reset ends the pinch");
    }

    // Two stationary fingers that lift within the hold delay are a context menu,
    // not a pinch and not a pair of taps.
    {
        nc::TouchGesture gesture;
        std::vector<nc::TouchEvent> events;
        gesture.down(1, 100, 100, 40000, events);
        gesture.down(2, 160, 100, 40010, events);
        gesture.up(1, 100, 100, 40080, events);
        gesture.up(2, 160, 100, 40120, events);
        check(countType(events, nc::TouchEventType::ContextMenu) == 1,
              "two-finger tap asks for the context menu");
        check(countType(events, nc::TouchEventType::Tap) == 0,
              "two-finger tap is not an ordinary tap");
        const nc::TouchEvent *menu = findType(events, nc::TouchEventType::ContextMenu);
        check(menu && menu->x == 130 && menu->y == 100,
              "two-finger tap is reported at the midpoint");
    }
    // Spreading the two fingers is still a pinch, never a two-finger tap.
    {
        nc::TouchGesture gesture;
        std::vector<nc::TouchEvent> events;
        gesture.down(1, 100, 100, 41000, events);
        gesture.down(2, 160, 100, 41010, events);
        gesture.move(2, 220, 100, 41060, events);
        gesture.up(1, 100, 100, 41100, events);
        gesture.up(2, 220, 100, 41120, events);
        check(countType(events, nc::TouchEventType::ContextMenu) == 0,
              "a spread pinch is not a two-finger tap");
        check(countType(events, nc::TouchEventType::Pinch) > 0, "the spread is still a pinch");
    }
    // A two-finger tap that is held past the delay is not a context menu either.
    {
        nc::TouchGesture gesture;
        std::vector<nc::TouchEvent> events;
        gesture.down(1, 100, 100, 42000, events);
        gesture.down(2, 160, 100, 42010, events);
        gesture.up(1, 100, 100, 42800, events);
        gesture.up(2, 160, 100, 42820, events);
        check(countType(events, nc::TouchEventType::ContextMenu) == 0,
              "a slow two-finger release is not a context menu");
    }

    // Cancelling (window hidden, touch redirected) drops the gesture cleanly.
    {
        nc::TouchGesture gesture;
        std::vector<nc::TouchEvent> events;
        gesture.down(1, 10, 10, 20000, events);
        gesture.cancel(events);
        check(!gesture.active(), "cancel forgets the finger");
        check(countType(events, nc::TouchEventType::End) == 1, "cancel emits one End");
    }

    // A finger whose stream was taken away (a modal menu, a system gesture) never
    // sends its Up. The next touch is a new gesture, not a second finger of a
    // pinch, otherwise every tap after the first would silently do nothing.
    {
        nc::TouchGesture gesture;
        std::vector<nc::TouchEvent> events;
        gesture.down(1, 20, 20, 30000, events);
        events.clear();  // the menu swallowed the rest of finger 1
        gesture.down(2, 100, 100, 31000, events);
        gesture.up(2, 100, 100, 31050, events);
        check(countType(events, nc::TouchEventType::Tap) == 1,
              "a stale finger does not swallow the next tap");
        check(!gesture.active(), "the stale finger is forgotten");
    }

    if (failures == 0) {
        std::printf("all touch tests passed\n");
        return 0;
    }
    std::printf("%d touch test(s) failed\n", failures);
    return 1;
}
