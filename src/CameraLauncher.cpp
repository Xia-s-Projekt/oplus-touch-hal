#include "CameraLauncher.h"

#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>

#include <android/log.h>

#include "debug_log.h"

#include <cerrno>
#include <cstdio>
#include <cstring>

namespace oplus_touch {
namespace {

constexpr const char* kTag = "OplusTouchService";

#define LOGI_D(...) \
    do { if (debug_enabled()) __android_log_print(ANDROID_LOG_INFO, kTag, __VA_ARGS__); } while (0)

constexpr const char* kCmd = "/system/bin/cmd";
constexpr const char* kDpms = "/sys/class/drm/card0-DSI-1/dpms";

// Runs the platform's cmd binary with the given arguments and waits for it.
// The binary is a native executable, so no shell is involved.
int runCmd(const char* const* argv) {
    const pid_t pid = fork();
    if (pid < 0) {
        __android_log_print(ANDROID_LOG_ERROR, kTag, "fork failed: errno %d", errno);
        return -1;
    }
    if (pid == 0) {
        // Keep the child's output out of the HAL's log stream.
        const int null_fd = open("/dev/null", O_WRONLY | O_CLOEXEC);
        if (null_fd >= 0) {
            dup2(null_fd, STDOUT_FILENO);
            dup2(null_fd, STDERR_FILENO);
            close(null_fd);
        }
        execv(kCmd, const_cast<char* const*>(argv));
        _exit(127);
    }

    int status = 0;
    while (waitpid(pid, &status, 0) < 0) {
        if (errno != EINTR) return -1;
    }
    if (!WIFEXITED(status)) return -1;
    return WEXITSTATUS(status);
}

}  // namespace

bool isScreenOff() {
    const int fd = open(kDpms, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return false;

    char value[16] = {};
    const ssize_t count = read(fd, value, sizeof(value) - 1);
    close(fd);
    if (count <= 0) return false;

    value[count] = '\0';
    // The connector reports "Off" while the panel is not lit.
    return strncmp(value, "Off", 3) == 0;
}

bool emitGestureKey(int keyCode) {
    char codeBuf[16];
    snprintf(codeBuf, sizeof(codeBuf), "%d", keyCode);
    const char* argv[] = {kCmd, "input", "keyevent", codeBuf, nullptr};
    const int status = runCmd(argv);
    LOGI_D("emitGestureKey %d status %d", keyCode, status);
    return status == 0;
}

bool emitPowerWakeup() {
    const char* argv[] = {kCmd, "power", "wakeup", nullptr};
    const int status = runCmd(argv);
    LOGI_D("power wakeup status %d", status);
    return status == 0;
}

bool launchCamera() {
    // The gesture arrives while the panel is dark, so the display has to be
    // woken before the activity can be shown.
    const char* wake[] = {kCmd, "input", "keyevent", "224", nullptr};
    const int wake_status = runCmd(wake);
    LOGI_D("wakeup keyevent status %d", wake_status);

    // The keyevent is delivered asynchronously, so give the display a moment
    // to come up before the activity is asked to show itself.
    usleep(300000);

    const char* start[] = {kCmd, "activity", "start-activity", "--user", "0",
                           "-a", "android.media.action.IMAGE_CAPTURE", nullptr};
    const int start_status = runCmd(start);
    LOGI_D("camera start status %d", start_status);
    return start_status == 0;
}

}  // namespace oplus_touch
