#!/usr/bin/env python3
"""Test production TAS controller and script-replacement paths under sanitizers."""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
source = (ROOT / 'src/smo-tas/STAS.cpp').read_text()


def method(text, signature):
    start = text.index(signature)
    brace = text.index('{', start)
    end, depth = brace + 1, 1
    while depth:
        depth += (text[end] == '{') - (text[end] == '}')
        end += 1
    return text[start:end]


controller = source.split('    case CommandType::CONTROLLER: {', 1)[1].split('\n    case CommandType::MOTION:', 1)[0]
controller = controller.rsplit('    }', 1)[0]
load = method(source, 'hk::Result STAS::tryLoadScript()')
buttons = method((ROOT / 'include/smo-tas/Script.h').read_text(), 'enum Button')
indices = method((ROOT / 'lib/OdysseyHeaders/sead/controller/seadController.h').read_text(), 'enum PadIdx')
convert = method(source, 'sead::BitFlag32 convertButtonsSTASToSead(')
program = r'''
#include <array>
#include <cassert>
#include <cstdint>
#include <cstring>
using u8=uint8_t;using u32=uint32_t;using u64=uint64_t;using f32=float;
namespace hk {struct Result {bool error=false;bool failed()const{return error;}};
 Result ResultNotFound(){return {true};}Result ResultFailed(){return {true};}
 Result ResultInvalidArgument(){return {true};}Result ResultSuccess(){return {};}}
using s32=int32_t;
''' + buttons + r''';
namespace sead {struct ScopedCurrentHeapSetter {ScopedCurrentHeapSetter(void*){}};
 struct Controller {''' + indices + r''';};
 struct BitFlag64 {
  u64 bits;BitFlag64(u64 b):bits(b){}operator u64()const{return bits;}
  bool isOnBit(int i){return bits&(1ull<<i);}void setBit(int i){bits|=1ull<<i;}
 };
 using BitFlag32=BitFlag64;
}
namespace nn::fs {struct DirectoryEntry {char mName[16]="test";};}
struct Vec {float x=0,y=0;};
struct Flag {u64 value=0;Flag& operator=(u64 v){value=v;return *this;}bool isOnBit(int bit){return (value & (1ull<<bit))!=0;}};
namespace al {struct Scene {bool two=false;};struct NpadController {Vec mLeftStick,mRightStick;Flag mPadTrig,mPadRelease;u64 mPadHold=0;};
 template<int N>struct StringTmp {StringTmp(const char*,const char*){}const char* cstr(){return "path";}};
 bool isEqualString(const char* a,const char* b){return std::strcmp(a,b)==0;}}
namespace rs {bool isSeparatePlay(al::Scene* s){return s->two;}}
al::NpadController pads[2];namespace TasController {al::NpadController* get(int player){return &pads[player];}}
''' + convert + r'''
struct Command {u64 size;u8* data;};
struct CmdController {u8 player=0;struct {int16_t x=0,y=0;}stickL,stickR;u8 buttons[8]{};};
struct Script {bool two=false;bool is2P(){return two;}Script(void* =nullptr){}hk::Result load(const char*){return {};}
 int getPlayerCount(){return two?2:1;}};
struct DevGuiManager {static DevGuiManager* instance(){static DevGuiManager d;return &d;}void* getHeap(){return nullptr;}};
struct GhostManager {bool recording=false;int ended=0;static GhostManager* instance(){static GhostManager g;return &g;}
 bool isRecording(){return recording;}void setNerveRecordEnd(){recording=false;++ended;}};
struct Logger {static void log(const char*,...){}};
#define TAS_SCRIPTPATH "test"
struct STAS {Script* mScript=nullptr;al::Scene* mScene=nullptr; bool isSeparatePlayScene(){return mScene && rs::isSeparatePlay(mScene);}std::array<u64,2> mPrevButtons{};bool mIsUseAbsJoystick=false;
 nn::fs::DirectoryEntry mLoadedEntry;nn::fs::DirectoryEntry entries[1];nn::fs::DirectoryEntry* mEntries=entries;
 int mEntryCount=1;bool mEntryLoaded=false;void updateDir(){}void endScript(){delete mScript;mScript=nullptr;}
 hk::Result tryLoadScript();void controller(const Command* cmd){do {
'''
program += controller + r'''
 }while(false);}};
''' + load + r'''
int main(){
 // Both stick clicks, Plus/Start, directions and unused high bits.
 const unsigned indices[]={0,1,3,4,7,6,13,14,2,5,10,9,18,16,19,17};
 for(unsigned i=0;i<64;i++){
   u64 expected=i<16 ? 1ull<<indices[i] : 0;
   if(i==cSTAS_Plus)expected|=1ull<<sead::Controller::cPadIdx_Start;
   assert(convertButtonsSTASToSead(1ull<<i)==expected);
 }
 STAS tas;al::Scene scene;tas.mScene=&scene;tas.mScript=new Script;tas.mScript->two=true;scene.two=true;
 auto send=[&](int player,u64 buttons,u64 trig,u64 release){CmdController c;c.player=player;std::memcpy(c.buttons,&buttons,sizeof(buttons));
 Command cmd{sizeof(c),reinterpret_cast<u8*>(&c)};tas.controller(&cmd);
 assert(pads[player].mPadHold==buttons && pads[player].mPadTrig.value==trig && pads[player].mPadRelease.value==release);};
 // Each controller has independent prior state. Release follows upstream LunaKit:
 // buttons held in both the previous and the current frame.
 send(0,1,1,0);send(1,2,2,0);send(0,1,0,1);send(0,3,2,1);send(0,2,0,2);send(0,0,0,0);send(1,0,0,0);
 auto* ghosts=GhostManager::instance();ghosts->recording=true;assert(!tas.tryLoadScript().failed());
 assert(!ghosts->recording && ghosts->ended==1 && tas.mScript);
 ghosts->recording=true;tas.mEntryCount=0;assert(tas.tryLoadScript().failed());
 assert(!ghosts->recording && ghosts->ended==2 && !tas.mScript);
 ghosts->recording=false;tas.mEntryCount=1;assert(!tas.tryLoadScript().failed());assert(ghosts->ended==2);
 tas.endScript();
}
'''
with tempfile.TemporaryDirectory(prefix='lunakit-record-buttons-') as directory:
    cpp, exe = Path(directory) / 'test.cpp', Path(directory) / 'test'
    cpp.write_text(program)
    subprocess.run(['clang++', '-std=c++20', '-g', '-fsanitize=address,undefined', str(cpp), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
print('PASS: TAS button transitions for 1P/2P and recording finalization on successful/failed script replacement (ASan/UBSan)')
