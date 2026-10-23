#!/usr/bin/env python3
"""Run the production monitor with mutable files, I/O faults and per-step counters."""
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
 std::vector<std::string> names;size_t cursor=0;std::string opened;
 int dirs=0,handles=0,operations=0,reads=0;size_t maxRead=0;
 bool reverse=false,failOpenDir=false,failEntry=false,failOpen=false,failSize=false,failRead=false,uploading=false;
} fs;
namespace nn::fs {
struct Result {bool failure=false;bool IsFailure(){return failure;}};
struct DirectoryHandle{};struct FileHandle{};struct DirectoryEntry{char mName[769]{};s64 mFileSize=0;};
constexpr int OpenDirectoryMode_File=1,OpenMode_Read=1;
Result OpenDirectory(DirectoryHandle*,const char*,int){++::fs.operations;if(::fs.failOpenDir)return {true};++::fs.dirs;::fs.names.clear();for(auto& [n,b]:::fs.files)::fs.names.push_back(n);if(::fs.reverse)std::reverse(::fs.names.begin(),::fs.names.end());::fs.cursor=0;return {};}
void CloseDirectory(DirectoryHandle){++::fs.operations;--::fs.dirs;assert(::fs.dirs==0);}
Result ReadDirectory(s64* n,DirectoryEntry* entry,DirectoryHandle,s64 capacity){++::fs.operations;assert(capacity==1);if(::fs.failEntry)return {true};if(::fs.cursor==::fs.names.size()){*n=0;return {};}*n=1;auto& name=::fs.names[::fs.cursor++];std::strcpy(entry->mName,name.c_str());entry->mFileSize=::fs.files[name].size();return {};}
Result OpenFile(FileHandle*,const char* path,int){++::fs.operations;auto name=std::string(path).substr(5);if(::fs.failOpen || ::fs.uploading || !::fs.files.count(name))return {true};assert(::fs.handles==0);++::fs.handles;::fs.opened=name;return {};}
void CloseFile(FileHandle){++::fs.operations;--::fs.handles;assert(::fs.handles==0);}
Result GetFileSize(long* n,FileHandle){++::fs.operations;if(::fs.failSize)return {true};*n=::fs.files[::fs.opened].size();return {};}
Result ReadFile(FileHandle,long offset,void* buffer,size_t size){++::fs.operations;++::fs.reads;::fs.maxRead=std::max(::fs.maxRead,size);if(::fs.failRead)return {true};auto& bytes=::fs.files[::fs.opened];if(offset<0 || offset+size>bytes.size())return {true};std::memcpy(buffer,bytes.data()+offset,size);return {};}
}
'''
main = r'''
using Monitor=FileMonitor;using Result=Monitor::Result;
char buffer[4096];double now=0;
Result tick(Monitor& monitor){int before=fs.operations;auto result=monitor.step(now,buffer,sizeof(buffer));assert(fs.operations-before<=7);assert(fs.maxRead<=sizeof(buffer));assert(fs.handles==0);return result;}
Result cycle(Monitor& monitor){now+=2;Result result=Result::Idle;for(int i=0;i<10000;++i){result=tick(monitor);if(monitor.mPhase==Monitor::Phase::Wait)break;assert(i!=9999);}assert(fs.dirs==0 && fs.handles==0);return result;}
int main(){
 Monitor monitor("root");assert(cycle(monitor)==Result::BaselineReady);
 int operations=fs.operations;assert(tick(monitor)==Result::Idle);assert(fs.operations==operations);
 assert(cycle(monitor)==Result::Working);fs.reverse=true;assert(cycle(monitor)==Result::Working);
 // Same name, length and directory metadata: a binary byte change must be detected.
 fs.files["a.stas"][7000]='b';assert(cycle(monitor)==Result::Working);assert(cycle(monitor)==Result::ContentChanged);
 assert(cycle(monitor)==Result::Working);
 // Simulate FTP holding an exclusive write handle and changing a same-sized file.
 fs.uploading=true;fs.files["a.stas"][7000]='d';assert(cycle(monitor)==Result::Idle);
 fs.files["a.stas"][7000]='e';assert(cycle(monitor)==Result::Idle);
 fs.uploading=false;assert(cycle(monitor)==Result::Working);assert(cycle(monitor)==Result::ContentChanged);
 // An intermediate write is not published, and a return to the baseline cancels it.
 fs.files["a.stas"][7000]='c';assert(cycle(monitor)==Result::Working);
 fs.files["a.stas"][7000]='e';assert(cycle(monitor)==Result::Working);assert(cycle(monitor)==Result::Working);
 fs.files["new.stas"]="new";assert(cycle(monitor)==Result::Working);assert(cycle(monitor)==Result::ListChanged);
 fs.files.erase("new.stas");assert(cycle(monitor)==Result::Working);assert(cycle(monitor)==Result::ListChanged);
 fs.files["empty.stas"]="longer";assert(cycle(monitor)==Result::Working);assert(cycle(monitor)==Result::ListChanged);
 for(auto flag:{&fs.failOpenDir,&fs.failEntry,&fs.failOpen,&fs.failSize,&fs.failRead}){
  *flag=true;assert(cycle(monitor)==Result::Idle);*flag=false;assert(cycle(monitor)==Result::Working);
 }
 // Resize while a file is being read: reject the scan and retain the last baseline.
 now+=2;while(monitor.mPhase!=Monitor::Phase::Read)tick(monitor);auto name=monitor.mScan[monitor.mCount].name;
 assert(tick(monitor)==Result::Read);fs.files[name]+="tail";
 while(monitor.mPhase!=Monitor::Phase::Wait)tick(monitor);
 assert(fs.dirs==0 && fs.handles==0);assert(cycle(monitor)==Result::Working);assert(cycle(monitor)==Result::ListChanged);
 // Empty directories and deletion of all files are still detectable.
 fs.files.clear();assert(cycle(monitor)==Result::Working);assert(cycle(monitor)==Result::ListChanged);
 assert(cycle(monitor)==Result::Working);
 fs.files["restored.stas"]="x";assert(cycle(monitor)==Result::Working);assert(cycle(monitor)==Result::ListChanged);
 // OFF closes the directory and retains the baseline; read handles are already closed.
 now+=2;while(monitor.mPhase!=Monitor::Phase::Read)tick(monitor);monitor.suspend();
 assert(fs.dirs==0 && fs.handles==0);assert(cycle(monitor)==Result::Working);
 // Destruction also closes a partially scanned directory.
 {Monitor other("root");now+=2;while(other.mPhase!=Monitor::Phase::Read)tick(other);}
 assert(fs.dirs==0 && fs.handles==0);
 // Memory pressure fails closed before snapshot growth, with a later retry.
 bool allow=false;{Monitor constrained("root",[](size_t,void* context){return *static_cast<bool*>(context);},&allow);
 assert(cycle(constrained)==Result::Idle);assert(!constrained.mInitialized);allow=true;
 assert(cycle(constrained)==Result::BaselineReady);}
}
'''
prefix = prefix.replace('[n,b]:::fs.files', '[n,b] : ::fs.files')
with tempfile.TemporaryDirectory(prefix='lunakit-file-monitor-') as directory:
    cpp, exe = Path(directory) / 'monitor.cpp', Path(directory) / 'monitor'
    cpp.write_text(prefix + header + source + main)
    subprocess.run(['clang++', '-std=c++20', '-g', '-fsanitize=address,undefined', '-I', str(root / 'include'), str(cpp), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
print('PASS: binary changes, stable scans, additions/deletions, reordered/empty directories, bounded reads, all I/O faults and handle cleanup (ASan/UBSan).')
