#!/usr/bin/env python3
"""Verify optional timestamp SDK calls never require a missing export or content I/O."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
header = '\n'.join(line for line in (root / 'include/helpers/FileTimestamp.h').read_text().splitlines() if not line.startswith('#'))
program = r'''
#include <cassert>
#include <cstdint>
struct FileMonitor{enum class TimeResult{Known,Unavailable,Failed};};
namespace nn::fs{
struct FileTimeStamp{uint64_t mTime1=0,mTime2=0,mTime3=0;bool unkBool=false;};
struct Result{bool failure=false;bool IsFailure(){return failure;}};
Result GetFileTimeStampForDebug(FileTimeStamp*,const char*);
}
''' + header + r'''
int calls=0,mode=0;
nn::fs::Result timestamp(nn::fs::FileTimeStamp* value,const char*){++calls;value->mTime1=11;value->mTime2=22;value->mTime3=33;value->unkBool=mode!=1;return {mode==2};}
int main(){using R=FileMonitor::TimeResult;uint64_t modified=77;
 assert(FileTimestamp::readWith(nullptr,"path",modified)==R::Unavailable && modified==77 && calls==0);
 assert(FileTimestamp::readWith(timestamp,"path",modified)==R::Known && modified==22 && calls==1);
 modified=77;mode=1;assert(FileTimestamp::readWith(timestamp,"path",modified)==R::Unavailable && modified==77);
 mode=2;assert(FileTimestamp::readWith(timestamp,"path",modified)==R::Failed && modified==77);
}
'''
with tempfile.TemporaryDirectory(prefix='lunakit-timestamp-') as directory:
    cpp, exe = Path(directory) / 'time.cpp', Path(directory) / 'time'
    cpp.write_text(program)
    subprocess.run(['clang++', '-std=c++20', '-g', '-fsanitize=address,undefined', str(cpp), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
print('PASS: absent timestamp function, modified-field selection, invalid timestamps and SDK errors (ASan/UBSan).')
