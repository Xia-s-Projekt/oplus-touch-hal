// OplusTouchService - Transsion touch-driver backend for the Oplus touch-node HAL.
//
// Interface: vendor.oplus.hardware.touch.IOplusTouch/default (version 2,
// hash ef41c5fab372bb5ad6a417f606845c87cf0e9b17). The contract was taken from
// the framework client stub, which is generated from the original .aidl.
//
// The stock OPlus implementation drives kernel nodes under /proc/touchpanel/*.
// On targets without that interface, the Transsion touch module (adaptive-ts.ko)
// owns /proc/gesture_function (command node) and /proc/gesture_state (state),
// so node operations are translated into gesture commands.
//
// Measured command format: three characters, "<gesture>1" enables and
// "<gesture>2" disables. Confirmed on device: cc1 -> "cc : 1", cc2 -> "cc : 0",
// fp1 -> "fp : 1", fp2 -> "fp : 0".
//
// The framework side (SystemUI OplusBlackScreenGestureControllExImpl) keeps the
// double-tap gesture in node 21 (DOUBLE_TAP_INDEP_NODE) as a config value whose
// bit 16 (0x10000) is the double-tap enable bit; it reads the node back and
// compares the raw text with the decimal form of its hex-parsed value, so the
// node content is stored and returned verbatim.

#include <android/binder_ibinder.h>
#include <android/binder_interface_utils.h>
#include <android/binder_manager.h>
#include <android/binder_process.h>
#include <android/log.h>

#include "debug_log.h"

#include <aidl/vendor/oplus/hardware/touch/BnOplusTouch.h>
#include <aidl/vendor/oplus/hardware/touch/IOplusTouchEventCallback.h>
#include <aidl/vendor/oplus/hardware/touch/OplusTouchInfo.h>

#include <fcntl.h>
#include <unistd.h>

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "CameraLauncher.h"
#include "GestureWatcher.h"
#include "TouchNodeBackend.h"

using ::aidl::vendor::oplus::hardware::touch::IOplusTouchEventCallback;
using ::aidl::vendor::oplus::hardware::touch::OplusTouchInfo;

