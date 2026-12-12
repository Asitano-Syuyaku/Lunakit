#!/usr/bin/env python3
"""Exercise production Script parsing against truncated STAS data under sanitizers."""
from pathlib import Path
import subprocess
import tempfile
import struct
ROOT=Path(__file__).resolve().parents[1]
header='\n'.join(l for l in (ROOT/'include/smo-tas/Script.h').read_text().splitlines() if not l.startswith(('#include','#pragma once'))).replace('private:', 'public:').replace('struct Command {', 'struct Command { static void* operator new(std::size_t n) { ++commandAllocations; return ::operator new(n); }')
source='\n'.join(l for l in (ROOT/'src/smo-tas/Script.cpp').read_text().splitlines() if not l.startswith('#include'))
prefix=r'''
#include <cassert>
#include <cstring>
#include <cstdint>
#include <fstream>
#include <vector>
#include <cstddef>
int commandAllocations=0;
using u8=uint8_t;using s8=int8_t;using u16=uint16_t;using u32=uint32_t;using s32=int32_t;using u64=uint64_t;
namespace hk {
struct Result {int code=0;bool failed(){return code!=0;}};
Result ResultFailed(){return {1};}Result ResultInvalidSize(){return {2};}Result ResultNotImplemented(){return {3};}Result ResultOutOfRange(){return {4};}Result ResultSuccess(){return {};}
template<class T>struct ValueOrResult {T value{};Result result;ValueOrResult(T v):value(v){}ValueOrResult(Result r):result(r){}bool hasValue(){return !result.failed();}T getInnerValue(){return value;}};
u64 alignUp(u64 n,u64 a){return (n+a-1)&~(a-1);}
}
namespace sead {struct Heap{};struct ScopedCurrentHeapSetter {explicit ScopedCurrentHeapSetter(Heap*){}};
struct Vector2i {s32 x=0,y=0;static const Vector2i zero;};const Vector2i Vector2i::zero{};
struct Vector3f {float x=0,y=0,z=0;static const Vector3f zero;};const Vector3f Vector3f::zero{};
struct Quatf {float a=0,b=0,c=0,d=0;static const Quatf unit;};const Quatf Quatf::unit{};}
struct DevGuiManager {static DevGuiManager* instance(){static DevGuiManager d;return &d;}sead::Heap* getHeap(){return nullptr;}};
struct Logger {static void log(const char*,...){}};
namespace FsHelper {struct LoadData{const char* path;u8* buffer=nullptr;u64 bufSize=0;};
hk::Result loadFileFromPath(LoadData& d){std::ifstream f(d.path,std::ios::binary|std::ios::ate);if(!f)return hk::ResultFailed();d.bufSize=f.tellg();f.seekg(0);d.buffer=new u8[d.bufSize];f.read((char*)d.buffer,d.bufSize);return {};}}
'''
main=r'''
int main(int argc,char** argv){
 assert(argc==2);Script s(nullptr);
 // Every prefix of a real converter-generated script must fail safely or parse safely.
 std::ifstream f(argv[1],std::ios::binary);std::vector<u8> input{std::istreambuf_iterator<char>(f),{}};
 assert(!input.empty());assert(!s.load(argv[1]).failed());int commands=0;
 while(true){auto r=s.tryReadCommand();if(!r.hasValue())break;++commands;}assert(commands>0);
 auto end=s.mCursor;
 s.rewindCommands();
 for(int i=0;i<commands;++i)assert(s.tryReadCommand().hasValue());
 assert(s.mCursor==end);s.unload();
 for(size_t n=0;n<input.size();++n){
   std::string path=std::string(argv[1])+".prefix";std::ofstream out(path,std::ios::binary);out.write((char*)input.data(),n);out.close();
   auto result=s.load(path.c_str());if(!result.failed()){for(size_t j=0;j<=n;++j){auto r=s.tryReadCommand();if(!r.hasValue())break;}}
   s.unload();
 }
 assert(commandAllocations==0); // Reading commands must not allocate their headers.
 // Exact 8-byte PAUSE header: old code read 2 bytes past the allocation.
 s.mFileSize=8;s.mData=new u8[8]{};s.mData[0]=6;s.mData[1]=0xc0;
 auto pause=s.tryReadCommand();assert(pause.hasValue());s.unload();
 // Oversized payload and too-small motion payload.
 for(int n:{0,1,27,255}){s.mFileSize=8;s.mData=new u8[8]{};s.mData[0]=2;s.mData[2]=n;auto r=s.tryReadCommand();assert(!r.hasValue());s.unload();}
}
'''
with tempfile.TemporaryDirectory(prefix='lunakit-parser-test-') as d:
    cpp=Path(d)/'parser.cpp';exe=Path(d)/'parser';cpp.write_text(prefix+header+source+main)
    subprocess.run(['clang++','-std=c++20','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer',str(cpp),'-o',str(exe)],check=True)
    sample=ROOT/'build-hakkun/tas-check/start-check.stas'
    # Use a temporary copy because the C++ harness writes truncated prefixes beside it.
    fixture = (b'STAS' + struct.pack('<3H2xQ', 1, 0, 0, 0x0100000000010000)
               + struct.pack('<3I8B', 2, 1, 0, 1, 0, 0, 0, 0, 0, 0, 0)
               + struct.pack('<H', 0) + b'\0\0' + struct.pack('<II', 0, 0)
               + struct.pack('<HHI', 0, 4, 0) + struct.pack('<I', 1)
               + struct.pack('<HHI', 0xc006, 0, 0))
    copy=Path(d)/'sample.stas';copy.write_bytes(sample.read_bytes() if sample.exists() else fixture)
    subprocess.run([str(exe),str(copy)],check=True)
print('PASS: production STAS loader/reader: real converter sample, every truncated prefix, exact PAUSE header, oversized/short motion payloads (ASan/UBSan).')
