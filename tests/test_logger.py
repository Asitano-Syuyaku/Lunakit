#!/usr/bin/env python3
"""Compile the real Logger methods against host-only SDK/filesystem test doubles."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = (root / 'src/logger/Logger.cpp').read_text()
header = '\n'.join(l for l in (root / 'include/logger/Logger.hpp').read_text().splitlines()
                   if not l.startswith('#include') and not l.startswith('#pragma'))
header = header.replace('private:', 'public:')


def method(prefix, text=source):
    start = text.index(prefix)
    brace = text.index('{', start)
    depth = 1
    end = brace + 1
    while depth:
        depth += (text[end] == '{') - (text[end] == '}')
        end += 1
    return text[start:end]

prefix = r'''
#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <cstdint>
#include <string>
#include <vector>
#include <cassert>
#include <netinet/in.h>
using u8=uint8_t; using u32=uint32_t; using size=size_t;
namespace hk { struct Result { uint32_t value; Result(uint32_t v=0):value(v){} bool succeeded()const{return !value;}
 bool failed()const{return !!value;} uint32_t GetInnerValueForDebug()const{return value;}};
namespace svc {void OutputDebugString(const char*,size_t);} namespace diag {extern "C" void hkLogSink(const char*,size_t);} }
namespace sead {struct Heap{};struct Stream {enum class Modes{Binary};};struct RamStreamSrc{RamStreamSrc(void*,size_t){}};
 struct ScopedCurrentHeapSetter{explicit ScopedCurrentHeapSetter(Heap*){}};}
struct DevGuiWriteStream{DevGuiWriteStream(sead::RamStreamSrc*,sead::Stream::Modes){} void rewind(){}};
struct Mock {bool file=true,disabled=true,loadFail=false,network=true,initFail=false,connectFail=false,badIP=false;
 int fd=7,port=1234,inits=0,sockets=0,connects=0,sends=0,requests=0;bool initialized=false,nested=false;
 int sendResult=-2;std::vector<std::string> debug;std::string sent;} mock;
namespace FsHelper {struct LoadData{const char* path;u8* buffer;long bufSize;};
 bool isFileExist(const char*){return mock.file;}
 hk::Result loadFileFromPath(LoadData& data){if(mock.loadFail)return 1;data.buffer=new u8[64];std::strcpy((char*)data.buffer,"127.0.0.1");return 0;}
 hk::Result writeFileToPath(void*,size_t,const char*){return 0;}}
namespace al {struct ByamlIter {const u8* p;ByamlIter(const u8* value):p(value){}
 bool tryGetBoolByKey(bool* out,const char*){*out=mock.disabled;return true;}
 bool tryGetStringByKey(const char** out,const char*){*out=(const char*)p;return true;}
 bool tryGetUIntByKey(u32* out,const char*){*out=mock.port;return true;}};
 struct ByamlWriter{ByamlWriter(sead::Heap*,bool){} void pushHash(){}void pop(){}void addBool(const char*,bool){}
 void addString(const char*,const char*){}void addUInt(const char*,u32){}void write(DevGuiWriteStream*){}size_t calcPackSize(){return 16;}};}
namespace nn {namespace nifm {void SubmitNetworkRequest(){++mock.requests;assert(mock.initialized);}bool IsNetworkRequestOnHold(){return false;}
 bool IsNetworkAvailable(){return mock.network;}}
namespace socket {hk::Result Initialize(void*,size_t,size_t,int){++mock.inits;mock.initialized=!mock.initFail;return mock.initFail?1:0;}
 int InetAton(const char* ip,in_addr*){assert(mock.initialized);assert(std::strcmp(ip,"127.0.0.1")==0);return !mock.badIP;}
 int Socket(int,int,int){++mock.sockets;assert(mock.initialized);return mock.fd;}
 uint16_t InetHtons(uint16_t p){return p;}
 hk::Result Connect(int,const sockaddr*,unsigned){++mock.connects;assert(mock.initialized);return mock.connectFail?1:0;}
 int Send(int,const void*,size_t,int);}}
'''
impl = '\n'.join(method(p) for p in ['Logger& Logger::instance()', 'extern "C" void hk::diag::hkLogSink',
    'hk::Result Logger::init(', 'void Logger::logDebug(', 'void Logger::log(const char* fmt, ...)',
    'void Logger::log(const char* fmt, va_list args)', 'hk::Result Logger::writeLoggerSave('])
impl += '\n' + method('void seadPrint(', (root / 'src/main.cpp').read_text())
body = r'''
void hk::svc::OutputDebugString(const char* p,size_t n){mock.debug.emplace_back(p,n);}
int nn::socket::Send(int fd,const void* p,size_t n,int flags){assert(mock.initialized&&fd>=0&&flags==0);++mock.sends;mock.sent.assign((const char*)p,n);
 if(mock.nested){mock.nested=false;Logger::log("nested %s","100%");}return mock.sendResult==-2?(int)n:mock.sendResult;}
void viaList(const char* fmt,...){va_list args;va_start(args,fmt);Logger::log(fmt,args);va_end(args);}
void reset(){auto& l=Logger::instance();delete l.mWriteStream;delete l.mRamStream;l.mWriteStream=nullptr;l.mRamStream=nullptr;
 l.mState=LoggerState::UNINITIALIZED;l.mSocketFd=-1;l.mIsDisabled=true;l.mSocketInitialized=false;l.mIsLogging.clear();mock=Mock{};}
void bothNoSend(){int before=mock.sends;Logger::log("value %d %s",42,"日本語");viaList("value %d %s",42,"日本語");assert(mock.sends==before);
 assert(mock.debug[mock.debug.size()-1]=="value 42 日本語"&&mock.debug[mock.debug.size()-2]=="value 42 日本語");}
int main(){auto& l=Logger::instance();
 reset();bothNoSend();assert(l.mSocketFd==-1);
 reset();mock.file=false;assert(l.init(nullptr,true).succeeded());assert(!l.mRamStream&&!l.mWriteStream);
 assert(l.writeLoggerSave(nullptr,true,"0",0).failed());
 reset();mock.disabled=false;assert(l.init(nullptr,true).succeeded());assert(mock.inits==1&&!l.mRamStream&&!l.mWriteStream);
 reset();mock.file=false;assert(l.init(nullptr).succeeded());assert(!mock.inits);bothNoSend();
 reset();assert(l.init(nullptr).succeeded());assert(!mock.inits);bothNoSend();
 reset();mock.loadFail=true;assert(l.init(nullptr).failed());assert(!mock.inits);bothNoSend();
 reset();mock.disabled=false;mock.initFail=true;assert(l.init(nullptr).failed());assert(!mock.requests&&!mock.sockets);bothNoSend();
 reset();mock.disabled=false;mock.network=false;assert(l.init(nullptr).failed());assert(!mock.sockets);bothNoSend();
 reset();mock.disabled=false;mock.fd=-1;assert(l.init(nullptr).failed());assert(!mock.connects);bothNoSend();
 reset();mock.disabled=false;mock.connectFail=true;assert(l.init(nullptr).failed());assert(l.mSocketFd==-1);bothNoSend();
 reset();mock.disabled=false;mock.port=0;assert(l.init(nullptr).failed());assert(!mock.inits);bothNoSend();
 reset();mock.disabled=false;mock.badIP=true;assert(l.init(nullptr).failed());assert(!mock.requests);bothNoSend();
 reset();mock.disabled=false;assert(l.init(nullptr).succeeded());assert(mock.sends==1);
 Logger::log("hello %d",5);assert(mock.sent=="hello 5");viaList("hello %d",6);assert(mock.sent=="hello 6");
 l.mIsDisabled=true;bothNoSend();l.mIsDisabled=false;l.mSocketFd=-1;bothNoSend();
 l.mSocketFd=7;l.mSocketInitialized=false;bothNoSend();l.mSocketInitialized=true;
 mock.sendResult=-1;viaList("send failed");assert(l.mState==LoggerState::DISCONNECTED&&l.mSocketFd==-1);bothNoSend();
 reset();mock.disabled=false;assert(l.init(nullptr).succeeded());mock.nested=true;int before=mock.sends;
 Logger::log("outer");assert(mock.sends==before+1&&mock.debug.back()=="nested 100%");
 const char raw[]="100% %s %n";before=mock.sends;hk::diag::hkLogSink(raw,4);assert(mock.sends==before&&mock.debug.back()=="100%");
 hk::diag::hkLogSink(raw,std::strlen(raw));assert(mock.sends==before&&mock.debug.back()==raw);
 seadPrint("exception %d",99);assert(mock.sends==before&&mock.debug.back()=="exception 99");
 std::string longText(3000,'x');viaList("%s",longText.c_str());assert(mock.sent.size()==0x4ff);
 assert(l.writeLoggerSave(nullptr,true,"0",0).succeeded());assert(l.mIsDisabled);bothNoSend();reset();
}
'''
with tempfile.TemporaryDirectory(prefix='lunakit-logger-test-') as tmp:
    cpp = Path(tmp) / 'test.cpp'
    cpp.write_text(prefix + header + '\nstatic constexpr int socketPoolSize=4096,socketAllocPoolSize=256;char socketPool[4352];\n' + impl + body)
    exe = Path(tmp) / 'test'
    subprocess.run(['clang++','-std=c++17','-g','-fsanitize=address,undefined',str(cpp),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
print('PASS: real Logger overloads/init, disabled/uninitialized/failures/reentry/debug sink; ASAN/UBSAN.')
