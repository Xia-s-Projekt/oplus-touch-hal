// TouchClient - a probe for vendor.oplus.hardware.touch.IOplusTouch/default.
//
//   touch-client <nodeFlag> <value>   -> writes the node, then reads it back
//   touch-client --read <nodeFlag>    -> reads the node
//
// It is the verification vehicle for the rebuilt service: it uses the same
// generated AIDL backend, so it also proves the reserved transaction codes.

#include <android/binder_ibinder.h>
#include <android/binder_interface_utils.h>
#include <android/binder_manager.h>
#include <android/binder_process.h>
#include <android/log.h>

#include <aidl/vendor/oplus/hardware/touch/IOplusTouch.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

using ::aidl::vendor::oplus::hardware::touch::IOplusTouch;

static const char* kInstance = "vendor.oplus.hardware.touch.IOplusTouch/default";

int main(int argc, char** argv) {
    if (argc < 2) {
        fprintf(stderr, "usage: %s --read <nodeFlag> | <nodeFlag> <value>\n", argv[0]);
        return 2;
    }

    AIBinder* raw = AServiceManager_checkService(kInstance);
    if (raw == nullptr) {
        fprintf(stderr, "service %s not found\n", kInstance);
        return 1;
    }
    std::shared_ptr<IOplusTouch> service = IOplusTouch::fromBinder(::ndk::SpAIBinder(raw));
    if (service == nullptr) {
        fprintf(stderr, "fromBinder failed\n");
        return 1;
    }

    int32_t version = -1;
    if (service->getInterfaceVersion(&version).isOk()) {
        printf("getInterfaceVersion = %d\n", version);
    }
    std::string hash;
    if (service->getInterfaceHash(&hash).isOk()) {
        printf("getInterfaceHash = %s\n", hash.c_str());
    }

    const bool readOnly = (strcmp(argv[1], "--read") == 0);
    const int32_t nodeFlag = static_cast<int32_t>(strtol(argv[readOnly ? 2 : 1], nullptr, 10));

    if (!readOnly && argc >= 3) {
        const std::string value = argv[2];
        int32_t rc = -12345;
        if (service->touchWriteNodeFile(0, nodeFlag, value, &rc).isOk()) {
            printf("touchWriteNodeFile(node=%d, '%s') = %d\n", nodeFlag, value.c_str(), rc);
        } else {
            printf("touchWriteNodeFile(node=%d) failed\n", nodeFlag);
        }
    }

    int32_t supported = -1;
    if (service->isTouchNodeSupport(0, nodeFlag, &supported).isOk()) {
        printf("isTouchNodeSupport(node=%d) = %d\n", nodeFlag, supported);
    }

    std::string out;
    if (service->touchReadNodeFile(0, nodeFlag, &out).isOk()) {
        printf("touchReadNodeFile(node=%d) = '%s'\n", nodeFlag, out.c_str());
    } else {
        printf("touchReadNodeFile(node=%d) failed\n", nodeFlag);
    }

    return 0;
}
