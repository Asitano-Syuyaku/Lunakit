#!/usr/bin/env python3
"""Exercise metadata-only monitoring without providing any content-reading API."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
header = (root / 'include/helpers/FileMonitor.h').read_text().replace('#include "nn/fs/fs_types.h"', '').replace('private:', 'public:').replace('#pragma once', '')
source = '\n'.join(line for line in (root / 'src/helpers/FileMonitor.cpp').read_text().splitlines() if not line.startswith('#include'))
prefix = r'''
#include <cassert>
#include <algorithm>
#include <cstring>
#include <cstdint>
#include <map>
#include <string>
#include <vector>
using s64=int64_t;
struct Mock {
 std::map<std::string,std::string> files{{"a.stas",std::string(10000,'a')},{"empty.stas",""}};
 std::map<std::string,uint64_t> modified{{"a.stas",10},{"empty.stas",10}};
 std::vector<std::string> names;size_t cursor=0;int dirs=0,operations=0,timestamps=0;
 bool reverse=false,failOpenDir=false,failEntry=false,failTime=false,unknownTime=false,uploading=false;
} fs;
namespace nn::fs {
struct Result {bool failure=false;bool IsFailure(){return failure;}};
struct DirectoryHandle{};struct DirectoryEntry{char mName[769]{};s64 mFileSize=0;};constexpr int OpenDirectoryMode_File=1;
Result OpenDirectory(DirectoryHandle*,const char*,int){++::fs.operations;if(::fs.failOpenDir)return {true};++::fs.dirs;::fs.names.clear();for(auto& [n,b] : ::fs.files)::fs.names.push_back(n);if(::fs.reverse)std::reverse(::fs.names.begin(),::fs.names.end());::fs.cursor=0;return {};}
void CloseDirectory(DirectoryHandle){++::fs.operations;--::fs.dirs;assert(::fs.dirs==0);}
Result ReadDirectory(s64* n,DirectoryEntry* entry,DirectoryHandle,s64 capacity){++::fs.operations;assert(capacity==1);if(::fs.failEntry)return {true};if(::fs.cursor==::fs.names.size()){*n=0;return {};}*n=1;auto& name=::fs.names[::fs.cursor++];std::strcpy(entry->mName,name.c_str());entry->mFileSize=::fs.files[name].size();return {};}
// No OpenFile, ReadFile or hashing API is provided: content access cannot link.
}
'''
main = r'''
using Monitor=FileMonitor;using Result=Monitor::Result;double now=0;
Monitor::TimeResult readTime(const char* path,uint64_t& modified){++fs.operations;++fs.timestamps;if(fs.failTime || fs.uploading)return Monitor::TimeResult::Failed;if(fs.unknownTime)return Monitor::TimeResult::Unavailable;modified=fs.modified[std::string(path).substr(5)];return Monitor::TimeResult::Known;}
Result tick(Monitor& monitor){int before=fs.operations;auto result=monitor.step(now);assert(fs.operations-before<=1);return result;}
Result cycle(Monitor& monitor){now+=2;Result result=Result::Idle;for(int i=0;i<10000;++i){result=tick(monitor);if(monitor.mPhase==Monitor::Phase::Wait)break;assert(i!=9999);}assert(fs.dirs==0);return result;}
int main(){
 Monitor monitor("root",readTime);assert(cycle(monitor)==Result::BaselineReady);assert(!monitor.timestampsUnavailable());
 int operations=fs.operations;assert(!monitor.due(now) && monitor.due(now+1));assert(tick(monitor)==Result::Idle);assert(fs.operations==operations);
 assert(cycle(monitor)==Result::Working);fs.reverse=true;assert(cycle(monitor)==Result::Working);
 // Content is deliberately not read; unchanged mtime/size cannot be detected.
 fs.files["a.stas"][7000]='b';assert(cycle(monitor)==Result::Working);assert(cycle(monitor)==Result::Working);
 ++fs.modified["a.stas"];assert(cycle(monitor)==Result::Working);assert(cycle(monitor)==Result::MetadataChanged);
 // Changed timestamp without changed bytes still counts as a metadata update.
 ++fs.modified["a.stas"];assert(cycle(monitor)==Result::Working);assert(cycle(monitor)==Result::MetadataChanged);
 fs.uploading=true;fs.files["a.stas"]+="upload";assert(cycle(monitor)==Result::Idle);fs.uploading=false;
 assert(cycle(monitor)==Result::Working);assert(cycle(monitor)==Result::ListChanged);
 fs.files["new.stas"]="new";assert(cycle(monitor)==Result::Working);assert(cycle(monitor)==Result::ListChanged);
 fs.files.erase("new.stas");assert(cycle(monitor)==Result::Working);assert(cycle(monitor)==Result::ListChanged);
 for(auto flag:{&fs.failOpenDir,&fs.failEntry,&fs.failTime}){*flag=true;assert(cycle(monitor)==Result::Idle);*flag=false;assert(cycle(monitor)==Result::Working);}
 fs.files.clear();assert(cycle(monitor)==Result::Working);assert(cycle(monitor)==Result::ListChanged);
 fs.files["restored.stas"]="x";assert(cycle(monitor)==Result::Working);assert(cycle(monitor)==Result::ListChanged);
 now+=2;while(monitor.mPhase!=Monitor::Phase::Timestamp)tick(monitor);monitor.suspend();tick(monitor);assert(fs.dirs==0);assert(cycle(monitor)==Result::Working);
 {Monitor other("root",readTime);now+=2;while(other.mPhase!=Monitor::Phase::Timestamp)tick(other);}assert(fs.dirs==0);
 // An unavailable optional API still permits name/size checks without content reads.
 {Monitor noTimes("root");assert(cycle(noTimes)==Result::BaselineReady);assert(noTimes.timestampsUnavailable());
 fs.files["restored.stas"]+="size";assert(cycle(noTimes)==Result::Working);assert(cycle(noTimes)==Result::ListChanged);}
 {Monitor invalidTimes("root",readTime);fs.unknownTime=true;assert(cycle(invalidTimes)==Result::BaselineReady);assert(invalidTimes.timestampsUnavailable());fs.unknownTime=false;}
 {Monitor many("root",readTime);
 for(int i=0;i<45;i++)fs.files[std::to_string(i)]="test";
 assert(cycle(many)==Result::BaselineReady);
 ++fs.modified["restored.stas"];
 int changes=0;
 for(int i=0;i<14;i++){
    int before=fs.timestamps;
    if(cycle(many)==Result::MetadataChanged)++changes;
    assert(fs.timestamps-before<=5);
    fs.reverse=!fs.reverse;
 }
 assert(changes==1);
 many.requestRefresh();assert(cycle(many)==Result::BaselineReady && !many.manual());
 nn::fs::DirectoryEntry* list=nullptr;s64 n=0;
 assert(many.copyEntries(list,n) && n==46);
 for(int i=0;i<n;i++)assert(fs.names[i]==list[i].mName);
 delete[] list;}
 bool allow=false;{Monitor constrained("root",readTime,[](size_t,void* context){return *static_cast<bool*>(context);},&allow);
 assert(cycle(constrained)==Result::Idle);assert(!constrained.mInitialized);allow=true;assert(cycle(constrained)==Result::BaselineReady);}
}
'''
with tempfile.TemporaryDirectory(prefix='lunakit-file-monitor-') as directory:
    cpp, exe = Path(directory) / 'monitor.cpp', Path(directory) / 'monitor'
    cpp.write_text(prefix + header + source + main)
    subprocess.run(['clang++', '-std=c++20', '-g', '-fsanitize=address,undefined', '-I', str(root / 'include'), str(cpp), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
print('PASS: mtime/size-only changes, missing/invalid timestamps, name/size fallback, stable scans, failures, suspension and handle cleanup; no content I/O (ASan/UBSan).')
