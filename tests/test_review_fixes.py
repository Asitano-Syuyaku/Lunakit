#!/usr/bin/env python3
"""Exercise the reviewed control paths and the built collision wrapper."""
import os
from pathlib import Path
import re
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]


def method(text, name):
    start = text.index(name)
    brace = text.index('{', start)
    end, depth = brace + 1, 1
    while depth:
        depth += (text[end] == '{') - (text[end] == '}')
        end += 1
    return text[start:end]


def check(name, program):
    with tempfile.TemporaryDirectory(prefix='lunakit-review-') as directory:
        cpp, exe = Path(directory) / 'test.cpp', Path(directory) / 'test'
        cpp.write_text(program)
        subprocess.run(['clang++', '-std=c++20', '-g', '-fsanitize=address,undefined', str(cpp), '-o', str(exe)], check=True)
        subprocess.run([str(exe)], check=True)
    print('PASS:', name)


pause = (ROOT / 'src/devgui/windows/WindowStagePause.cpp').read_text()
check('pause/advance success, failure and retry keep flags consistent', r'''
#include <cassert>
struct WindowStagePause {
 bool mIsStagePaused=false,mIsPausing=false,mIsAdvanceFrame=false,ok=true;
 int pauses=0,resumes=0;
 bool tryPauseScene(){++pauses;return ok;}bool tryUnpauseScene(){++resumes;return ok;}
 void tryTogglePause();bool tryAdvanceFrame();
};
''' + method(pause, 'void WindowStagePause::tryTogglePause()') + method(pause, 'bool WindowStagePause::tryAdvanceFrame()') + r'''
int main(){
 WindowStagePause p;p.ok=false;p.tryTogglePause();assert(!p.mIsStagePaused && !p.mIsPausing);
 p.ok=true;p.tryTogglePause();assert(p.mIsStagePaused && p.mIsPausing);
 p.ok=false;p.tryTogglePause();assert(p.mIsStagePaused && p.mIsPausing);
 p.mIsAdvanceFrame=true;assert(!p.tryAdvanceFrame());assert(p.mIsStagePaused && p.mIsAdvanceFrame);
 p.ok=true;assert(p.tryAdvanceFrame());assert(!p.mIsStagePaused && p.mIsAdvanceFrame);
 p.ok=false;assert(!p.tryAdvanceFrame());assert(!p.mIsStagePaused && p.mIsAdvanceFrame);
 p.ok=true;assert(p.tryAdvanceFrame());assert(p.mIsStagePaused && !p.mIsAdvanceFrame);
 p.tryTogglePause();assert(!p.mIsStagePaused && !p.mIsPausing);
}
''')

freecam = (ROOT / 'src/devgui/windows/WindowFreecam.cpp').read_text()
reset = method(freecam, 'if (ImGui::Button("Reset to Active Camera"))').replace('if (ImGui::Button("Reset to Active Camera"))', 'if (true)', 1)
check('camera reset without a scene preserves settings; live and backup reset work', r'''
#include <cassert>
#include <cmath>
struct Vec {float x=0,y=0,z=0;Vec operator-(const Vec& v)const{return {x-v.x,y-v.y,z-v.z};}};
namespace sead {using Vector3f=Vec;struct Mathf {static float rad2deg(float f){return f*180/3.14159265f;}static float atan2(float a,float b){return std::atan2(a,b);}static float asin(float f){return std::asin(f);}};}
namespace al {struct Projection {float near=25,far=500,fov=1;float getNear(){return near;}float getFar(){return far;}float getFovy(){return fov;}};
void tryNormalizeOrDirZ(Vec* v){float n=std::sqrt(v->x*v->x+v->y*v->y+v->z*v->z);if(n){v->x/=n;v->y/=n;v->z/=n;}else *v={0,0,1};}float wrapAngle(float f){return f;}}
struct Pose {struct {Vec mPos{1,2,3},mAt{1,2,4},mUp;}mLookAtCamera;al::Projection projection;al::Projection* mProjection=&projection;};
struct Director {Pose pose;Pose* getPoseUpdater(int){return &pose;}};
struct Scene {Director director;Director* getCameraDirector(){return &director;}};Scene* scene=nullptr;
namespace GameSystemFunction {int getGameSystem(){return 0;}}Scene* getScene(int){return scene;}
struct Logger {static void log(const char*,...){}};
struct WindowFreecam {bool mEnabled=false;Vec mPosition{7,8,9},mRotation,mOrigPos{4,5,6},mOrigAt{4,5,7},mOrigUp;al::Projection mOrigProj;float mNearClip=99,mFarClip=999,mFovyDegree=40;
 bool reset(){
''' + reset + r'''
 return true;}};
int main(){WindowFreecam c;assert(c.reset());assert(c.mPosition.x==7 && c.mNearClip==99);
 Scene live;scene=&live;assert(c.reset());assert(c.mPosition.x==1 && c.mNearClip==25);
 c.mEnabled=true;c.mOrigProj.near=55;assert(c.reset());assert(c.mPosition.x==4 && c.mNearClip==55);}
''')

