// NightCode - lightweight animation engine (Pure GDI friendly).
//
// Provides:
//   - Easing functions and RGBA color interpolation.
//   - Tween: single-value eased transition driven on demand by a shared 16 ms timer.
//   - SmoothScrollState: short-duration exponential decay for mouse-wheel scrolling.
//   - Win32 popup fade-in / optional vertical slide via WS_EX_LAYERED + DWM.
#pragma once

#include <windows.h>

#include <cstdint>

#include "theme.hpp"

namespace nc {

// USER timers are quantised to the ~15.6 ms system clock tick. Asking
// SetTimer for 16 ms is just over one tick and Windows rounds it up to two
// (31.25 ms -> ~32 fps), which is what made the activity-bar indicator, the
// popup fade and touch inertia visibly drop frames. 15 ms stays on one tick.
inline constexpr int kAnimationFrameMs = 15;

// Global switch (default true; disabled by --no-anim or NIGHTCODE_NO_ANIM=1).
bool animationsEnabled();
void setAnimationsEnabled(bool enabled);

float easeOutCubic(float t);
float easeOutQuad(float t);
Rgba lerpColor(Rgba a, Rgba b, float t);

struct Tween {
    float from = 0.0f;
    float to = 0.0f;
    float value = 0.0f;
    uint64_t startMs = 0;
    int durationMs = 0;
    bool active = false;

    void snap(float v);
    void start(float target, int durationMs, uint64_t nowMs);
    // Advances the tween. Returns true if `value` changed (including the final frame).
    bool step(uint64_t nowMs);
};

struct SmoothScrollState {
    double targetLines = 0.0;
    double currentLines = 0.0;
    uint64_t lastMs = 0;
    bool active = false;

    void reset();
    // `currentLinesAbs` is the fractional scroll position in lines (first
    // visible line + pixel offset / lineHeight), so a wheel event starting on
    // top of a settled fractional position does not jump.
    void addDelta(double deltaLines, double currentLinesAbs, int maxFirstLine,
                  uint64_t nowMs);
    // Advances the scroll state and returns the fractional line delta to apply
    // this frame relative to `currentLinesAbs`. The shell applies the integer
    // part as lines and the fraction as a pixel offset (D2D only).
    double stepFractional(uint64_t nowMs, double currentLinesAbs, int maxFirstLine);
    // Integer-only convenience used when pixel scrolling is unavailable
    // (GDI renderer, --no-anim): rounds the fractional position per frame.
    int step(uint64_t nowMs, int currentFirstLine, int maxFirstLine);
};

// Lightweight layered fade-in (and optional slide upward by slideDyPx) for popups.
// Safe no-op when animationsEnabled() is false (snaps straight to targetAlpha).
void preparePopupFade(HWND hwnd, int startAlpha = 40);
void startPopupFade(HWND hwnd, int durationMs = 110, int slideDyPx = 0, int targetAlpha = 255);
void stopPopupFade(HWND hwnd);

}  // namespace nc
