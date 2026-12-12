#!/usr/bin/env python3
"""Exercise the actual free-camera draw hook with camera/projection doubles."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = (root / 'src/devgui/windows/WindowFreecam.cpp').read_text()


def method(signature):
    start = source.index(signature)
    brace = source.index('{', start)
    end, depth = brace + 1, 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]


program = r'''
#include <cassert>
#include <cmath>
using f32=float;
namespace sead {
struct Vector2f {float x=0,y=0;static const Vector2f zero;};const Vector2f Vector2f::zero{};
struct Vector3f {float x=0,y=0,z=0;static const Vector3f ey;
 Vector3f operator+(Vector3f b)const{return{x+b.x,y+b.y,z+b.z};}
 Vector3f operator-(Vector3f b)const{return{x-b.x,y-b.y,z-b.z};}
 Vector3f operator*(float s)const{return{x*s,y*s,z*s};}};
const Vector3f Vector3f::ey{0,1,0};
struct Mathf {static float deg2rad(float d){return d*3.14159265358979323846f/180;}};
}
namespace al {
struct Projection {float near=1,far=2,fov=3,aspect=4,offsetX=5,offsetY=6;int matrix=7;
 void copyFrom(const Projection& p){*this=p;}
 void setProj(float n,float f,float v,float a){near=n;far=f;fov=v;aspect=a;}
 void setOffset(sead::Vector2f v){offsetX=v.x;offsetY=v.y;}void calcMtx(){matrix=42;}};
struct Camera {sead::Vector3f mPos,mAt,mUp;int updates=0;void updateViewMatrix(){++updates;}};
struct CameraPoseUpdater {Camera mLookAtCamera;Projection* mProjection=nullptr;float mAspect=1;};
struct Director {CameraPoseUpdater* updater;CameraPoseUpdater* getPoseUpdater(int){return updater;}};
struct Scene {bool mIsAlive=true;Director* director;Director* getCameraDirector()const{return director;}};
void rotateVectorDegreeX(sead::Vector3f*,float){}void rotateVectorDegreeY(sead::Vector3f*,float){}
}
struct Sequence {bool mIsAlive=true;al::Scene* mCurrentScene=nullptr;};
struct GameSystem {Sequence* mSequence=nullptr;};GameSystem* currentSystem=nullptr;
namespace GameSystemFunction {GameSystem* getGameSystem(){return currentSystem;}}
struct WindowFreecam {enum class Mode {FirstPerson,OrbitPlayer};bool mEnabled=false;Mode mMode=Mode::FirstPerson;
 sead::Vector3f mPosition,mOrigPos,mOrigAt,mOrigUp;sead::Vector2f mRotation;float mZoom=10,mNearClip=11,mFarClip=12,mFovyDegree=45;
 al::Projection mOrigProj;};
WindowFreecam cam;
struct DevGuiManager {static DevGuiManager* instance(){static DevGuiManager d;return &d;}
 template<class T>T* getWindow(const char*){return static_cast<T*>(&cam);}};
int draws=0;al::Camera observedCamera;al::Projection observedProjection;bool capture=false;
void orig(GameSystem*){++draws;if(capture){auto* p=currentSystem->mSequence->mCurrentScene->director->updater;
 observedCamera=p->mLookAtCamera;observedProjection=*p->mProjection;}}
#define HkTrampoline auto
#define TrampolineStatic() int
'''
program += method('static const al::Scene* getScene(') + '\n'
program += method('template <class Draw>') + '\n'
program += method('void drawWithFreecam130(') + '\n'
program += method('HkTrampoline drawMainHook =') + ';\n'
program += r'''
bool eq(sead::Vector3f a,sead::Vector3f b){return a.x==b.x && a.y==b.y && a.z==b.z;}
int main(){
 al::Projection projection;al::CameraPoseUpdater pose;pose.mProjection=&projection;pose.mAspect=1.5;
 pose.mLookAtCamera.mPos={1,2,3};pose.mLookAtCamera.mAt={4,5,6};pose.mLookAtCamera.mUp={0,1,0};
 al::Director director{&pose};al::Scene scene{true,&director};Sequence seq{true,&scene};GameSystem system{&seq};currentSystem=&system;
 auto original=pose.mLookAtCamera;auto originalProjection=projection;
 cam.mPosition={100,200,300};capture=true;cam.mEnabled=false;drawMainHook(0,&system);
 assert(draws==1 && eq(observedCamera.mPos,original.mPos));
 cam.mEnabled=true;drawMainHook(0,&system);
 assert(draws==2 && eq(observedCamera.mPos,cam.mPosition));
 assert(eq(observedCamera.mAt,{100,200,301}) && observedProjection.near==11 && observedProjection.far==12);
 assert(eq(pose.mLookAtCamera.mPos,original.mPos) && eq(pose.mLookAtCamera.mAt,original.mAt) && eq(pose.mLookAtCamera.mUp,original.mUp));
 assert(projection.near==originalProjection.near && projection.far==originalProjection.far && projection.fov==originalProjection.fov);
 assert(projection.aspect==originalProjection.aspect && projection.offsetX==originalProjection.offsetX && projection.offsetY==originalProjection.offsetY && projection.matrix==originalProjection.matrix);
 cam.mMode=WindowFreecam::Mode::OrbitPlayer;drawMainHook(0,&system);
 assert(draws==3 && eq(observedCamera.mPos,{100,200,290}) && eq(pose.mLookAtCamera.mPos,original.mPos));
 drawWithFreecam130(&system,orig);
 assert(draws==4 && eq(observedCamera.mPos,{100,200,290}) && eq(pose.mLookAtCamera.mPos,original.mPos));
 assert(projection.matrix==originalProjection.matrix && projection.fov==originalProjection.fov);
 seq.mCurrentScene=nullptr;capture=false;drawMainHook(0,&system);assert(draws==5);
}
'''

with tempfile.TemporaryDirectory(prefix='lunakit-freecam-') as directory:
    cpp, exe = Path(directory) / 'test.cpp', Path(directory) / 'test'
    cpp.write_text(program)
    subprocess.run(['clang++', '-include', str(root / 'include/FrameProfile.h'), '-std=c++20', '-g', '-fsanitize=address,undefined', str(cpp), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
print('PASS: freecam draw-only replacement/restoration, normal draw, orbit and absent-scene fallback (ASan/UBSan)')