ghost = (ROOT / 'src/ghost/GhostManager.cpp').read_text()
check('recorded frames save nonzero bytes, skip missing players and restart safely', r'''
#include <cassert>
#include <cstddef>
#include <cstdint>
using u32=uint32_t;
struct Vec {};
namespace sead {struct ScopedCurrentHeapSetter {ScopedCurrentHeapSetter(void*){}};struct SafeString {const char* cstr(){return "idle";}};template<int N>struct FormatFixedSafeString:SafeString {FormatFixedSafeString(const char*,const char*){}};}
struct Heap {size_t max=1<<20;size_t getFreeSize(){return max;}size_t getMaxAllocatableSize(int){return max;}};
struct DevGuiManager {Heap heap;static DevGuiManager* instance(){static DevGuiManager g;return &g;}Heap* getHeap(){return &heap;}};
struct Logger {static inline int logs;static void log(const char*,...){++logs;}};
struct Script {u32 frames=3;u32 getFrames(){return frames;}};
struct STAS {Script script;bool running=true;u32 frame=0;static STAS* instance(){static STAS t;return &t;}bool hasScript(){return true;}bool isRunning(){return running;}const char* getScriptName(){return "test";}Script* getScript(){return &script;}u32 getCurFrame(){return frame;}u32 getFrameCount(){return script.getFrames();}};
namespace PlayerAnims {int FindEnum(const char*){return 1;}}
struct Animator {sead::SafeString mCurAnim;float getBlendWeight(int){return 0;}};
struct Cap {struct Joint {Vec mJointRot;float mSkew=0;}joint;Joint* mHackCapJointControlKeeper=&joint;struct Flags {bool isModelHidden=false;}flags;Flags* mFlags=&flags;};
struct Player {Animator animator;Animator* mAnimator=&animator;Cap cap;Cap* mHackCap=&cap;} player;
bool hasPlayer=true;Player* tryGetPlayerActorHakoniwa(void*){return hasPlayer?&player:nullptr;}
namespace rs {bool isPlayer2D(Player*){return false;}}
struct ReplayFrame {int playerAnim=0,capAnim=0;float blendWeights[6];Vec pTrans,pRotation,cTrans,cRotation,cJoint;float cSkew;bool isCapVisible,is2D,isHack;};
struct {int Record=1,RecordEnd=2;}NrvGhostManager;
int* currentNerve=nullptr;
namespace al {void setNerve(void*,int* nerve){currentNerve=nerve;}int getNerveStep(void*){return 0;}const char* getActionName(Cap*){return "idle";}template<class T>Vec getTrans(T*){return {};}template<class T>Vec getQuat(T*){return {};}}
namespace hk {using Result=size_t;inline Result ResultFailed(){return 0;}}
namespace FsHelper {size_t writeFileToPath(void*,size_t size,const char*){return size;}}
#define REPLAY_SAVEPATH "test"
struct GhostManager {ReplayFrame* mFrames=nullptr;u32 mFrameLength=0,mFrameCapacity=0;Player* mPlayer=nullptr;void* mScene=nullptr;sead::SafeString mReplayPath;
 bool tryStartRecord();void exeRecord();void recordEnd();hk::Result write();};
''' + ''.join(method(ghost, signature) for signature in ['bool GhostManager::tryStartRecord()', 'void GhostManager::exeRecord()', 'void GhostManager::recordEnd()', 'hk::Result GhostManager::write()']) + r'''
int main(){GhostManager g;g.mFrameLength=77;assert(g.tryStartRecord());assert(g.mFrameLength==0);
 const int before=Logger::logs;
 hasPlayer=false;g.exeRecord();assert(g.mFrameLength==0);hasPlayer=true;
 STAS::instance()->running=false;g.exeRecord();assert(g.mFrameLength==0);STAS::instance()->running=true;
 for(int i=0;i<3;++i)g.exeRecord();assert(g.mFrameLength==3);assert(Logger::logs==before);assert(g.write()==3*sizeof(ReplayFrame));
 g.exeRecord();assert(g.mFrameLength==3);assert(g.tryStartRecord());assert(g.mFrameLength==0);
 g.exeRecord();assert(g.write()==sizeof(ReplayFrame));g.recordEnd();assert(!g.mFrames && g.mFrameLength==0 && g.mFrameCapacity==0);
 auto* tas=STAS::instance();tas->script.frames=3;assert(g.tryStartRecord());
 for(int i=0;i<3;++i)g.exeRecord();assert(g.mFrameLength==3 && g.mFrameCapacity==3);
 tas->script.frames=20;currentNerve=nullptr;g.exeRecord();
 assert(currentNerve==&NrvGhostManager.RecordEnd && g.mFrameLength==3);
 g.recordEnd();assert(!g.mFrames && g.mFrameCapacity==0);
 assert(g.tryStartRecord());assert(g.write()==0);
 DevGuiManager::instance()->heap.max=2*sizeof(ReplayFrame);assert(!g.tryStartRecord() && !g.mFrames && g.mFrameCapacity==0);}
''')

