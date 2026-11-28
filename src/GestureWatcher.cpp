// GestureWatcher - watches the touch device for a drawn letter.
//
// The stock adaptive-ts driver (erofs/vendor/lib/modules/adaptive-ts.ko) owns
// the gesture switch. Every gesture has an id, and the driver recognises a
// gesture only while its switch is on: /proc/gesture_state lists the switch
// of every gesture, and writing "<name><enable>" to /proc/gesture_function
// turns one on or off ("o01" enables the letter 'o', "o02" disables it).
//
// The id of a letter gesture is the ASCII code of the character, so the
// letter 'o' has the id 0x6f.
//
// When the driver recognises a gesture it reports it on the touch device as
// an EV_KEY event with one of the keycodes it uses for gestures, and it
// stores the id of the matched gesture, which /proc/gesture_function returns.
//
// The watcher therefore has two independent ways to recognise the letter:
//
//   * the driver's own report: the gesture keycode followed by the id, and
//   * its own classification of the raw stroke, done by GestureShape, for the
//     case where the driver does not report the letter.
//
// The watcher owns one thread that blocks in epoll_wait() on the touch
// character device. It never polls: the thread sleeps in the kernel until the
// driver delivers an event, so an idle screen costs no CPU.

#include "GestureWatcher.h"

#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <sys/epoll.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <unistd.h>

#include <android/log.h>

#include "debug_log.h"

#include <cstdio>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

#include "GestureShape.h"

