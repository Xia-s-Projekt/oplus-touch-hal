// TouchNodeBackend - runtime presence-probed node backends for the Oplus touch HAL.
//
// OS16 (hbp5) ships /dev/hbp_core|hbp0|hbp1 plus /proc/touchpanel/* sysfs
// nodes. X6739 (MTK) carries neither; its touch gesture state lives in
// /proc/gesture_function and /proc/gesture_state. This module exposes only
// presence probes and the sysfs node I/O used by the AIDL methods. HBP character
// devices are *probed*, never opened: the HBP wire protocol belongs to the
// donor's touchDaemon and is not available on this target.
//
// Every probe happens at call time. Nothing here is cached as a startup gate,
// so a backend that appears after boot is picked up on the next AIDL call.

#pragma once

#include <cstdint>
#include <string>

namespace oplus_touch {

enum class Backend {
    Gesture,      // /proc/gesture_function + /proc/gesture_state (live on X6739)
    Touchpanel,   // /proc/touchpanel/<node> (OS16 sysfs fallback)
    Hbp,          // /dev/hbp_core|hbp0|hbp1 present; transport owned by touchDaemon
};

class TouchNodeBackend {
public:
    static constexpr const char* kHbpCore = "/dev/hbp_core";
    static constexpr const char* kHbp0 = "/dev/hbp0";
    static constexpr const char* kHbp1 = "/dev/hbp1";
    static constexpr const char* kTouchpanelDir = "/proc/touchpanel";
    static constexpr const char* kGestureFunction = "/proc/gesture_function";
    static constexpr const char* kGestureState = "/proc/gesture_state";

    // Call-time presence probes (no caching, no startup gate).
    static bool hbpPresent();
    static bool touchpanelPresent();
    static bool gesturePresent();

    // Maps an AIDL nodeFlag to the OS16 sysfs file. Returns false when the
    // file is not present on this boot.
    static bool touchpanelNodePath(int32_t nodeFlag, std::string* path);

    // Sysfs node I/O. Returns true / 0 on success.
    static bool readTouchpanelNode(int32_t nodeFlag, std::string* out);
    static int32_t writeTouchpanelNode(int32_t nodeFlag, const std::string& info);

    // Diagnostic selection only: the service still falls through on failure.
    static Backend preferredBackend(int32_t nodeFlag);
    static const char* backendName(Backend backend);
};

}  // namespace oplus_touch