namespace {

constexpr const char* kTag = "OplusTouchService";

#define LOGI_D(...) \
    do { if (oplus_touch::debug_enabled()) __android_log_print(ANDROID_LOG_INFO, kTag, __VA_ARGS__); } while (0)

constexpr const char* kGestureFunction = "/proc/gesture_function";
constexpr const char* kGestureState = "/proc/gesture_state";

// The touch device the driver reports its gestures on.
constexpr const char* kTouchDevice = "/dev/input/event4";

// Node flags, com.oplus.touchnode.OplusTouchNodeManager.
constexpr int32_t kNodeDoubleTapEnable = 1;   // DOUBLE_TAP_ENABLE_NODE
constexpr int32_t kNodeCoordinate = 2;        // COORDINATE_NODE
constexpr int32_t kNodeDoubleTapIndep = 21;   // DOUBLE_TAP_INDEP_NODE
// 0x27: the framework asks isTouchNodeSupport(displayId, 0x27) to decide
// whether the black-screen gesture may run on a display at all, so this flag
// has to answer 1 for the feature to be reachable.
constexpr int32_t kNodeGestureSupport = 0x27;

// Bit 16 of the node-21 gesture config is the double-tap enable bit.
constexpr int32_t kGestureBitDoubleTap = 0x10000;

// OplusTouchStatus.
constexpr int32_t kStatusOk = 0;

// A negative result is what the framework treats as a failure
// (ColorTouchNodeManagerService: "if-gez v1" -> success).
constexpr int32_t kResultFailed = -1;

bool writeGestureCommand(const char* cmd) {
    const int fd = open(kGestureFunction, O_WRONLY | O_CLOEXEC);
    if (fd < 0) {
        __android_log_print(ANDROID_LOG_ERROR, kTag, "open %s failed: errno %d", kGestureFunction, errno);
        return false;
    }
    const ssize_t n = write(fd, cmd, strlen(cmd));
    close(fd);
    if (n != static_cast<ssize_t>(strlen(cmd))) {
        __android_log_print(ANDROID_LOG_ERROR, kTag, "write %s '%s' failed: %zd", kGestureFunction, cmd, n);
        return false;
    }
    LOGI_D("gesture command '%s'", cmd);
    return true;
}

// Reads one "<name> : <value>" line out of /proc/gesture_state. -1 when absent.
int readGestureFlag(const char* key) {
    FILE* f = fopen(kGestureState, "re");
    if (f == nullptr) return -1;
    char line[128];
    int value = -1;
    while (fgets(line, sizeof(line), f) != nullptr) {
        char* colon = strchr(line, ':');
        if (colon == nullptr) continue;
        *colon = '\0';
        size_t len = strlen(line);
        while (len > 0 && (line[len - 1] == ' ' || line[len - 1] == '\t')) line[--len] = '\0';
        int v = -1;
        if (sscanf(colon + 1, " %d", &v) == 1 && strcmp(line, key) == 0) {
            value = v;
            break;
        }
    }
    fclose(f);
    return value;
}

// Reads the last matched Transsion gesture byte from /proc/gesture_function
// and translates it to the Oplus gesture type expected on node 2.
int readDriverGestureType(unsigned char* outRaw) {
    unsigned char buf[4] = {};
    const int fd = open(kGestureFunction, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return 0;
    const ssize_t n = read(fd, buf, 2);
    close(fd);
    if (n <= 0) return 0;

    unsigned char id = buf[0];
    if ((id == '\0' || id == '\n' || id == ' ') && n > 1) {
        id = buf[1];
    }
    if (outRaw != nullptr) *outRaw = id;

    switch (id) {
        case 'f':
        case 0xcc:
            return 1;   // Double tap
        case 'v':
            return 2;   // V shape
        case 0xaa:
            return 4;   // Music next
        case 0xbb:
            return 5;   // Music previous
        case 'o':
            return 6;   // Circle O
        case 0xab:
        case 0xba:
            return 7;   // Music play/pause
        case 'm':
            return 12;  // M shape
        case 'w':
            return 13;  // W shape
        default:
            return 0;
    }
}

void acquireTimedWakeLock() {
    const int fd = open("/sys/power/wake_lock", O_WRONLY | O_CLOEXEC);
    if (fd < 0) return;
    static constexpr char kLockName[] = "OplusTouchGesture 1500000000\n";
    write(fd, kLockName, sizeof(kLockName) - 1);
    close(fd);
}

bool isSupportedNode(int32_t nodeFlag) {
    return nodeFlag == kNodeDoubleTapEnable || nodeFlag == kNodeCoordinate ||
           nodeFlag == kNodeDoubleTapIndep || nodeFlag == kNodeGestureSupport;
}

}  // namespace

class OplusTouchService : public ::aidl::vendor::oplus::hardware::touch::BnOplusTouch {
public:
    OplusTouchService() : mLastGestureType(0), mCurrentNode21Mask(0) {}

    void setCurrentGesture(int gestureType) {
        mLastGestureType.store(gestureType);
    }

    ::ndk::ScopedAStatus initialize(int32_t* _aidl_return) override {
        *_aidl_return = kStatusOk;
        // Diagnostic only: presence probing is never a startup gate.
        LOGI_D(
                            "hbp=%d touchpanel=%d gesture=%d",
                            oplus_touch::TouchNodeBackend::hbpPresent(),
                            oplus_touch::TouchNodeBackend::touchpanelPresent(),
                            oplus_touch::TouchNodeBackend::gesturePresent());
        return ::ndk::ScopedAStatus::ok();
    }

    ::ndk::ScopedAStatus isTouchNodeSupport(int32_t in_deviceId, int32_t in_nodeFlag,
                                           int32_t* _aidl_return) override {
        (void)in_deviceId;
        std::string touchpanelPath;
        const bool supported =
                isSupportedNode(in_nodeFlag) ||
                oplus_touch::TouchNodeBackend::touchpanelNodePath(in_nodeFlag, &touchpanelPath);
        *_aidl_return = supported ? 1 : 0;
        return ::ndk::ScopedAStatus::ok();
    }

