#!/usr/bin/env python3
"""Compare the streaming digest to hashlib for padding boundaries and binary data."""
import hashlib
from pathlib import Path
import random
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory(prefix='lunakit-sha256-') as directory:
    cpp, exe = Path(directory) / 'sha.cpp', Path(directory) / 'sha'
    cpp.write_text(r'''
#include "helpers/Sha256.h"
#include <fstream>
#include <cstdio>
#include <cstdlib>
int main(int argc,char** argv){
 std::ifstream file(argv[1],std::ios::binary);Sha256 hash;char buffer[4096];
 const auto chunk=std::strtoul(argv[2],nullptr,10);
 while(file){file.read(buffer,chunk);hash.update(buffer,file.gcount());}
 for(auto b:hash.finish())std::printf("%02x",b);
}
''')
    subprocess.run(['clang++', '-std=c++20', '-fsanitize=address,undefined', '-I', str(root / 'include'), str(cpp), '-o', str(exe)], check=True)
    rng = random.Random(7)
    for size in [0, 1, 3, 55, 56, 57, 63, 64, 65, 127, 128, 4095, 4096, 4097, 1000000]:
        data = rng.randbytes(size)
        path = Path(directory) / 'data'
        path.write_bytes(data)
        expected = hashlib.sha256(data).hexdigest()
        for chunk in [1, 63, 64, 4096]:
            assert subprocess.check_output([str(exe), str(path), str(chunk)], text=True) == expected
print('PASS: SHA-256 matches hashlib across binary data, block/padding boundaries and chunk sizes (ASan/UBSan).')