namespace oplus_touch {
namespace {

constexpr const char* kTag = "OplusTouchService";

#define LOGI_D(...) \
    do { if (debug_enabled()) __android_log_print(ANDROID_LOG_INFO, kTag, __VA_ARGS__); } while (0)

constexpr const char* kGestureFunction = "/proc/gesture_function";

constexpr size_t kMaxPoints = 256;

// The keycode the driver injects on the touch device when it recognises a
// gesture: KEY_F13 (183). The driver also stores the id of the matched
// gesture, which /proc/gesture_function returns.
constexpr int kGestureKeycode = 183;

// Translates driver gesture byte to Oplus gesture type:
//   'f' / 0xcc -> 1 (Double Tap)
//   'v' / 0x76 -> 2 (V shape)
//   0xaa       -> 4 (Music next)
//   0xbb       -> 5 (Music previous)
//   'o' / 0x6f -> 6 (Circle O)
//   0xab/0xba  -> 7 (Music play/pause)
//   'm' / 0x6d -> 12 (M shape)
//   'w' / 0x77 -> 13 (W shape)
int gestureTypeForId(unsigned char id) {
    switch (id) {
        case 'f':
        case 0xcc:
            return 1;
        case 'v':
            return 2;
        case 0xaa:
            return 4;
        case 0xbb:
            return 5;
        case 'o':
            return 6;
        case 0xab:
        case 0xba:
            return 7;
        case 'm':
            return 12;
        case 'w':
            return 13;
        default:
            return 0;
    }
}

// Reads the id of the gesture the driver matched last.
//
// The driver keeps that id in one byte of its own state and prints it through
// the node as a single character followed by a newline, so the id is simply
// the first byte of the node's content.
bool readLastGestureId(unsigned char* out) {
    const int fd = open(kGestureFunction, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return false;
    const ssize_t count = read(fd, out, 2);
    close(fd);
    return count > 0;
}

}  // namespace

GestureWatcher::~GestureWatcher() {
    stop();
}

bool GestureWatcher::start(const std::string& devicePath, GestureCallback onGesture) {
    if (m_running) return true;

    m_on_gesture = std::move(onGesture);

    m_fd = open(devicePath.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (m_fd < 0) {
        __android_log_print(ANDROID_LOG_ERROR, kTag, "open %s failed: errno %d",
                            devicePath.c_str(), errno);
        return false;
    }

    // The axis ranges give the panel size without depending on sysfs layout.
    struct input_absinfo abs_x = {};
    struct input_absinfo abs_y = {};
    if (ioctl(m_fd, EVIOCGABS(ABS_MT_POSITION_X), &abs_x) == 0 && abs_x.maximum > 0) {
        m_panel_width = static_cast<float>(abs_x.maximum);
    }
    if (ioctl(m_fd, EVIOCGABS(ABS_MT_POSITION_Y), &abs_y) == 0 && abs_y.maximum > 0) {
        m_panel_height = static_cast<float>(abs_y.maximum);
    }

    m_epoll_fd = epoll_create1(EPOLL_CLOEXEC);
    if (m_epoll_fd < 0) {
        __android_log_print(ANDROID_LOG_ERROR, kTag, "epoll_create1 failed: errno %d", errno);
        close(m_fd);
        m_fd = -1;
        return false;
    }

    struct epoll_event event = {};
    event.events = EPOLLIN;
    event.data.fd = m_fd;
    if (epoll_ctl(m_epoll_fd, EPOLL_CTL_ADD, m_fd, &event) != 0) {
        __android_log_print(ANDROID_LOG_ERROR, kTag, "epoll_ctl failed: errno %d", errno);
        close(m_epoll_fd);
        m_epoll_fd = -1;
        close(m_fd);
        m_fd = -1;
        return false;
    }

    m_running = true;
    std::thread(&GestureWatcher::run, this).detach();
    LOGI_D("watching %s (panel %dx%d)",
                        devicePath.c_str(), static_cast<int>(m_panel_width),
                        static_cast<int>(m_panel_height));
    return true;
}

void GestureWatcher::stop() {
    if (!m_running) return;
    m_running = false;
    if (m_fd >= 0) {
        // Shutting the descriptor down makes the blocked epoll_wait() return.
        shutdown(m_fd, SHUT_RDWR);
    }
    if (m_epoll_fd >= 0) {
        close(m_epoll_fd);
        m_epoll_fd = -1;
    }
    if (m_fd >= 0) {
        close(m_fd);
        m_fd = -1;
    }
}

void GestureWatcher::run() {
    struct epoll_event events[4];
    unsigned char buffer[sizeof(struct input_event) * 32];

    while (m_running) {
        const int count = epoll_wait(m_epoll_fd, events, 4, -1);
        if (count < 0) {
            if (errno == EINTR) continue;
            break;
        }
        if (count == 0) continue;

        const ssize_t read_bytes = read(m_fd, buffer, sizeof(buffer));
        if (read_bytes <= 0) {
            if (read_bytes < 0 && (errno == EAGAIN || errno == EINTR)) continue;
            break;
        }
        handleEvent(buffer, static_cast<size_t>(read_bytes));
    }
}

void GestureWatcher::handleEvent(const unsigned char* buffer, size_t length) {
    const size_t event_size = sizeof(struct input_event);
    size_t offset = 0;

    while (offset + event_size <= length) {
        struct input_event event = {};
        memcpy(&event, buffer + offset, event_size);
        offset += event_size;

        switch (event.type) {
            case EV_KEY:
                if (event.code == BTN_TOUCH) {
                    if (event.value == 0) {
                        finishStroke();
                    } else {
                        resetStroke();
                    }
                    break;
                }
                if (event.value != 1) break;
                if (event.code == kGestureKeycode) {
                    onDriverGesture();
                }
                break;

            case EV_ABS:
                switch (event.code) {
                    case ABS_MT_SLOT:
                        m_current_slot = event.value;
                        break;
                    case ABS_MT_TRACKING_ID:
                        if (event.value < 0) {
                            if (m_primary_valid && m_current_slot == m_primary_slot) {
                                finishStroke();
                            }
                        } else if (!m_primary_valid) {
                            m_primary_valid = true;
                            m_primary_slot = m_current_slot;
                            resetStroke();
                        }
                        break;
                    case ABS_MT_POSITION_X:
                        m_x = static_cast<float>(event.value);
                        break;
                    case ABS_MT_POSITION_Y:
                        m_y = static_cast<float>(event.value);
                        break;
                    default:
                        break;
                }
                break;

            case EV_SYN:
                if (event.code == SYN_REPORT && m_stroke_active) {
                    if (m_points.empty() ||
                        m_points.back().x != m_x || m_points.back().y != m_y) {
                        if (m_points.size() >= kMaxPoints) {
                            m_points.erase(m_points.begin());
                        }
                        m_points.push_back(TracePoint{m_x, m_y});
                    }
                }
                break;

            default:
                break;
        }
    }
}

void GestureWatcher::resetStroke() {
    m_stroke_active = true;
    m_points.clear();
}

void GestureWatcher::finishStroke() {
    if (!m_stroke_active) return;
    m_stroke_active = false;
    // The primary contact is gone, so the next touch has to start a new
    // stroke instead of continuing this one.
    m_primary_valid = false;

    const PanelSize panel{m_panel_width, m_panel_height};
    const bool matched = matchesLetterO(m_points.data(), m_points.size(), panel);
    m_points.clear();
    if (matched) {
        LOGI_D("stroke matched the letter O");
        report(6, 'o', "stroke");
    }
}

void GestureWatcher::onDriverGesture() {
    unsigned char buffer[4] = {};
    if (!readLastGestureId(buffer)) return;

    unsigned char id = buffer[0];
    if (id == '\0' || id == '\n' || id == ' ') {
        id = buffer[1];
    }

    const int gestureType = gestureTypeForId(id);
    if (gestureType == 0) {
        __android_log_print(ANDROID_LOG_WARN, kTag,
                            "unrecognized driver gesture id 0x%02x ('%c')", id, id);
        return;
    }

    LOGI_D(
                        "driver reported gesture id 0x%02x ('%c') -> gestureType %d",
                        id, id, gestureType);
    report(gestureType, static_cast<char>(id), "driver");
}

void GestureWatcher::report(int gestureType, char id, const char* origin) {
    if (gestureType <= 0) return;
    LOGI_D("gesture %d ('%c') accepted (%s)",
                        gestureType, id, origin);
    if (m_on_gesture) m_on_gesture(gestureType);
}

}  // namespace oplus_touch
