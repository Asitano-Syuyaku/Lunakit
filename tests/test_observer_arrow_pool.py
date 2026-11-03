#!/usr/bin/env python3
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = r'''
#include "camera/ObserverArrowPool.h"
#include <cassert>
#include <cstring>
int main() {
 unsigned char holder[32]{};
 unsigned count=1, capacity=512;
 std::uintptr_t base=0x100000, table=base+0x14000, freeHead=base+0xa0, result=0;
 std::memcpy(holder,&count,4); std::memcpy(holder+4,&capacity,4);
 std::memcpy(holder+8,&table,8); std::memcpy(holder+16,&freeHead,8); std::memcpy(holder+24,&base,8);
 assert(observerArrowPool(holder,result) && result==base);
 freeHead=0; std::memcpy(holder+16,&freeHead,8); assert(observerArrowPool(holder,result));
 table++; std::memcpy(holder+8,&table,8); assert(!observerArrowPool(holder,result));
}
'''
with tempfile.TemporaryDirectory() as directory:
    path = Path(directory)
    (path/'test.cpp').write_text(source)
    subprocess.run(['c++','-std=c++17','-I',str(root/'include'),str(path/'test.cpp'),'-o',str(path/'test')],check=True)
    subprocess.run([str(path/'test')],check=True)
print('PASS: pool base remains valid when free-list head changes or is empty')
