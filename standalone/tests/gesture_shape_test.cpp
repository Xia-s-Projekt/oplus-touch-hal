// Host test for the letter "O" recogniser.
//
// Build:  ./standalone/tests/build_shape_test.sh
// Run:    ./standalone/build/gesture_shape_test

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "GestureShape.h"

using oplus_touch::PanelSize;
using oplus_touch::TracePoint;

namespace {

constexpr PanelSize kPanel{1080.0f, 2400.0f};

int g_failures = 0;

void expect(bool condition, const std::string& what) {
    if (condition) {
        std::printf("  ok   %s\n", what.c_str());
    } else {
        std::printf("  FAIL %s\n", what.c_str());
        ++g_failures;
    }
}

// A circle drawn clockwise, starting at the right hand side.
std::vector<TracePoint> circle(float centre_x, float centre_y, float radius, int steps) {
    std::vector<TracePoint> points;
    points.reserve(static_cast<std::size_t>(steps));
    for (int i = 0; i <= steps; ++i) {
        const double angle = 2.0 * M_PI * i / steps;
        points.push_back(TracePoint{
            centre_x + radius * static_cast<float>(std::cos(angle)),
            centre_y + radius * static_cast<float>(std::sin(angle))});
    }
    return points;
}

bool matches(const std::vector<TracePoint>& points) {
    return oplus_touch::matchesLetterO(points.data(), points.size(), kPanel);
}

}  // namespace

int main() {
    std::printf("gesture shape test\n");

    expect(matches(circle(540.0f, 1200.0f, 300.0f, 64)), "a circle is an O");
    expect(matches(circle(540.0f, 1200.0f, 200.0f, 64)), "a smaller circle is an O");
    expect(matches(circle(540.0f, 1200.0f, 420.0f, 96)), "a larger circle is an O");

    // The same circle drawn counter clockwise has to be accepted too.
    {
        std::vector<TracePoint> points;
        for (int i = 0; i <= 64; ++i) {
            const double angle = -2.0 * M_PI * i / 64;
            points.push_back(TracePoint{
                540.0f + 300.0f * static_cast<float>(std::cos(angle)),
                1200.0f + 300.0f * static_cast<float>(std::sin(angle))});
        }
        expect(matches(points), "a counter clockwise circle is an O");
    }

    // An ellipse, which is still a closed loop.
    {
        std::vector<TracePoint> points;
        for (int i = 0; i <= 64; ++i) {
            const double angle = 2.0 * M_PI * i / 64;
            points.push_back(TracePoint{
                540.0f + 220.0f * static_cast<float>(std::cos(angle)),
                1200.0f + 380.0f * static_cast<float>(std::sin(angle))});
        }
        expect(matches(points), "an ellipse is an O");
    }

    // A straight line.
    {
        std::vector<TracePoint> points;
        for (int i = 0; i <= 40; ++i) {
            points.push_back(TracePoint{200.0f + 700.0f * i / 40.0f, 1200.0f});
        }
        expect(!matches(points), "a straight line is not an O");
    }

    // A V, which is two straight strokes.
    {
        std::vector<TracePoint> points;
        for (int i = 0; i <= 20; ++i) {
            points.push_back(TracePoint{300.0f + 240.0f * i / 20.0f, 900.0f + 600.0f * i / 20.0f});
        }
        for (int i = 1; i <= 20; ++i) {
            points.push_back(TracePoint{540.0f + 240.0f * i / 20.0f, 1500.0f - 600.0f * i / 20.0f});
        }
        expect(!matches(points), "a V is not an O");
    }

    // An open C, which does not close.
    {
        std::vector<TracePoint> points;
        for (int i = 0; i <= 64; ++i) {
            const double angle = M_PI * 0.25 + M_PI * 1.5 * i / 64;
            points.push_back(TracePoint{
                540.0f + 300.0f * static_cast<float>(std::cos(angle)),
                1200.0f + 300.0f * static_cast<float>(std::sin(angle))});
        }
        expect(!matches(points), "an open C is not an O");
    }

    // A tap.
    {
        std::vector<TracePoint> points(20, TracePoint{540.0f, 1200.0f});
        expect(!matches(points), "a tap is not an O");
    }

    // A small scribble, far too small to be a deliberate mark.
    {
        std::vector<TracePoint> points = circle(540.0f, 1200.0f, 25.0f, 32);
        expect(!matches(points), "a small circle is not an O");
    }

    // A very large circle that covers nearly the whole panel.
    {
        std::vector<TracePoint> points = circle(540.0f, 1200.0f, 1000.0f, 96);
        expect(!matches(points), "a circle that fills the panel is not an O");
    }

    // Too few points to judge.
    expect(!oplus_touch::matchesLetterO(nullptr, 0, kPanel), "no points is not an O");
    {
        const TracePoint single{540.0f, 1200.0f};
        expect(!oplus_touch::matchesLetterO(&single, 1, kPanel), "one point is not an O");
    }

    // A panel size that was never read makes the size gates meaningless.
    {
        std::vector<TracePoint> points = circle(540.0f, 1200.0f, 300.0f, 64);
        expect(!oplus_touch::matchesLetterO(points.data(), points.size(), PanelSize{0.0f, 0.0f}),
               "an unknown panel size rejects everything");
    }

    std::printf("%s (%d failure(s))\n", g_failures == 0 ? "PASS" : "FAIL", g_failures);
    return g_failures == 0 ? 0 : 1;
}
