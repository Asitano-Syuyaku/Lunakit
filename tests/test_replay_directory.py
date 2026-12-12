#!/usr/bin/env python3
"""Verify production replay refresh preserves selections and survives I/O failures."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = (root / 'src/ghost/GhostManager.cpp').read_text()
body = source[source.index('bool GhostManager::updateDir()'):source.index('\nhk::Result GhostManager::write()')]
program = r'''
#include <cassert>
#include <cstdint>
#include <cstring>
#include <limits>
#include <string>
#include <vector>
using s64=int64_t;using u64=uint64_t;
#define REPLAY_SAVEPATH "mock"
struct Mock{std::vector<std::string> names{"A","B"};int opens=0,closes=0;bool openFail=false,countFail=false,readFail=false;size_t max=65536;}mock;
namespace sead{struct Heap{size_t getMaxAllocatableSize(int){return mock.max;}};struct ScopedCurrentHeapSetter{ScopedCurrentHeapSetter(Heap*){}};}
struct DevGuiManager{static DevGuiManager* instance(){static DevGuiManager d;return &d;}sead::Heap* getHeap(){static sead::Heap h;return &h;}};
namespace nn::fs{
struct Result{bool fail=false;bool IsFailure(){return fail;}};struct DirectoryHandle{};struct DirectoryEntry{char mName[32]{};};constexpr int OpenDirectoryMode_File=1;
Result OpenDirectory(DirectoryHandle*,const char*,int){if(mock.openFail)return {true};++mock.opens;return {};}
Result GetDirectoryEntryCount(s64* count,DirectoryHandle){*count=mock.names.size();return {mock.countFail};}
Result ReadDirectory(s64* count,DirectoryEntry* entries,DirectoryHandle,s64 capacity){assert(capacity==mock.names.size());for(int i=0;i<capacity;++i)std::strcpy(entries[i].mName,mock.names[i].c_str());return {mock.readFail};}
void CloseDirectory(DirectoryHandle){++mock.closes;}
}
struct GhostManager{nn::fs::DirectoryEntry* mEntries=nullptr;bool* mActiveReplays=nullptr;s64 mEntryCount=0;bool updateDir();bool adoptDirectory(nn::fs::DirectoryEntry* entries, s64 entryCount);~GhostManager(){delete[] mEntries;delete[] mActiveReplays;}};
''' + body + r'''
int main(){GhostManager manager;assert(manager.updateDir());manager.mActiveReplays[1]=true;
 for(int i=0;i<1000;++i){assert(manager.updateDir());assert(!manager.mActiveReplays[0] && manager.mActiveReplays[1]);}
 mock.names={"B","C","A"};assert(manager.updateDir());assert(manager.mActiveReplays[0] && !manager.mActiveReplays[1] && !manager.mActiveReplays[2]);
 auto* entries=manager.mEntries;auto* active=manager.mActiveReplays;
 for(auto flag:{&mock.openFail,&mock.countFail,&mock.readFail}){*flag=true;assert(!manager.updateDir());assert(entries==manager.mEntries && active==manager.mActiveReplays);*flag=false;}
 mock.max=1;assert(!manager.updateDir());assert(entries==manager.mEntries && active==manager.mActiveReplays);mock.max=65536;
 mock.names={"C","A"};assert(manager.updateDir());assert(!manager.mActiveReplays[0] && !manager.mActiveReplays[1]);
 mock.names.clear();assert(manager.updateDir());assert(!manager.mEntries && !manager.mActiveReplays && manager.mEntryCount==0);
 assert(mock.opens==mock.closes);
}
'''
with tempfile.TemporaryDirectory(prefix='lunakit-replay-directory-') as directory:
    cpp, exe = Path(directory) / 'directory.cpp', Path(directory) / 'directory'
    cpp.write_text(program)
    subprocess.run(['clang++', '-std=c++20', '-g', '-fsanitize=address,undefined', str(cpp), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
print('PASS: replay selection preservation, reordering, additions/deletions, 1000 refreshes, failed refresh rollback and handle cleanup (ASan/UBSan).')
