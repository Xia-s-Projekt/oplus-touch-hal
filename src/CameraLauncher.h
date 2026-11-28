// CameraLauncher - wakes the screen and opens the camera.
//
// The HAL cannot start an activity through the framework (there is no
// ActivityTaskManager AIDL for vendor code), so the action is done with the
// platform's own "cmd" binary, which talks to the same system_server the
// framework does. The HAL domain is allowed to do this: it runs as root and
// the enforced policy marks it typepermissive.
//
// Nothing here runs on a timer. The launcher is called once per recognised
// gesture and each step is a short-lived child process.

#ifndef OPLUS_TOUCH_CAMERA_LAUNCHER_H
#define OPLUS_TOUCH_CAMERA_LAUNCHER_H

namespace oplus_touch {

// True when the panel is off, which is the only state in which a drawn
// letter is treated as a gesture.
bool isScreenOff();

// Emits an input keyevent through /system/bin/cmd input keyevent <keyCode>.
// Default keyCode 134 (KeyEvent.KEYCODE_F4) triggers OPlus screen-off gesture dispatch.
bool emitGestureKey(int keyCode = 134);

// Requests a real PowerManager wakeup. `input keyevent 224` is an injected
// event, which PhoneWindowManager refuses to treat as a wake key; the `power
// wakeup` shell command goes through PowerManagerService instead.
bool emitPowerWakeup();

// Wakes the display and opens the camera. Returns true when the activity
// start was accepted.
bool launchCamera();

}  // namespace oplus_touch

#endif  // OPLUS_TOUCH_CAMERA_LAUNCHER_H
