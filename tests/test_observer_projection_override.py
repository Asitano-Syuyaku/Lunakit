#!/usr/bin/env python3
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = (root/'src/main.cpp').read_text().split('namespace {\nalignas(al::Projection)',1)[1].split('\nstatic void logTestBCamera',1)[0]
program = r'''
#include <atomic>
#include <new>
#include <cassert>
#include <cmath>
namespace al {
struct Projection {
 float mNear=2,mFar=900,mAspect=1.5f,mOffset=.25f,fovy=1;
 void copyFrom(const Projection& p){*this=p;}
 void setProj(float n,float f,float v,float a){mNear=n;mFar=f;fovy=v;mAspect=a;mOffset=0;}
 void setOffset(float offset){mOffset=offset;}
 void calcMtx(){}
};
}
namespace { alignas(al::Projection)
''' + source + r'''
int main() {
 al::Projection original;
 { ObserverProjectionOverride neutral(original,-1); assert(neutral.ready() && original.fovy==1); }
 { ObserverProjectionOverride active(original,90); assert(active.ready());
   assert(std::fabs(original.fovy-1.5707963f)<.00001 && original.mOffset==.25f);
   ObserverProjectionOverride nested(original,45); assert(!nested.ready());
 }
 assert(original.fovy==1 && original.mNear==2 && original.mFar==900 && original.mOffset==.25f);
 { ObserverProjectionOverride again(original,45); assert(again.ready()); }
 assert(original.fovy==1);
}
'''
with tempfile.TemporaryDirectory() as directory:
    path=Path(directory)
    (path/'test.cpp').write_text(program)
    subprocess.run(['clang++','-std=c++20','-fsanitize=address,undefined',str(path/'test.cpp'),'-o',str(path/'test')],check=True)
    subprocess.run([str(path/'test')],check=True)
print('PASS: projection override restores state and rejects nested overrides')