# Follow the compiled instructions, including SP updates and a clobbering call.
elf = ROOT / os.environ.get('LUNAKIT_TEST_BUILD', 'build-hakkun') / 'smo-lunakit.nss'
symbols = subprocess.check_output(['llvm-nm', str(elf)], text=True)
start = int(next(line.split()[0] for line in symbols.splitlines() if 'drawCollisionWrapper' in line), 16)
disasm = subprocess.check_output(['llvm-objdump', '-d', f'--start-address={start}', f'--stop-address={start + 128}', str(elf)], text=True)
regs = {f'x{i}': 0x10000 + i * 0x100 for i in range(31)}
regs['sp'] = 0x100000
original = regs.copy()
memory = {regs['x29'] - 0xa8: 0xabcdef}
for line in disasm.splitlines():
    match = re.match(r'\s*[0-9a-f]+:\s+[0-9a-f]{8}\s+(.*)', line)
    if not match:
        continue
    instruction = match[1].split('//')[0].strip()
    pair = re.fullmatch(r'(stp|ldp)\s+(x\d+), (x\d+), \[sp(?:, #(-?0x[0-9a-f]+))?\](!?)(?:, #(0x[0-9a-f]+))?', instruction)
    if pair:
        op, a, b, offset, pre, post = pair.groups()
        address = regs['sp'] + int(offset or '0', 0)
        if pre:
            regs['sp'] = address
        if op == 'stp':
            assert regs['sp'] <= address and address + 16 <= original['sp'], 'save overwrites caller frame'
            memory[address], memory[address + 8] = regs[a], regs[b]
        else:
            regs[a], regs[b] = memory[address], memory[address + 8]
        if post:
            regs['sp'] += int(post, 0)
    elif match := re.fullmatch(r'mov\s+(x\d+), (sp|x\d+)', instruction):
        regs[match[1]] = regs[match[2]]
    elif match := re.fullmatch(r'(add|sub)\s+(sp|x\d+), (sp|x\d+), #(0x[0-9a-f]+)(?:, lsl #(\d+))?', instruction):
        op, dst, src, immediate, shift = match.groups()
        delta = int(immediate, 0) << int(shift or 0)
        regs[dst] = regs[src] + (delta if op == 'add' else -delta)
    elif instruction.startswith('bl\t') or instruction.startswith('bl '):
        assert regs['x0'] == original['sp'] + 0x2328, 'RenderVariables pointer changed'
        assert regs['x1'] == original['x28']
        regs['x0'], regs['x1'], regs['x30'] = 0xbad, 0xbad, 0xbad
    elif match := re.fullmatch(r'ldur\s+x1, \[x29, #(-0x[0-9a-f]+)\]', instruction):
        regs['x1'] = memory[regs['x29'] + int(match[1], 0)]
    elif instruction == 'ret':
        break
    else:
        raise AssertionError(f'Unexpected instruction: {instruction}')
assert all(regs[r] == original[r] for r in ['sp', 'x0', 'x29', 'x30'])
assert regs['x1'] == 0xabcdef
print('PASS: compiled collision wrapper preserves stack/registers and original argument address')
