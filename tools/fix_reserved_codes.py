#!/usr/bin/env python3
"""Verify / normalize the AIDL reserved transaction codes for OS16.

On the wire the Binder reserved codes are fixed by the platform, not by the
FIRST_CALL_TRANSACTION offset used in generated C++:

    getInterfaceVersion = 16777215 = 0xffffff
    getInterfaceHash    = 16777214 = 0xfffffe

Evidence (OS16 donor, static):
  - vendor.oplus.hardware.touch-V2-ndk.so BpOplusTouch disassembly:
        mov w1, #0xffffff  ; AIBinder_transact   -> getInterfaceVersion
        mov w1, #0xfffffe  ; AIBinder_transact   -> getInterfaceHash
    BnOplusTouch::onTransact compares w24 against 0xfffffe (hash case) and
    0xffffff (version case).
  - system_ext/framework/vendor.oplus.hardware.touch-V2-java.jar dex:
        TRANSACTION_getInterfaceVersion = 16777215
        TRANSACTION_getInterfaceHash    = 16777214

The generated NDK code spells these as FIRST_CALL_TRANSACTION + N with
FIRST_CALL_TRANSACTION = 1, so the required offsets are 16777214 (version) and
16777213 (hash) -- exactly what build-tools 35.0.0 emits by default.

A previous revision of this script shifted both offsets by +1, producing
on-wire 0x1000000 / 0xffffff. That made a getInterfaceHash request land in the
version case (int reply for a string request) and the client rejected the
interface. This script now refuses that pair and rewrites it back to the donor
pair if a future generator emits it.

Usage: verify_reserved_codes.py <generated-tree>
"""
import pathlib
import sys

VERSION_OFF = "FIRST_CALL_TRANSACTION + 16777214 /*getInterfaceVersion*/"
HASH_OFF = "FIRST_CALL_TRANSACTION + 16777213 /*getInterfaceHash*/"
BAD_VERSION_OFF = "FIRST_CALL_TRANSACTION + 16777215 /*getInterfaceVersion*/"
BAD_HASH_OFF = "FIRST_CALL_TRANSACTION + 16777214 /*getInterfaceHash*/"


def main() -> int:
    if len(sys.argv) != 2:
        print(__doc__)
        return 2
    root = pathlib.Path(sys.argv[1])
    touched = 0
    checked = 0
    for path in sorted(root.rglob("*.cpp")):
        text = path.read_text()
        if "/*getInterfaceVersion*/" not in text and "/*getInterfaceHash*/" not in text:
            continue
        checked += 1
        new = text.replace(BAD_VERSION_OFF, VERSION_OFF).replace(BAD_HASH_OFF, HASH_OFF)
        if new != text:
            path.write_text(new)
            touched += 1
            print(f"[fix] reserved codes normalized: {path}")
        if VERSION_OFF not in new or HASH_OFF not in new:
            print(f"[fail] unexpected reserved codes in {path}")
            return 1
    if checked == 0:
        print("[fail] no generated file carried the reserved codes")
        return 1
    for path in sorted(root.rglob("*.cpp")):
        text = path.read_text()
        if BAD_VERSION_OFF in text or BAD_HASH_OFF in text:
            print(f"[fail] stale reserved code still present: {path}")
            return 1
    print(f"[ok] {checked} file(s) verified, {touched} normalized (0xffffff version / 0xfffffe hash)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
