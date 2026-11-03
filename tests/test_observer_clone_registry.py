#!/usr/bin/env python3
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = r'''
#include "camera/ObserverCloneRegistry.h"
#include "camera/ObserverNativeCameraNames.h"
#include <cassert>
int main() {
 assert(isObserverNativeCameraSupported("制限付きフォロー"));
 assert(isObserverNativeCameraSupported("制限付き平行"));
 assert(isObserverNativeCameraSupported("固定"));
 assert(isObserverNativeCameraSupported("完全固定"));
 assert(isObserverNativeCameraSupported("スタート"));
 assert(!isObserverNativeCameraSupported("プログラマブル"));
 assert(!isObserverNativeCameraSupported(nullptr));
 ObserverCloneRegistry<int,2> registry;
 assert(!registry.reserve(0));
 auto* first=registry.reserve(1); assert(first && first->failed && registry.find(1)==first);
 assert(!registry.usable(1));
 first->failed=false; first->clone=42;
 assert(registry.usable(1)==first);
 assert(!registry.reserve(1) && registry.find(1)->clone==42);
 auto* second=registry.reserve(2); assert(second && second->failed);
 assert(!registry.usable(2));
 assert(!registry.reserve(3) && registry.size()==2);
 registry.clear(); assert(!registry.find(1) && registry.size()==0);
 assert(registry.reserve(1));
}
'''
with tempfile.TemporaryDirectory() as directory:
    path = Path(directory)
    (path/'test.cpp').write_text(source)
    subprocess.run(['clang++','-std=c++20','-fsanitize=address,undefined','-I',str(root/'include'),str(path/'test.cpp'),'-o',str(path/'test')],check=True)
    subprocess.run([str(path/'test')],check=True)
print('PASS: native camera allowlist and per-scene ticket registry')
