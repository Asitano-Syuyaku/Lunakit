#!/usr/bin/env python3
"""Exercise production queue/constructors with renderer doubles and work counters."""
from pathlib import Path
import argparse
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--ref', help='Read production sources at a Git revision instead')
parser.add_argument('--baseline', action='store_true', help='Measure the original queue implementation')
args = parser.parse_args()


def read(path):
    text = subprocess.check_output(['git', 'show', f'{args.ref}:{path}'], cwd=root, text=True) if args.ref else (root / path).read_text()
    return '\n'.join(line for line in text.splitlines() if not line.startswith(('#include', '#pragma once')))


prefix = r'''
#include <cassert>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <utility>
#include <vector>
using u32=uint32_t;
static int allocations=0;static size_t shifts=0;static std::vector<int> rendered;
namespace sead {
struct Heap{};struct ScopedCurrentHeapSetter{ScopedCurrentHeapSetter(Heap*){}};
struct Vector3f{float x=0,y=0,z=0;};struct Color4f{float r=0,g=0,b=0,a=0;};
struct Matrix34f{static const Matrix34f ident;};const Matrix34f Matrix34f::ident{};
struct LookAtCamera{};struct Projection{};
template<class T>struct PtrArray{std::vector<T*> entries;int max=0;
 void tryAllocBuffer(int n,Heap*){max=n;entries.reserve(n);}bool isEmpty(){return entries.empty();}bool isFull() const {return size()>=max;}int size() const {return entries.size();}
 bool pushBack(T* p){if(isFull())return false;entries.push_back(p);return true;}T* operator[](int i){return entries[i];}T* at(int i){return entries.at(i);}
 T* popFront(){T* p=entries.front();shifts+=entries.size()-1;entries.erase(entries.begin());return p;}void clear(){entries.clear();}
};
struct PrimitiveRenderer {int begins=0,ends=0;struct Drawer{void setDrawContext(void*){}}mDrawer;
 static PrimitiveRenderer* instance(){static PrimitiveRenderer r;return &r;}
 void setCamera(const LookAtCamera&){}void setProjection(const Projection&){}void setModelMatrix(const Matrix34f&){}void begin(){++begins;}void end(){++ends;}
};
}
void* operator new(size_t n,sead::Heap*){++allocations;return ::operator new(n);}
namespace agl{struct DrawContext{};}
namespace al{struct Triangle{};struct LiveActor{};struct HitSensor{};struct HitSensorKeeper{};struct Rail{};struct BezierCurve{};struct Nerve{virtual ~Nerve()=default;};struct Sequence{};struct Scene{};
const Nerve* getCurrentNerve(Sequence*){static Nerve n;return &n;}const sead::LookAtCamera& getLookAtCamera(Scene*,int){static sead::LookAtCamera c;return c;}
const sead::Projection& getProjectionSead(Scene*,int){static sead::Projection p;return p;}}
struct HakoniwaSequence:al::Sequence{struct Info{agl::DrawContext* drawContext=nullptr;}info;Info* getDrawInfo(){return &info;}};
bool hasSequence=true,hasScene=true;HakoniwaSequence* tryGetHakoniwaSequence(){static HakoniwaSequence s;return hasSequence?&s:nullptr;}
al::Scene* tryGetScene(HakoniwaSequence*){static al::Scene s;return hasScene?&s:nullptr;}bool isInScene(al::Scene* s){return s!=nullptr;}
'''
prefix += r'''
namespace compat {
bool newer=false;
int checks=0;
bool isV130(){++checks;return newer;}
struct {unsigned PrimitiveRenderer_sInstance=0x14ae7f8;} layout130;
namespace v130 {
using R=sead::PrimitiveRenderer;
using DeviceMatrix=void(*)();
namespace game {
template<class T>T bind(unsigned offset){
 if constexpr(std::is_same_v<T,R**>){
  assert(offset==0x14ae7f8);
  static R* r=R::instance();
  return &r;
 }else{assert(offset==0x967d30);return nullptr;}
}
}
void tryAllocBuffer(auto* a,int n,sead::Heap* h,int align){assert(align==8);a->tryAllocBuffer(n,h);}
void setDrawContext(R::Drawer* d,void* ctx){d->setDrawContext(ctx);}
void setCamera(R* r,const sead::LookAtCamera& c){r->setCamera(c);}
void setProjection(R* r,const sead::Projection& p,DeviceMatrix){r->setProjection(p);}
void setModelMatrix(R* r,const sead::Matrix34f& m){r->setModelMatrix(m);}
void begin(R* r){r->begin();}
void end(R* r){r->end();}
}
}
'''
types = read('include/primitives/PrimitiveTypes.h')
queue = read('include/primitives/PrimitiveQueue.h').replace('private:', 'public:')
source = read('src/primitives/PrimitiveQueue.cpp')
classes = ['Point', 'Line', 'Axis', 'Box', 'Area', 'Triangle', 'HitSensor', 'BezierCurve', 'Rail']
if not args.baseline:
    classes.append('HitSensorKeeper')
renderers = '\n'.join(f'void PrimitiveType{name}::render() {{ assert(!compat::newer);rendered.push_back(getType()); }}' for name in classes)
if 'render130' in types:
    renderers += '\n'.join(f'void PrimitiveType{name}::render130(sead::PrimitiveRenderer* r) {{ assert(compat::newer && r==sead::PrimitiveRenderer::instance());rendered.push_back(getType()); }}' for name in classes)
