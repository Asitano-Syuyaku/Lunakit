#!/usr/bin/env python3
import pathlib
import subprocess
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[1]

class ObserverFollowTest(unittest.TestCase):
    def test_follow(self):
        source = r'''
#include "camera/ObserverFollow.h"
#include <cassert>
#include <cmath>
using namespace ObserverFollow;
int main() {
 State s;
 assert(targetHeight(100,false,0)==200 && targetHeight(100,true,45)==155 && targetHeight(100,true,5)==130);
 assert(!initialize(s,{0,0,0},{0,0,0}));
 assert(initialize(s,{0,100,1000},{0,100,0}));
 Pose p=desired(s,{100,0,200},{},1);
 assert(std::fabs(p.at.x-100)<.01 && std::fabs(p.eye.z-1200)<.01);
 auto hit=resolve(s,p,true,400); assert(std::fabs(length({hit.eye.x-hit.at.x,hit.eye.y-hit.at.y,hit.eye.z-hit.at.z})-370)<.01);
 auto away=resolve(s,p,false,0); assert(std::fabs(s.actualDistance-(370+630*.15))<.01);
 auto near=resolve(s,p,true,2); assert(std::fabs(s.actualDistance-10)<.01);
 assert(std::fabs(length({near.eye.x-near.at.x,near.eye.y-near.at.y,near.eye.z-near.at.z})-10)<.01);
 auto before=s.yaw; desired(s,{},{1,0,false,false,false},2); assert(std::fabs(s.yaw-before+2*pi/60)<.0001);
 for(int i=0;i<200;i++) desired(s,{},{0,1,false,true,false},1);
 assert(std::fabs(s.pitch-70*pi/180)<.0001 && s.distance==2500);
 for(int i=0;i<400;i++) desired(s,{},{0,-1,true,false,false},1);
 assert(std::fabs(s.pitch+30*pi/180)<.0001 && s.distance==150);
 reset(s); assert(!s.initialized);
 assert(initialize(s,{0,100,500},{0,100,0})); assert(std::fabs(s.distance-500)<.01);
 ReadyGate gate; auto saved=s;
 for(int i=0;i<9;i++) assert(!gate.update(true));
 assert(gate.update(true)); assert(!gate.update(false));
 assert(s.initialized && s.yaw==saved.yaw && s.pitch==saved.pitch && s.distance==saved.distance);
 for(int i=0;i<9;i++) assert(!gate.update(true));
 assert(gate.update(true));
}
'''
        with tempfile.TemporaryDirectory() as directory:
            path = pathlib.Path(directory)
            (path / 'test.cpp').write_text(source)
            subprocess.run(['c++', '-std=c++17', '-I', str(ROOT / 'include'), str(path / 'test.cpp'), '-o', str(path / 'test')], check=True)
            subprocess.run([str(path / 'test')], check=True)

if __name__ == '__main__':
    unittest.main()
