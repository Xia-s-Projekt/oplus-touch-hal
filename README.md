# OplusTouch — Transsion touch-driver backend for `vendor.oplus.hardware.touch.IOplusTouch`

A vendor AIDL service that gives the OPlus framework gesture code a real
backend on the Transsion touch driver (`adaptive-ts.ko`).

## What it does

The framework resolves the interface by name:

    com/android/server/wm/ColorTouchNodeManagerService.java:153
      IOplusTouch.Stub.asInterface(
          ServiceManager.checkService("vendor.oplus.hardware.touch.IOplusTouch/default"))

Without a registered backend, every Oplus touch-node operation is a no-op: the
black-screen gesture controller cannot read or write the double-tap state, and
the double-tap-to-wake setting has no way of reaching the driver.

The stock OPlus implementation (`vendor-oplus-hardware-touch-V2-service`) speaks
the OnePlus kernel interface `/proc/touchpanel/*`. This service translates the
same operations into the Transsion gesture node.

## Prebuilt

[Get Prebuilt](https://github.com/Xia-s-Projekt/oplus-touch-hal/releases/latest) — AArch64 ODM archive containing the service under `odm/bin/hw/` and its init rc under `odm/etc/init/`.

## The Transsion gesture node

Owned by `adaptive-ts.ko` (log tag `tran_touch`):

- `/proc/gesture_function` — write-only command node, three characters;
- `/proc/gesture_state` — read-only, one line per gesture.

Measured polarity: `<gesture>1` enables, `<gesture>2` disables.

    cc1 -> "cc : 1"     fp1 -> "fp : 1"
    cc2 -> "cc : 0"     fp2 -> "fp : 0"

## The interface

Recovered from the ROM's own AIDL stub,
`system_ext/framework/vendor.oplus.hardware.touch-V2-java.jar`:

    interface IOplusTouch {
        int initialize();                                        // txn 1
        int isTouchNodeSupport(int deviceId, int nodeFlag);       // txn 2
        String touchReadNodeFile(int deviceId, int nodeFlag);     // txn 3
        int touchWriteNodeFile(int deviceId, int nodeFlag, String info);   // txn 4
        int touchWriteBtInfo(int deviceId, int nodeFlag, String info);    // txn 5
        oneway void touchWriteNodeFileOneWay(int deviceId, int nodeFlag, String info); // txn 6
        int touchNotifyClient(int clientFlag, in OplusTouchInfo info);   // txn 7
        int registerEventCallback(IOplusTouchEventCallback callback);    // txn 8
        int unregisterEventCallback(IOplusTouchEventCallback callback);  // txn 9
    }

Version 2, interface hash `ef41c5fab372bb5ad6a417f606845c87cf0e9b17`.

## Node mapping

| flag | Oplus name | behaviour |
|---|---|---|
| 1 | `DOUBLE_TAP_ENABLE_NODE` | "1" -> `cc1`, anything else -> `cc2`; read returns "1"/"0" from the live state |
| 21 | `DOUBLE_TAP_INDEP_NODE` | gesture config; bit `0x10000` is the double tap. Can only enable — the framework re-syncs this node with the bit cleared for other scenes, and honouring that would fight the user's setting. Read returns the canonical hex "10000"/"0" |
| 39 (`0x27`) | gesture-support gate | `isTouchNodeSupport` answers 1; the framework uses it to decide whether the black-screen gesture may run at all |

The framework writes the config with `String.valueOf(int)` (decimal) and parses
it with `Integer.parseInt(s, 16)`, so both readings are accepted.

## Build

    ./build.sh

Regenerates the AIDL backend, rewrites the reserved transaction codes, compiles
with NDK r27c and links the device's `libbinder_ndk.so` with a static libc++.

The SDK `aidl` emits the older reserved pair (`16777214` version,
`16777213` hash) while the ROM's client stub uses `16777215` / `16777214`;
`tools/fix_reserved_codes.py` rewrites the two case labels after every
generation. Without that the client asks for the hash, receives a version int,
and the interface is rejected.

The generation drops `@VintfStability` on purpose: a VINTF-stable binder is
refused by servicemanager unless the instance is declared in the device VINTF
manifest, and this service has to be able to register under any name.

## Verification

`src/TouchClient.cpp` is the probe:

    touch-client --read 21
    touch-client 21 65536
    touch-client 1 1


## SELinux requirements

- File context: `/vendor/bin/hw/vendor\.oplus\.hardware\.touch-V2-service` (or `/odm/bin/hw/...`) -> `u:object_r:mtk_hal_light_exec:s0`
- Policy rules:
  - `(allow mtk_hal_light proc_gesture_function (file (write open getattr)))`
  - `(allow mtk_hal_light proc_gesture_state (file (read open getattr)))`
## The gesture slot table (17 slots, verified on device 2026-11-03)

`/proc/gesture_state` lists 17 slots; each is enabled/disabled on its own with a
**3-character** write to `/proc/gesture_function`: `<name>1` enables, `<name>2`
disables. Read-back confirms each write hits only its own slot.

The mapping comes from the driver's own table, `gesture_maps` in
`vendor/lib/modules/adaptive-ts.ko` (.data + 0x428, 17 x 12 bytes:
`char name[4]; u32 id; u32 category`), cross-checked against the kernel's
`gesture_data_write code1[%x] enable[%d]` log line:

| slot | driver id | category | meaning |
|---|---|---|---|
| `cc` | 0xcc | 0 | double click / double tap (the Oplus path; `g_gtp_gesture=0xcc`) |
| `aa` | 0xaa | 1 | two-finger combination |
| `ab` | 0xab | 1 | two-finger combination |
| `ba` | 0xba | 1 | two-finger combination |
| `bb` | 0xbb | 1 | two-finger combination |
| `w0` | 0x77 | 2 | draw-letter gesture, letter `W`, variant 0 |
| `o0` | 0x6f | 2 | draw-letter gesture, letter `O`, variant 0 |
| `m0` | 0x6d | 2 | draw-letter gesture, letter `M`, variant 0 (the "music" gesture) |
| `e0` | 0x65 | 2 | draw-letter gesture, letter `E`, variant 0 |
| `c0` | 0x63 | 2 | draw-letter gesture, letter `C`, variant 0 |
| `z0` | 0x7a | 2 | draw-letter gesture, letter `Z`, variant 0 |
| `s0` | 0x73 | 2 | draw-letter gesture, letter `S`, variant 0 |
| `v0` | 0x76 | 2 | draw-letter gesture, letter `V`, variant 0 |
| `al` | 0xff | 3 | reserved / all-gestures |
| `3e` | 0x3e | 4 | three-finger gesture |
| `5e` | 0x5e | 4 | five-finger gesture |
| `fp` | 0xbe | 4 | fingerprint / FOD gesture (reports `KEY_F13`, "gesture FOD key finger down/up") |

The driver also exports the category gates as sysfs attributes
(`gesturedouble_enabled`, `gestureclick_enabled`, `gesturechar_enabled`,
`gesturemusic_enabled`, `gesture_status`, `gesture_test`) — the letter slots
belong to the char/music group, i.e. the Transsion "draw a letter to launch"
feature.

Only variant `0` exists per letter: `w1`, `o1`, `m1` … are not slots (the
write is rejected, the slot does not appear).

**The letter slots need TWO switches, not one** (proven from the module binary,
not inferred). `gesture_data_write` (`adaptive-ts.ko`, 0x2564) looks the name up
in `gesture_maps` with `strncmp` and then takes TWO different branches:

- the matched entry's **category** (u32 at entry+8) selects a global switch via
  the table at `.rodata+0x2fa8` — category 3 (`al`) writes
  `gesturechar_enabled` (.bss+0x19c), category 0 (`cc`) writes
  `gesturedouble_enabled`, category 4 (`fp`) writes `gestureclick_enabled`;
- independently, a **per-slot** byte is written into the matched entry itself
  (`strb` at entry+3).

So `al1` raises the master switch of the letter category and `o01` raises the
`o0` slot byte. `o01` alone leaves `gesturechar_enabled` at 0, and
`GestureIdTranslate` (0x1f10) then refuses the gesture with
`Sorry, this gesture has been disabled` (0x1f4c). Both writes are required:
`al1` then `o01`.

The report path stores the matched id in one byte of the driver's own state
(.bss+0x3a) and injects `EV_KEY/KEY_F13` (183) on the touch device
(`input_event` at 0x1f8c). `/proc/gesture_function` returns that stored id as
its first byte.

**Command-format caveats (measured, not inferred)**
- The command is exactly 3 characters: two name characters plus one enable
  digit. A 4-character write (`aa11`) is **accepted** — the trailing fourth
  character is ignored, and `aa11` behaves exactly like `aa1`. Do not rely on
  length validation here.
- A well-formed but **unknown** name is rejected: `be1` and `zz1` both fail
  the write (`printf: write: Operation not permitted`) and leave every slot
  unchanged. The driver logs `bad command format 0:z 1:z 2:1!!!` for `zz1`.
  Only the 17 names above may be sent.
- The write is privileged: `su -c` succeeds, a plain shell write gets
  `Operation not permitted`. The HAL reaches it as `mtk_hal_light`.

**No ROM-side caller for the other 16 slots.** `services.jar`, `framework.jar`,
`oplus-framework.jar`, `oplus-services.jar`, `mediatek-framework.jar`,
`mediatek-services.jar` and `vendor.oplus.hardware.touch-V2-java.jar` contain
zero exact-match instances of these 2-character names (per-dex string-pool
scan). The Oplus ROM only ever drives `cc`, through node 1
(`DOUBLE_TAP_ENABLE_NODE`) and node 21 (`DOUBLE_TAP_INDEP_NODE`); the letter,
multi-finger and fingerprint slots belong to the MTK gesture stack and have no
caller in this tree, so they can only be exercised by writing
`/proc/gesture_function` directly.

**Draw-O-to-Camera: the implemented path** (verified on the device)

The HAL arms the letter at start-up with `al1` + `o01`, then watches
`/dev/input/event4` in one thread blocked in `epoll_wait()` — no polling, no
periodic timer, no wakeup source. Two independent recognition paths exist:

1. the **driver's own report**: the driver injects `EV_KEY/KEY_F13` (183) and
   stores the matched id; the watcher reads that id back from
   `/proc/gesture_function`;
2. the **geometric recogniser** (`GestureShape`): the raw multitouch stroke is
   reconstructed from `ABS_MT_*` events and classified as an O (closed loop,
   bounded extent, path/diagonal ratio, enclosed area, angular sweep).

Path 2 is the one that works on this device: the stock panel never reports a
letter gesture, because the letter category is off in the stock ROM and no
ROM-side caller turns it on.

**Verified end-to-end on the device.** With the rebuilt HAL running in the
`hal_allocator_default` domain and the panel dark, a synthetic O-stroke
injected into `event4` (48-point ellipse, `ABS_MT_SLOT`/`ABS_MT_TRACKING_ID`/
`ABS_MT_POSITION_X`/`ABS_MT_POSITION_Y` + `SYN_REPORT`) produced:

    OplusTouchService: camera start status 0
    ResumedActivity: ActivityRecord{... com.transsion.camera/.app.CaptureActivity t185}

i.e. the wake keyevent (`cmd input keyevent 224`) lit the panel
(`/sys/class/drm/card0-DSI-1/dpms` went `Off` -> `On`) and the camera activity
came to the foreground.

**The HAL must not steal the live Binder instance.** An isolated probe of the
same binary registers `vendor.oplus.hardware.touch.IOplusTouch/default` and
takes it over from the running service; when the probe dies the instance
disappears and the framework's callers get a dead service. Restart the real
service (`kill` it — init restarts it and it re-registers) after any probe.

**`input keyevent 26` is a reboot on this ROM.** KEYCODE_POWER from a shell
reboots the device (`sys.boot.reason` = `reboot,shell`). Use
`input keyevent 223` (KEYCODE_SLEEP) to blank the panel and `224` to wake it.

## Debug logging

Verbose logging is off by default. Every DEBUG/INFO/VERBOSE log call in this
HAL is gated by `persist.sys.rianixia.debug`; the vendor alias
`persist.vendor.rianixia.debug` takes precedence when it is set. `1` or `true`
enables debug output, unset/`0`/`false` keeps logcat quiet:

    adb shell setprop persist.sys.rianixia.debug 1

Restart the HAL after changing the property. ERROR/WARN logs for genuine
failures are always emitted, including the DT2W power-wakeup fallback warning.
The AIDL interface is unchanged.
