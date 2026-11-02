#!/usr/bin/env python3
"""Validate native addresses and failure handling using synthetic text bytes."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
stub = r'''
#pragma once
using s32=int;
namespace al {class CameraDirector;class CameraInputHolder;class ICameraInput;class CameraTicket;class CameraPoser;class PlacementId;}
namespace sead {class Matrix34f;}
using ObserverSetViewInput=void(*)(al::CameraDirector*,const al::ICameraInput*,s32);
using ObserverNativeCameraCreate=al::CameraTicket*(*)(al::CameraDirector*,al::CameraPoser*,const al::PlacementId*,const char*,s32,const sead::Matrix34f&,bool);
'''
program = r'''
#include "camera/ObserverPrivateNative.h"
#include <cassert>
#include <cstring>
#include <vector>
int main(){
 constexpr unsigned char id[]={0x3c,0xa1,0x2d,0xfa,0xaf,0x9c,0x82,0xda,0x06,0x4d,0x16,0x98,0xdf,0x79,0xcd,0xa1};
 struct Prefix {size_t offset;unsigned char bytes[16];};
 constexpr Prefix prefixes[]={
  {0x830eec,{0xf5,0x0f,0x1d,0xf8,0xf4,0x4f,0x01,0xa9,0xfd,0x7b,0x02,0xa9,0xfd,0x83,0x00,0x91}},
  {0x832478,{0xf4,0x4f,0xbe,0xa9,0xfd,0x7b,0x01,0xa9,0xfd,0x43,0x00,0x91,0xf4,0x03,0x01,0x2a}},
  {0x831f60,{0x00,0x2c,0x40,0xf9,0x73,0x01,0x00,0x14,0x08,0x2c,0x40,0xf9,0x01,0x01,0x00,0xf9}},
  {0x831f74,{0x08,0x2c,0x40,0xf9,0x08,0x05,0x40,0xf9,0x01,0xd9,0x22,0xf8,0xc0,0x03,0x5f,0xd6}},
  {0x831860,{0xff,0xc3,0x01,0xd1,0xfa,0x67,0x02,0xa9,0xf8,0x5f,0x03,0xa9,0xf6,0x57,0x04,0xa9}},
  {0x0c7640,{0xf4,0x4f,0xbe,0xa9,0xfd,0x7b,0x01,0xa9,0xfd,0x43,0x00,0x91,0xa1,0xdd,0x00,0xd0}},
  {0x97215c,{0xf5,0x0f,0x1d,0xf8,0xf4,0x4f,0x01,0xa9,0xfd,0x7b,0x02,0xa9,0xfd,0x83,0x00,0x91}},
 };
 std::vector<unsigned char> text(0x97215c+16);
 for(const auto& p:prefixes)std::memcpy(text.data()+p.offset,p.bytes,sizeof(p.bytes));
 ObserverPrivateNativeFunctions f;
 using S=ObserverPrivateNativeStatus;
 auto check=[&](const unsigned char* bid,size_t size,bool version,const unsigned char* t,size_t n){return resolveObserverPrivateNative(bid,size,version,t,n,f);};
 assert(check(id,sizeof(id),true,text.data(),text.size())==S::Ready);
 assert(reinterpret_cast<std::uintptr_t>(f.directorCtor)==reinterpret_cast<std::uintptr_t>(text.data()+0x830eec));
 assert(reinterpret_cast<std::uintptr_t>(f.inputHolderCtor)==reinterpret_cast<std::uintptr_t>(text.data()+0x832478));
 assert(reinterpret_cast<std::uintptr_t>(f.setViewInput)==reinterpret_cast<std::uintptr_t>(text.data()+0x831f74));
 assert(reinterpret_cast<std::uintptr_t>(f.getViewInput)==reinterpret_cast<std::uintptr_t>(text.data()+0x831f60));
 assert(reinterpret_cast<std::uintptr_t>(f.createCamera)==reinterpret_cast<std::uintptr_t>(text.data()+0x831860));
 assert(check(nullptr,sizeof(id),true,text.data(),text.size())==S::MissingData && !f.createCamera);
 assert(check(id,4,true,text.data(),text.size())==S::UnsupportedBuild && !f.setViewInput);
 assert(check(id,sizeof(id),false,text.data(),text.size())==S::UnsupportedBuild);
 assert(check(id,sizeof(id),true,text.data(),text.size()-1)==S::TextTooSmall);
 for(const auto& p:prefixes){text[p.offset]^=1;assert(check(id,sizeof(id),true,text.data(),text.size())==S::CodeMismatch && !f.directorCtor);text[p.offset]^=1;}
}
'''
with tempfile.TemporaryDirectory(prefix="lunakit-observer-private-native-") as directory:
    directory = Path(directory)
    (directory / "camera").mkdir()
    (directory / "camera/ObserverCameraClone.h").write_text(stub)
    source, executable = directory / "test.cpp", directory / "test"
    source.write_text(program)
    subprocess.run(["clang++", "-std=c++20", "-g", "-fsanitize=address,undefined",
                    "-I", str(directory), "-I", str(root / "include"), str(source), "-o", str(executable)], check=True)
    subprocess.run([str(executable)], check=True)
print("PASS: private native function lookup rejects mismatched builds and code (ASan/UBSan)")
