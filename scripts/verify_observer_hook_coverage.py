#!/usr/bin/env python3
"""Fail-closed static native G1b hook-site and Nerve callback ABI check."""
from pathlib import Path
import re
import sys

REQUIRED = {
    "HakoniwaPrepare Nerve": 0x511ABC,
    "HakoniwaDelete Nerve": 0x511AEC,
    "E3 Sequence destructor": 0x50AF7C,
    "Hakoniwa Sequence destructor": 0x50E428,
    "StageScene deleting destructor": 0x4C85F8,
    "StageScene normal destructor": 0x4C8474,
}

def audit(header, cpp):
    match = re.search(r"constexpr\s+Site\s+sites\s*\[\s*\]\s*=\s*\{(.*?)\};", header, re.S)
    if not match:
        raise ValueError("Missing site array")
    addresses = [int(x,16) for x in re.findall(
        r"^\s*\{\s*(0x[0-9a-fA-F]+)\s*,", match.group(1), re.M)]
    found = set(addresses)
    failures = [f"MISSING {name}: {address:#x}" for name,address in REQUIRED.items()
                if address not in found]
    if not found.intersection({0x50D13C, 0x50D330}):
        failures.append("MISSING E3 destroy Nerve handler")
    for name in ("observerHakoniwaPrepareCallback",
                 "observerHakoniwaDeleteStateCallback"):
        sig = re.search(r"\b"+name+r"\s*=\s*\[\]\(TrampolineStatic\(\)\s*,\s*([^)]*)\)", cpp)
        if not sig:
            failures.append(f"MISSING {name} callback")
        elif len(sig.group(1).split(",")) != 2:
            failures.append(f"ABI MISMATCH {name}: requires Nerve* and NerveKeeper*")
    return addresses,failures

def main(repo):
    root=Path(repo)
    header=(root/"include/camera/ObserverSceneTraceSite.h").read_text()
    cpp=(root/"src/devgui/windows/WindowTASTools.cpp").read_text()
    addresses,failed=audit(header,cpp)
    print(f"hook sites: {len(addresses)}: "+", ".join(hex(x) for x in addresses))
    for msg in failed:
        print("FAIL:",msg)
    if failed:
        print(f"G1b STRUCTURAL FAIL: {len(failed)} checks")
        return 1
    print("PASS: required static site addresses and Nerve ABI argument count")
    print("NOT A RUNTIME PASS: verify callback implementation, epoch, install and Yuzu order")
    return 0

if __name__=="__main__":
    sys.exit(main(sys.argv[1] if len(sys.argv)>1 else "."))
