// GestureShape - recognises the letter "O" drawn with one finger.
//
// The recognition is deliberately kept free of Android dependencies so it can
// be exercised on the host by standalone/tests/gesture_shape_test.cpp.
//
// The shape test is a geometric one, not a template match: an "O" is a closed
// loop that wraps around its own centre. Every other stroke the touch panel
// can produce is rejected by at least one of the gates below.

#ifndef OPLUS_TOUCH_GESTURE_SHAPE_H
#define OPLUS_TOUCH_GESTURE_SHAPE_H

#include <cstddef>

namespace oplus_touch {

struct TracePoint {
    float x = 0.0f;
    float y = 0.0f;
};

struct PanelSize {
    float width = 0.0f;
    float height = 0.0f;
};

// True when the stroke is a closed, roughly circular loop.
bool matchesLetterO(const TracePoint* points, std::size_t count, PanelSize panel);

}  // namespace oplus_touch

#endif  // OPLUS_TOUCH_GESTURE_SHAPE_H