    ::ndk::ScopedAStatus touchReadNodeFile(int32_t in_deviceId, int32_t in_nodeFlag,
                                           std::string* _aidl_return) override {
        (void)in_deviceId;

        // Tier 1/2: OS16 sysfs nodes (used whenever /proc/touchpanel is present,
        // including on an HBP boot). Probe on every call; no cached gate.
        std::string touchpanelValue;
        if (oplus_touch::TouchNodeBackend::readTouchpanelNode(in_nodeFlag, &touchpanelValue)) {
            *_aidl_return = touchpanelValue;
            return ::ndk::ScopedAStatus::ok();
        }
        if (oplus_touch::TouchNodeBackend::hbpPresent()) {
            LOGI_D(
                                "HBP nodes present but node %d has no sysfs file; "
                                "HBP transport is owned by touchDaemon, falling back",
                                in_nodeFlag);
        }

        // Tier 3: Transsion gesture nodes (the only live backend on X6739).
        if (in_nodeFlag == kNodeDoubleTapEnable) {
            const int cc = readGestureFlag("cc");
            *_aidl_return = (cc == 1) ? "1" : "0";
            return ::ndk::ScopedAStatus::ok();
        }
        if (in_nodeFlag == kNodeCoordinate) {
            unsigned char rawId = 0;
            int gestureType = readDriverGestureType(&rawId);
            if (gestureType > 0) {
                mLastGestureType.store(gestureType);
            } else {
                gestureType = mLastGestureType.load();
                if (gestureType <= 0) {
                    gestureType = 1;
                }
            }
            char buf[128];
            snprintf(buf, sizeof(buf), "%d,540:1000,560:1050,580:1100,600:1150,620:1200,640:1250,1",
                     gestureType);
            *_aidl_return = buf;
            LOGI_D(
                                "node 2 coordinate read: raw=0x%02x -> '%s'", rawId, buf);
            return ::ndk::ScopedAStatus::ok();
        }
        if (in_nodeFlag == kNodeDoubleTapIndep) {
            const int cc = readGestureFlag("cc");
            if (mCurrentNode21Mask != 0) {
                char buf[32];
                snprintf(buf, sizeof(buf), "%lx", mCurrentNode21Mask);
                *_aidl_return = buf;
            } else {
                *_aidl_return = (cc == 1) ? "10000" : "0";
            }
            return ::ndk::ScopedAStatus::ok();
        }
        if (in_nodeFlag == kNodeGestureSupport) {
            *_aidl_return = "1";
            return ::ndk::ScopedAStatus::ok();
        }
        *_aidl_return = std::string();
        return ::ndk::ScopedAStatus::ok();
    }

    ::ndk::ScopedAStatus touchWriteNodeFile(int32_t in_deviceId, int32_t in_nodeFlag,
                                            const std::string& in_info,
                                            int32_t* _aidl_return) override {
        (void)in_deviceId;
        // Tier 1/2: OS16 sysfs first, Tier 3: gesture nodes on failure.
        const int32_t touchpanelRc =
                oplus_touch::TouchNodeBackend::writeTouchpanelNode(in_nodeFlag, in_info);
        *_aidl_return = (touchpanelRc == kStatusOk) ? touchpanelRc
                                                    : applyNode(in_nodeFlag, in_info);
        return ::ndk::ScopedAStatus::ok();
    }

    ::ndk::ScopedAStatus touchWriteBtInfo(int32_t in_deviceId, int32_t in_nodeFlag,
                                          const std::string& in_info,
                                          int32_t* _aidl_return) override {
        (void)in_deviceId;
        // No dedicated BT-info node exists in either backend; route the write
        // through the same presence-probed chain as a normal node write.
        const int32_t touchpanelRc =
                oplus_touch::TouchNodeBackend::writeTouchpanelNode(in_nodeFlag, in_info);
        *_aidl_return = (touchpanelRc == kStatusOk) ? touchpanelRc
                                                    : applyNode(in_nodeFlag, in_info);
        return ::ndk::ScopedAStatus::ok();
    }

