// Centralized verbose-logging gate for this HAL.
//
// DEBUG/INFO/VERBOSE log calls must go through debug_enabled(). ERROR/WARN
// calls that report a genuine failure stay unconditional.
#pragma once

#include <sys/system_properties.h>

#include <cstring>

namespace oplus_touch {

inline bool debug_enabled() {
    char value[PROP_VALUE_MAX] = {};
    // The vendor property is an alias and takes precedence.
    int len = __system_property_get("persist.vendor.rianixia.debug", value);
    if (len <= 0) {
        len = __system_property_get("persist.sys.rianixia.debug", value);
    }
    if (len <= 0) return false;
    return std::strcmp(value, "1") == 0 || std::strcmp(value, "true") == 0;
}

}  // namespace oplus_touch