main = r'''
int main(int argc,char**){
 compat::newer=argc>1;
 sead::Heap heap;PrimitiveQueue queue(&heap);sead::Vector3f pos;sead::Color4f color;
 queue.pushPoint(pos,2,color);queue.pushLine(pos,pos,color);queue.pushLine(pos,pos,color,3);queue.pushLine(pos,pos,color,4,5);
 queue.pushAxis(pos,1);queue.pushBox(pos,6,color,color);queue.pushArea("Area",color,color);queue.pushTriangle({},color);
 SENSOR_PUSHES
 queue.pushBezierCurve(nullptr,8,color);queue.pushRail(nullptr,8,color);
 assert(queue.mRenderQueue.size()==EXPECTED_COUNT);
 auto* line=static_cast<PrimitiveTypeLine*>(queue.mRenderQueue[2]);assert(line->mPointsSize[0]==3 && line->mPointsSize[1]==3);
 line=static_cast<PrimitiveTypeLine*>(queue.mRenderQueue[3]);assert(line->mPointsSize[0]==4 && line->mPointsSize[1]==5);
 auto* box=static_cast<PrimitiveTypeBox*>(queue.mRenderQueue[5]);assert(box->mSize.x==6 && box->mSize.y==6 && box->mSize.z==6);
 SENSOR_ASSERTIONS
 queue.render();assert((rendered==std::vector<int>{EXPECTED_TYPES}));assert(queue.mRenderQueue.isEmpty());
 rendered.clear();shifts=0;allocations=0;
 for(int i=0;i<1024;++i)queue.pushPoint(pos,2,color);
 for(int i=0;i<128;++i)queue.pushPoint(pos,2,color);
 assert(queue.mRenderQueue.size()==1024);int fullAllocations=allocations;
 queue.render();assert(rendered.size()==1024);assert(queue.mRenderQueue.isEmpty());
 assert(sead::PrimitiveRenderer::instance()->begins==EXPECTED_BEGINS && sead::PrimitiveRenderer::instance()->ends==EXPECTED_BEGINS);
 std::cout<<"full queue: allocations="<<fullAllocations<<", pointer shifts="<<shifts<<std::endl;
 EXPECT_WORK
 queue.pushPoint(pos,2,color);hasSequence=false;queue.render();assert(queue.mRenderQueue.isEmpty());hasSequence=true;
 queue.pushAxis(pos,2);hasScene=false;queue.render();assert(queue.mRenderQueue.isEmpty());hasScene=true;
 queue.pushPoint(pos,2,color);queue.render();assert(queue.mRenderQueue.isEmpty());
 CHECK_VERSION
}
'''.replace('EXPECT_WORK', 'assert(fullAllocations==1152 && shifts==523776);' if args.baseline else 'assert(fullAllocations==1024 && shifts==0);')
if args.baseline:
    main = main.replace('SENSOR_PUSHES', 'queue.pushHitSensor(nullptr,HitSensorType_ALL,0.5);queue.pushHitSensor(nullptr,HitSensorType_ALL,0.5,9);')
    main = main.replace('SENSOR_ASSERTIONS', 'assert(static_cast<PrimitiveTypeHitSensor*>(queue.mRenderQueue[8])->mSensorIdx==-1);assert(static_cast<PrimitiveTypeHitSensor*>(queue.mRenderQueue[9])->mSensorIdx==9);')
    main = main.replace('EXPECTED_COUNT', '12').replace('EXPECTED_TYPES', '0,1,1,1,2,3,3,4,5,5,6,7').replace('EXPECTED_BEGINS', '1036')
else:
    main = main.replace('SENSOR_PUSHES', 'queue.pushHitSensor(nullptr,0.5);queue.pushHitSensorKeeper(nullptr,HitSensorType_ALL,0.5);queue.pushHitSensorKeeper(nullptr,HitSensorType_ALL,0.5,9);')
    main = main.replace('SENSOR_ASSERTIONS', 'assert(static_cast<PrimitiveTypeHitSensorKeeper*>(queue.mRenderQueue[9])->mSensorIdx==-1);assert(static_cast<PrimitiveTypeHitSensorKeeper*>(queue.mRenderQueue[10])->mSensorIdx==9);')
    main = main.replace('EXPECTED_COUNT', '13').replace('EXPECTED_TYPES', '0,1,1,1,2,3,3,4,5,6,6,7,8').replace('EXPECTED_BEGINS', '1037')
with tempfile.TemporaryDirectory(prefix='lunakit-queue-test-') as directory:
    cpp, exe = Path(directory) / 'queue.cpp', Path(directory) / 'queue'
    if 'render130' in types:
        main = main.replace('CHECK_VERSION', 'assert(compat::checks==1);')
    else:
        main = main.replace('CHECK_VERSION', '')
    cpp.write_text(prefix + types + queue + renderers + source + main)
    subprocess.run(['clang++', '-include', str(root / 'include/FrameProfile.h'), '-std=c++20', '-g', '-fsanitize=address,undefined', str(cpp), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
    if 'render130' in types:
        subprocess.run([str(exe), '130'], check=True)
print('PASS: enqueue variants, FIFO, capacity, skipped frames, reuse and sanitizers')
