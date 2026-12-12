#!/usr/bin/env python3
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = r'''
#include "camera/ObserverArrowPool.h"
#include <cassert>
#include <cstring>
template<std::size_t N>
void checkRestore() {
 unsigned char saved[N]{}, buffer[N+1]{};
 auto* live=buffer+1; // unaligned, with no readable padding after the final word
 for (std::size_t i=0;i<N;++i) live[i]=saved[i]=static_cast<unsigned char>(i*17);
 assert(observerScratchMatches(live,saved));
 for (std::size_t i=0;i<64;++i) {
   live[i]^=0x80;
   live[N-64+i]^=0x80; // repeated differences must not cancel
   assert(!observerScratchMatches(live,saved));
   live[i]^=0x80;
   assert(!observerScratchMatches(live,saved));
   live[N-64+i]^=0x80;
 }
 live[N/2]++;
 assert(!observerScratchMatches(live,saved));
}
int main() {
 checkRestore<0x15000>();
 checkRestore<0x3018>();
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
    subprocess.run(['clang++','-std=c++17','-O2','-fsanitize=address,undefined','-I',str(root/'include'),str(path/'test.cpp'),'-o',str(path/'test')],check=True)
    subprocess.run([str(path/'test')],check=True)
print('PASS: pool base remains valid when free-list head changes or is empty')
