// GestureWatcher - watches the touch device for a drawn letter.
//
// The stock adaptive-ts driver recognises a gesture itself and reports it in
// two places:
//
//   * it injects an EV_KEY/KEY_F13 (183) event on the touch device, and
//   * it stores the matched gesture id in its own state, which
//     /proc/gesture_function returns as raw bytes.
//
// The gesture id of a letter is the ASCII code of that letter ('o' is 0x6f),
// so the id byte identifies the drawn character.
//
// The watcher owns one thread that blocks in epoll_wait() on the touch
// character device. It never polls: the thread sleeps in the kernel until the
// driver delivers an event, so an idle screen costs no CPU.
//
// A second, independent path is implemented as well: the raw stroke is
// reconstructed from the multitouch coordinates and classified by
// GestureShape. It only runs when the panel is dark, so it can never hijack
// ordinary input while the screen is on.

#ifndef OPLUS_TOUCH_GESTURE_WATCHER_H
#define OPLUS_TOUCH_GESTURE_WATCHER_H

#include <functional>
#include <string>
#include <vector>

#include "GestureShape.h"

namespace oplus_touch {

using GestureCallback = std::function<void(int)>;

class GestureWatcher {
public:
    GestureWatcher() = default;
    ~GestureWatcher();

    GestureWatcher(const GestureWatcher&) = delete;
    GestureWatcher& operator=(const GestureWatcher&) = delete;

    // Opens the device and starts the watcher thread. Returns false when the
    // device cannot be opened.
    bool start(const std::string& devicePath, GestureCallback onGesture);

    void stop();

private:
    void run();
    void handleEvent(const unsigned char* buffer, std::size_t length);
    void resetStroke();
    void finishStroke();
    void onDriverGesture();
    void report(int gestureType, char id, const char* origin);

    int m_fd = -1;
    int m_epoll_fd = -1;
    bool m_running = false;

    // Stroke reconstruction for the coordinate path.
    bool m_stroke_active = false;
    bool m_primary_valid = false;
    int m_primary_slot = -1;
    int m_current_slot = 0;
    float m_x = 0.0f;
    float m_y = 0.0f;
    float m_panel_width = 0.0f;
    float m_panel_height = 0.0f;
    std::vector<TracePoint> m_points;

    GestureCallback m_on_gesture;
};

}  // namespace oplus_touch

#endif  // OPLUS_TOUCH_GESTURE_WATCHER_H
