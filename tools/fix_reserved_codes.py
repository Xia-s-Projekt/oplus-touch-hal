#!/usr/bin/env python3
"""Rewrite the AIDL reserved transaction codes to the pair the ROM's client uses.

The SDK aidl emits the older pair:
    FIRST_CALL_TRANSACTION + 16777214 -> getInterfaceVersion
    FIRST_CALL_TRANSACTION + 16777213 -> getInterfaceHash

The shipped client stub (system_ext/framework/vendor.oplus.hardware.touch-V2-java.jar)
uses the newer pair:
    TRANSACTION_getInterfaceHash   = 16777214
    TRANSACTION_getInterfaceVersion = 16777215

With the generated pair in place the client sends getInterfaceHash (16777214) and
the backend answers it with a version int: the reply is type-mismatched, the
interface is rejected and every other check still passes. So the two case
labels are rewritten after generation.

Usage: fix_reserved_codes.py <generated-tree>
"""
import pathlib
import sys

OLD_VERSION = "FIRST_CALL_TRANSACTION + 16777214 /*getInterfaceVersion*/"
NEW_VERSION = "FIRST_CALL_TRANSACTION + 16777215 /*getInterfaceVersion*/"
OLD_HASH = "FIRST_CALL_TRANSACTION + 16777213 /*getInterfaceHash*/"
NEW_HASH = "FIRST_CALL_TRANSACTION + 16777214 /*getInterfaceHash*/"

STALE = "FIRST_CALL_TRANSACTION + 16777213"


def main() -> int:
    if len(sys.argv) != 2:
        print(__doc__)
        return 2
    root = pathlib.Path(sys.argv[1])
    touched = 0
    for path in sorted(root.rglob("*.cpp")):
        text = path.read_text()
        if OLD_VERSION not in text and OLD_HASH not in text:
            continue
        new = text.replace(OLD_VERSION, NEW_VERSION).replace(OLD_HASH, NEW_HASH)
        path.write_text(new)
        touched += 1
        print(f"[ok] reserved codes rewritten: {path}")
    if touched == 0:
        print("[fail] no generated file carried the stale reserved codes")
        return 1
    for path in sorted(root.rglob("*.cpp")):
        if STALE in path.read_text():
            print(f"[fail] stale reserved code still present: {path}")
            return 1
    print(f"[ok] {touched} file(s) patched, no stale code left")
    return 0


if __name__ == "__main__":
    sys.exit(main())
