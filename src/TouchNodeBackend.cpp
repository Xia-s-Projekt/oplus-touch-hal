#include "TouchNodeBackend.h"

#include <android/log.h>

#include "debug_log.h"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>

namespace oplus_touch {
namespace {

constexpr const char* kTag = "OplusTouchService";

#define LOGI_D(...) \
    do { if (debug_enabled()) __android_log_print(ANDROID_LOG_INFO, kTag, __VA_ARGS__); } while (0)

bool fileExists(const char* path) {
    return access(path, F_OK) == 0;
}

bool dirExists(const char* path) {
    struct stat st {};
    return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

const char* touchpanelNodeName(int32_t nodeFlag) {
    switch (nodeFlag) {
        case 1:    // DOUBLE_TAP_ENABLE_NODE
            return "double_tap_enable";
        case 2:    // COORDINATE_NODE
            return "coordinate";
        case 21:   // DOUBLE_TAP_INDEP_NODE - the sysfs kernel exposes the
                   // double-tap config on the same node as node 1.
            return "double_tap_enable";
        case 0x27: // gesture-support gate
            return "gesture_support";
        default:
            return nullptr;
    }
}

}  // namespace

bool TouchNodeBackend::hbpPresent() {
    return fileExists(kHbpCore) || fileExists(kHbp0) || fileExists(kHbp1);
}

bool TouchNodeBackend::touchpanelPresent() {
    return dirExists(kTouchpanelDir);
}

bool TouchNodeBackend::gesturePresent() {
    return fileExists(kGestureFunction) || fileExists(kGestureState);
}

bool TouchNodeBackend::touchpanelNodePath(int32_t nodeFlag, std::string* path) {
    if (path == nullptr || !touchpanelPresent()) return false;
    const char* name = touchpanelNodeName(nodeFlag);
    if (name == nullptr) return false;
    std::string candidate = std::string(kTouchpanelDir) + "/" + name;
    if (!fileExists(candidate.c_str())) return false;
    *path = candidate;
    return true;
}

bool TouchNodeBackend::readTouchpanelNode(int32_t nodeFlag, std::string* out) {
    std::string path;
    if (out == nullptr || !touchpanelNodePath(nodeFlag, &path)) return false;

    const int fd = open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) return false;
    char buf[256] = {};
    const ssize_t n = read(fd, buf, sizeof(buf) - 1);
    close(fd);
    if (n <= 0) return false;

    std::string value(buf, static_cast<size_t>(n));
    while (!value.empty() && (value.back() == '\n' || value.back() == '\r')) value.pop_back();
    *out = value;
    LOGI_D("read %s -> '%s'", path.c_str(), value.c_str());
    return true;
}

int32_t TouchNodeBackend::writeTouchpanelNode(int32_t nodeFlag, const std::string& info) {
    std::string path;
    if (!touchpanelNodePath(nodeFlag, &path)) return -1;

    const int fd = open(path.c_str(), O_WRONLY | O_CLOEXEC);
    if (fd < 0) {
        __android_log_print(ANDROID_LOG_ERROR, kTag, "open %s failed: errno %d",
                            path.c_str(), errno);
        return -1;
    }
    const ssize_t n = write(fd, info.data(), info.size());
    close(fd);
    if (n != static_cast<ssize_t>(info.size())) return -1;
    LOGI_D("write %s <- '%s'", path.c_str(), info.c_str());
    return 0;
}

Backend TouchNodeBackend::preferredBackend(int32_t nodeFlag) {
    std::string path;
    if (touchpanelNodePath(nodeFlag, &path)) return Backend::Touchpanel;
    if (hbpPresent()) return Backend::Hbp;
    return Backend::Gesture;
}

const char* TouchNodeBackend::backendName(Backend backend) {
    switch (backend) {
        case Backend::Touchpanel: return "touchpanel";
        case Backend::Hbp: return "hbp";
        case Backend::Gesture: return "gesture";
    }
    return "unknown";
}

}  // namespace oplus_touch
