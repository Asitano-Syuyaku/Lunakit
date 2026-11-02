#!/usr/bin/env python3
"""Test collision-native code guards with synthetic executable bytes."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
stub = '#pragma once\nusing s32=int; namespace al {class CollisionDirector;class ExecuteDirector;}\n'
program = r'''
#include "camera/ObserverPrivateCollisionNative.h"
#include <cassert>
#include <vector>
int main(){
 using namespace ObserverPrivateCollisionNative;
 using S=ObserverPrivateCollisionNativeStatus;
 constexpr unsigned char id[]={0x3c,0xa1,0x2d,0xfa,0xaf,0x9c,0x82,0xda,0x06,0x4d,0x16,0x98,0xdf,0x79,0xcd,0xa1};
 std::vector<unsigned char> text(0x893a14);
 CodeCheck synthetic[4];
 for(int i=0;i<4;++i){synthetic[i]=checks[i];synthetic[i].hash=ObserverDrawSite::hashBytes(text.data()+checks[i].offset,checks[i].size);}
 ObserverPrivateCollisionNativeFunctions f;
 auto check=[&](const unsigned char* b,std::size_t n,bool v,const unsigned char* t,std::size_t size){return detail::resolve(b,n,v,t,size,synthetic,4,f);};
 assert(check(id,sizeof(id),true,text.data(),text.size())==S::Ready);
 assert(reinterpret_cast<std::uintptr_t>(f.executeCtor)==reinterpret_cast<std::uintptr_t>(text.data()+0x891158));
 assert(reinterpret_cast<std::uintptr_t>(f.collisionCtor)==reinterpret_cast<std::uintptr_t>(text.data()+0x846950));
 assert(resolve(id,sizeof(id),true,text.data(),text.size(),f)==S::CodeMismatch && !f.executeCtor);
 assert(check(nullptr,sizeof(id),true,text.data(),text.size())==S::MissingData && !f.collisionCtor);
 assert(check(id,3,true,text.data(),text.size())==S::UnsupportedBuild);
 assert(check(id,sizeof(id),false,text.data(),text.size())==S::UnsupportedBuild);
 assert(check(id,sizeof(id),true,text.data(),text.size()-1)==S::TextTooSmall);
 for(auto c:synthetic){text[c.offset]^=1;assert(check(id,sizeof(id),true,text.data(),text.size())==S::CodeMismatch && !f.executeCtor);text[c.offset]^=1;}
}
'''
with tempfile.TemporaryDirectory(prefix="lunakit-observer-collision-native-") as directory:
    directory = Path(directory)
    for sub, name in (("Collision", "CollisionDirector"), ("Execute", "ExecuteDirector")):
        path = directory / f"al/Library/{sub}"
        path.mkdir(parents=True)
        (path / f"{name}.h").write_text(stub)
    source, executable = directory / "test.cpp", directory / "test"
    source.write_text(program)
    subprocess.run(["clang++", "-std=c++20", "-g", "-fsanitize=address,undefined",
                    "-I", str(directory), "-I", str(root / "include"), str(source), "-o", str(executable)], check=True)
    subprocess.run([str(executable)], check=True)
print("PASS: isolated collision native resolver rejects modified code and builds (ASan/UBSan)")