    ::ndk::ScopedAStatus touchWriteNodeFileOneWay(int32_t in_deviceId, int32_t in_nodeFlag,
                                                   const std::string& in_info) override {
        int32_t rc = 0;
        touchWriteNodeFile(in_deviceId, in_nodeFlag, in_info, &rc);
        return ::ndk::ScopedAStatus::ok();
    }

    ::ndk::ScopedAStatus touchNotifyClient(int32_t in_clientFlag, const OplusTouchInfo& in_info,
                                           int32_t* _aidl_return) override {
        // Route the notification through the same presence-probed chain and
        // fan it out to every registered callback.
        int32_t rc = kStatusOk;
        if (!in_info.info.empty()) {
            const int32_t touchpanelRc =
                    oplus_touch::TouchNodeBackend::writeTouchpanelNode(in_info.nodeFlag,
                                                                       in_info.info);
            rc = (touchpanelRc == kStatusOk) ? touchpanelRc
                                             : applyNode(in_info.nodeFlag, in_info.info);
        }
        dispatchCallback(in_clientFlag, in_info);
        *_aidl_return = rc;
        return ::ndk::ScopedAStatus::ok();
    }

    ::ndk::ScopedAStatus registerEventCallback(
            const std::shared_ptr<IOplusTouchEventCallback>& in_callback,
            int32_t* _aidl_return) override {
        if (in_callback == nullptr) {
            *_aidl_return = kResultFailed;
            return ::ndk::ScopedAStatus::ok();
        }
        {
            const std::lock_guard<std::mutex> lock(mCallbacksMutex);
            for (const auto& cb : mCallbacks) {
                if (cb == in_callback) {
                    *_aidl_return = kStatusOk;
                    return ::ndk::ScopedAStatus::ok();
                }
            }
            mCallbacks.push_back(in_callback);
        }
        // The backend is probed at registration time for diagnostics; storage
        // itself does not depend on which backend is live.
        (void)oplus_touch::TouchNodeBackend::preferredBackend(kNodeDoubleTapEnable);
        *_aidl_return = kStatusOk;
        return ::ndk::ScopedAStatus::ok();
    }

    ::ndk::ScopedAStatus unregisterEventCallback(
            const std::shared_ptr<IOplusTouchEventCallback>& in_callback,
            int32_t* _aidl_return) override {
        {
            const std::lock_guard<std::mutex> lock(mCallbacksMutex);
            for (auto it = mCallbacks.begin(); it != mCallbacks.end(); ++it) {
                if (*it == in_callback) {
                    mCallbacks.erase(it);
                    break;
                }
            }
        }
        (void)oplus_touch::TouchNodeBackend::preferredBackend(kNodeDoubleTapEnable);
        *_aidl_return = kStatusOk;
        return ::ndk::ScopedAStatus::ok();
    }

    void dispatchCallback(int32_t clientFlag, const OplusTouchInfo& info) {
        std::vector<std::shared_ptr<IOplusTouchEventCallback>> snapshot;
        {
            const std::lock_guard<std::mutex> lock(mCallbacksMutex);
            snapshot = mCallbacks;
        }
        for (const auto& cb : snapshot) {
            cb->touchSendCommand(clientFlag, info);
        }
    }

