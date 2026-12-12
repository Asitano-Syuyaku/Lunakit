#!/usr/bin/env python3
"""Check actual directory refresh ownership, handle cleanup and .stas filtering with filesystem doubles."""
from pathlib import Path
import subprocess
import tempfile
root=Path(__file__).resolve().parents[1]
text=(root/'src/smo-tas/STAS.cpp').read_text();start=text.index('bool STAS::updateDir()');end=text.index('\nhk::Result STAS::tryStartScript()',start)
body=text[start:end]
program=r'''
#include <cassert>
#include <cctype>
#include <cstring>
#include <cstddef>
#include <cstdint>
#include <limits>
using s64=int64_t;using u64=uint64_t;
#define TAS_SCRIPTPATH "mock"
struct Mock {int opened=0,closed=0;bool openFail=false,countFail=false,readFail=false;s64 count=2;size_t max=4096;} mock;
namespace sead {struct Heap {size_t getMaxAllocatableSize(int){return mock.max;}};struct ScopedCurrentHeapSetter {ScopedCurrentHeapSetter(Heap*){}};}
struct DevGuiManager {static DevGuiManager* instance(){static DevGuiManager d;return &d;}sead::Heap* getHeap(){static sead::Heap h;return &h;}};
namespace nn::fs {
struct Result {bool fail;bool IsFailure(){return fail;}};struct DirectoryEntry{char mName[32]{};};struct DirectoryHandle{};
constexpr int OpenDirectoryMode_File=1;
Result OpenDirectory(DirectoryHandle*,const char*,int){if(!mock.openFail)++mock.opened;return {mock.openFail};}
Result GetDirectoryEntryCount(s64* n,DirectoryHandle){*n=mock.count;return {mock.countFail};}
Result ReadDirectory(s64*,DirectoryEntry* p,DirectoryHandle,s64 n){assert(n>0 && p);const char* names[]={"run.stas","run.tsv","Big.STAS","stas"};for(s64 i=0;i<n;++i)std::strcpy(p[i].mName,names[i%4]);return {mock.readFail};}
void CloseDirectory(DirectoryHandle){++mock.closed;}
}
struct STAS {nn::fs::DirectoryEntry* mEntries=nullptr;s64 mEntryCount=0;bool updateDir();bool adoptDirectory(nn::fs::DirectoryEntry* entryBuffer, s64 entryCount);~STAS(){delete[] mEntries;}};
'''+body+r'''
int main(){STAS s;
 for(int i=0;i<1000;++i)s.updateDir();assert(mock.opened==1000 && mock.closed==1000 && s.mEntryCount==1 && !std::strcmp(s.mEntries[0].mName,"run.stas"));
 mock.count=4;s.updateDir();assert(s.mEntryCount==2 && !std::strcmp(s.mEntries[1].mName,"Big.STAS"));mock.count=2;
 auto* old=s.mEntries;
 mock.countFail=true;s.updateDir();assert(s.mEntries==old);mock.countFail=false;
 mock.readFail=true;s.updateDir();assert(s.mEntries==old);mock.readFail=false;
 mock.count=-1;s.updateDir();assert(s.mEntries==old);
 mock.count=INT64_MAX;s.updateDir();assert(s.mEntries==old);
 mock.count=2;mock.max=1;s.updateDir();assert(s.mEntries==old);mock.max=4096;
 mock.count=0;s.updateDir();assert(s.mEntries==nullptr && s.mEntryCount==0);
 mock.openFail=true;s.updateDir();assert(mock.opened==mock.closed);
}
'''
with tempfile.TemporaryDirectory(prefix='lunakit-directory-test-') as d:
    cpp=Path(d)/'directory.cpp';exe=Path(d)/'directory';cpp.write_text(program)
    subprocess.run(['clang++','-std=c++20','-g','-fsanitize=address,undefined',str(cpp),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
print('PASS: actual directory refresh: .stas-only listing, 1000 refreshes, all handle cleanup paths, invalid counts, memory pressure, empty directory (ASan/UBSan).')
