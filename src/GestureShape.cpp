#include "GestureShape.h"

#include <algorithm>
#include <cmath>

namespace oplus_touch {
namespace {

constexpr std::size_t kMinPoints = 12;

// The stroke has to be a deliberate mark, not a tap.
constexpr float kMinWidthFraction = 0.08f;
constexpr float kMinHeightFraction = 0.08f;
constexpr float kMaxExtentFraction = 0.90f;

// A loop is longer than its own diagonal by a good margin.
constexpr float kMinPathOverDiagonal = 1.8f;

// The end of the stroke has to come back close to the start.
constexpr float kMaxGapOverDiagonal = 0.35f;

// The polygon area has to be a real hole, not a filled blob.
constexpr float kMinAreaFraction = 0.20f;
constexpr float kMaxAreaFraction = 0.95f;

// The stroke has to travel around its centre by most of a full turn.
constexpr double kMinSweepRadians = 5.0;
constexpr double kMinSweepDominance = 0.8;

}  // namespace

bool matchesLetterO(const TracePoint* points, std::size_t count, PanelSize panel) {
    if (points == nullptr || count < kMinPoints) return false;
    if (panel.width <= 0.0f || panel.height <= 0.0f) return false;

    float min_x = points[0].x, max_x = points[0].x;
    float min_y = points[0].y, max_y = points[0].y;
    for (std::size_t i = 1; i < count; ++i) {
        min_x = std::min(min_x, points[i].x);
        max_x = std::max(max_x, points[i].x);
        min_y = std::min(min_y, points[i].y);
        max_y = std::max(max_y, points[i].y);
    }

    const float width = max_x - min_x;
    const float height = max_y - min_y;
    const float diagonal = std::hypot(width, height);
    if (diagonal <= 0.0f) return false;

    if (width < kMinWidthFraction * panel.width) return false;
    if (height < kMinHeightFraction * panel.height) return false;
    if (width > kMaxExtentFraction * panel.width) return false;
    if (height > kMaxExtentFraction * panel.height) return false;

    float path = 0.0f;
    for (std::size_t i = 1; i < count; ++i) {
        path += std::hypot(points[i].x - points[i - 1].x, points[i].y - points[i - 1].y);
    }
    if (path < kMinPathOverDiagonal * diagonal) return false;

    const float gap = std::hypot(points[count - 1].x - points[0].x, points[count - 1].y - points[0].y);
    if (gap > kMaxGapOverDiagonal * diagonal) return false;

    double twice_area = 0.0;
    for (std::size_t i = 0, j = count - 1; i < count; j = i++) {
        twice_area += static_cast<double>(points[j].x) * points[i].y -
                      static_cast<double>(points[i].x) * points[j].y;
    }
    const double area = std::fabs(twice_area) * 0.5;
    const double bounding = static_cast<double>(width) * height;
    if (area < kMinAreaFraction * bounding) return false;
    if (area > kMaxAreaFraction * bounding) return false;

    double centre_x = 0.0, centre_y = 0.0;
    for (std::size_t i = 0; i < count; ++i) {
        centre_x += points[i].x;
        centre_y += points[i].y;
    }
    centre_x /= static_cast<double>(count);
    centre_y /= static_cast<double>(count);

    double sweep = 0.0;
    double travelled = 0.0;
    double previous = std::atan2(points[0].y - centre_y, points[0].x - centre_x);
    for (std::size_t i = 1; i < count; ++i) {
        double angle = std::atan2(points[i].y - centre_y, points[i].x - centre_x);
        double delta = angle - previous;
        while (delta > M_PI) delta -= 2.0 * M_PI;
        while (delta < -M_PI) delta += 2.0 * M_PI;
        sweep += delta;
        travelled += std::fabs(delta);
        previous = angle;
    }
    if (std::fabs(sweep) < kMinSweepRadians) return false;
    if (std::fabs(sweep) < kMinSweepDominance * travelled) return false;

    return true;
}

}  // namespace oplus_touch