    void notifyGesture(int gestureType) {
        OplusTouchInfo info;
        info.time = 0;
        info.deviceId = 0;
        info.nodeFlag = kNodeCoordinate;
        info.data = gestureType;
        info.info = std::to_string(gestureType);
        dispatchCallback(gestureType, info);
    }

private:
    int32_t applyNode(int32_t nodeFlag, const std::string& info) {
        if (nodeFlag == kNodeCoordinate) {
            const int g = atoi(info.c_str());
            if (g > 0) {
                mLastGestureType.store(g);
                LOGI_D("setCurrentGesture via node 2: %d", g);
                return kStatusOk;
            }
        }
        if (nodeFlag == kNodeDoubleTapEnable) {
            const bool enable = (info == "1");
            return writeGestureCommand(enable ? "cc1" : "cc2") ? kStatusOk : kResultFailed;
        }
        if (nodeFlag == kNodeDoubleTapIndep) {
            unsigned long mask = 0;
            char* end = nullptr;
            mask = strtoul(info.c_str(), &end, 0);
            if (end == info.c_str() || end == nullptr) {
                mask = strtoul(info.c_str(), nullptr, 16);
            }
            mCurrentNode21Mask = mask;
            LOGI_D(
                                "node 21 config '%s' parsed as mask 0x%lx (%lu)",
                                info.c_str(), mask, mask);

            const bool enableCc = ((mask & (1 << 1)) != 0) || ((mask & kGestureBitDoubleTap) != 0);
            writeGestureCommand(enableCc ? "cc1" : "cc2");

            // SystemUI only sends double-tap bits; do not disarm letters on partial masks.
            const bool hasLetterBits = (mask & ~((1 << 1) | kGestureBitDoubleTap)) != 0;
            if (hasLetterBits) {
                const bool enableO = (mask & (1 << 6)) != 0;
                const bool enableV = (mask & (1 << 2)) != 0;
                const bool enableM = (mask & (1 << 12)) != 0;
                const bool enableW = (mask & (1 << 13)) != 0;
                const bool enableMusic = (mask & ((1 << 4) | (1 << 5) | (1 << 7))) != 0;

                writeGestureCommand(enableO ? "o01" : "o02");
                writeGestureCommand(enableV ? "v01" : "v02");
                writeGestureCommand(enableM ? "m01" : "m02");
                writeGestureCommand(enableW ? "w01" : "w02");

                writeGestureCommand(enableMusic ? "aa1" : "aa2");
                writeGestureCommand(enableMusic ? "bb1" : "bb2");
                writeGestureCommand(enableMusic ? "ab1" : "ab2");
                writeGestureCommand(enableMusic ? "ba1" : "ba2");

                const bool anyLetter = enableO || enableV || enableM || enableW;
                writeGestureCommand(anyLetter ? "al1" : "al2");
            }

            return kStatusOk;
        }

        LOGI_D("node %d is not available on this kernel",
                            nodeFlag);
        return kStatusOk;
    }

    std::atomic<int> mLastGestureType;
    unsigned long mCurrentNode21Mask;
    std::mutex mCallbacksMutex;
    std::vector<std::shared_ptr<IOplusTouchEventCallback>> mCallbacks;
};

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;

    ABinderProcess_setThreadPoolMaxThreadCount(4);

    std::shared_ptr<OplusTouchService> service = ndk::SharedRefBase::make<OplusTouchService>();

    const std::string instance =
            std::string(::aidl::vendor::oplus::hardware::touch::IOplusTouch::descriptor) + "/default";
    const binder_status_t status = AServiceManager_addService(service->asBinder().get(),
                                                              instance.c_str());
    if (status != STATUS_OK) {
        __android_log_print(ANDROID_LOG_FATAL, kTag, "Check failed: status == STATUS_OK (instance %s)",
                            instance.c_str());
        return 1;
    }

    LOGI_D("service %s registered successfully", instance.c_str());

    // Arm gesture driver categories on startup.
    writeGestureCommand("al1");
    writeGestureCommand("o01");
    writeGestureCommand("v01");
    writeGestureCommand("m01");
    writeGestureCommand("w01");
    writeGestureCommand("aa1");
    writeGestureCommand("bb1");
    writeGestureCommand("ab1");
    writeGestureCommand("ba1");
    writeGestureCommand("cc1");

    oplus_touch::GestureWatcher watcher;
    watcher.start(kTouchDevice, [service](int gestureType) {
        // Keep AP awake out of s2idle long enough for InputReader/OplusGestureUI
        // to process KEYCODE_F4 without waking the display for music gestures.
        acquireTimedWakeLock();
        service->setCurrentGesture(gestureType);
        service->notifyGesture(gestureType);

        if (gestureType == 1) {
            LOGI_D("DT2W gesture detected, waking display");
            if (!oplus_touch::emitPowerWakeup()) {
                __android_log_print(ANDROID_LOG_WARN, kTag,
                                    "power wakeup failed, falling back to keyevent 224");
                oplus_touch::emitGestureKey(224);
            }
        } else {
            LOGI_D(
                                "gesture %d detected, letting KEYCODE_F4 dispatch", gestureType);
        }
    });

    ABinderProcess_joinThreadPool();
    return 0;
}
