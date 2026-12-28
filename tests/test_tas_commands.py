#!/usr/bin/env python3
"""Exercise production GO/SECTION parsing against malformed command payloads."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = (root / 'src/smo-tas/STAS.cpp').read_text()
reader = source[source.index('template <typename T>'):source.index('inline bool invalidCmd')]
validation = source[source.index('inline bool invalidCmd'):source.index('namespace rs {', source.index('inline bool invalidCmd'))]
worlds = (root / 'src/devgui/homemenu/HomeMenuWorlds.cpp').read_text()
warp = worlds[worlds.index('bool HomeMenuWorlds::warpToStage'):]
def command(name, following):
    return source.split(f'    case CommandType::{name}: {{', 1)[1].split(f'    case CommandType::{following}:', 1)[0].rsplit('    }', 1)[0]

prefix = r'''
#include <cassert>
#include "compat/Layout.h"
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>
using u8=uint8_t;using s8=int8_t;using u16=uint16_t;using u64=uint64_t;
namespace hk {u64 alignUp(u64 n,u64 a){return (n+a-1)&~(a-1);}}
struct Logger {static void log(const char*,...){}};
enum class CommandType {FRAME,CONTROLLER,MOTION,SAVEFILE,GO,TPMARIO,TPCAP,ABSSTICK,SPEEDUP,DEMO,SECTION,PAUSE,AMIIBO,TOUCH,COMMENT,INVALID};
struct CmdFrame{};struct CmdController{};struct CmdMotion{};struct CmdSaveFile{};
struct CmdTpMarCap{};struct CmdAbsStick{};struct CmdSpeedup{};struct CmdDemo{};
struct CmdSection {bool player;u16 taserLen;char* taser;};
struct CmdGo {s8 scenario,subScenario;bool returnPrev;u16 stageLen,entrLen;char* stageName;char* entrId;};
struct ChangeStageInfo;
namespace compat {GameVersion version=GameVersion::V100;GameVersion gameVersion(){return version;}}
namespace edit {template<class T> T& field(void* object,uint32_t offset){return *reinterpret_cast<T*>(static_cast<unsigned char*>(object)+offset);}}
struct WorldList {
 struct {int size(){return 17;}} mWorldList;
 int main=-1,sub=-1;
 int tryFindWorldIndexByMainStageName(const char* s){assert(std::string(s)=="S");return main;}
 int tryFindWorldIndexByStageName(const char* s){assert(std::string(s)=="S");return sub;}
} worldList;
struct GameDataFile {alignas(8) unsigned char memory[0xc00]{};} file;
int& currentWorld(){return edit::field<int>(&file,compat::layout130.GameDataFile_mCurrentWorldId);}
struct GameDataHolder {
 alignas(8) unsigned char memory[0x400]{};
 int changed=0,worldAtChange=-1;bool mIsStageChanging=false,mIsStageEnding=false,accept=true;
 GameDataFile* getGameDataFile(){return &file;}
 void changeNextStage(ChangeStageInfo*){++changed;worldAtChange=currentWorld();mIsStageChanging=accept;}
} holder;
GameDataHolder* tryGetGameDataHolder(){return &holder;}
struct ChangeStageInfo {enum SubScenarioType {NO_SUB_SCENARIO};ChangeStageInfo(GameDataHolder*,const char* entrance,const char* stage,bool,int,SubScenarioType){assert(std::string(stage)=="S");assert(std::string(entrance)=="E" || std::string(entrance)=="start");}};
struct GameDataHolderAccessor {GameDataHolder* mData;GameDataHolderAccessor(GameDataHolder* h):mData(h){}};
struct HomeMenuWorlds {static bool warpToStage(GameDataHolderAccessor,const char*,int,const CmdGo*);};
int* tryGetPlayerActor(){static int player;return &player;}
namespace PlayerFunction {bool isPlayerDeadStatus(int*){return false;}}
namespace GameDataFunction {bool tryChangeNextStage(GameDataHolder* h,ChangeStageInfo* i){h->changeNextStage(i);return true;}}
struct StageScene{};StageScene* tryGetStageScene(){return nullptr;}
int freshStarts=0;
struct CategoryReloadScene {static void resetForTasStart(StageScene*,GameDataHolder* h){assert(h->changed==1);++freshStarts;}};
struct Command {CommandType type;u64 size;u8* data;};
'''
program = prefix + warp + reader + validation + r'''
struct STAS {
 const char* mCurMarTASer="";const char* mCurCapTASer="";long mCurFrame=-1;
 void apply(Command* cmd){if(!isValidCmd(cmd->type,cmd->size))return;switch(cmd->type){
 case CommandType::SECTION:{
''' + command('SECTION', 'COMMENT') + r'''
 }
 case CommandType::GO:{
''' + command('GO', 'TPMARIO') + r'''
 }
 default:break;
 }}
};
int main(){
 for(u8 player:{0,1}){
  STAS tas;std::vector<u8> data{player,4,0,'T','A','S',0};
  Command cmd{CommandType::SECTION,data.size(),data.data()};tas.apply(&cmd);
  assert(std::string(player?tas.mCurCapTASer:tas.mCurMarTASer)=="TAS");
  assert(std::string(player?tas.mCurMarTASer:tas.mCurCapTASer).empty());
  for(size_t n=0;n<data.size();++n){STAS truncated;std::vector<u8> bytes(data.begin(),data.begin()+n);Command c{CommandType::SECTION,n,bytes.data()};truncated.apply(&c);assert(!*truncated.mCurMarTASer && !*truncated.mCurCapTASer);}
 }
 for(std::vector<u8> data:std::vector<std::vector<u8>>{{2,2,0,'X',0},{0,0,0},{0,1,0,'X'},{0,255,255,0}}){STAS tas;Command c{CommandType::SECTION,data.size(),data.data()};tas.apply(&c);assert(!*tas.mCurMarTASer && !*tas.mCurCapTASer);}
 std::vector<u8> go{1,0,0,0,2,0,'S',0,2,0,'E',0};
 for(size_t n=0;n<go.size();++n){STAS tas;std::vector<u8> bytes(go.begin(),go.begin()+n);Command c{CommandType::GO,n,bytes.data()};tas.apply(&c);assert(holder.changed==0);}
 STAS tas;Command c{CommandType::GO,go.size(),go.data()};tas.apply(&c);assert(holder.changed==1);
 // Only an accepted opening warp starts fresh; a later one is part of the route.
 assert(freshStarts==1);
 for(long frame:{0L,1L,500L}){holder.changed=0;holder.mIsStageChanging=false;tas.mCurFrame=frame;tas.apply(&c);assert(freshStarts==2);}
 holder.changed=0;holder.accept=false;holder.mIsStageChanging=false;tas.mCurFrame=-1;tas.apply(&c);assert(freshStarts==2);
 // On 1.3.0 a substage warp sets its world first, and puts it back if the game refuses.
 edit::field<WorldList*>(&holder,compat::layout130.GameDataHolder_mWorldList)=&worldList;
 auto warp=[&](compat::GameVersion v,int main,int sub,bool accept,bool back=false,bool changing=false){
  compat::version=v;worldList.main=main;worldList.sub=sub;currentWorld()=3;
  holder.changed=0;holder.accept=accept;holder.mIsStageChanging=changing;go[2]=back;
  tas.apply(&c);assert(holder.changed==1);
 };
 using enum compat::GameVersion;
 warp(V130,-1,5,true);assert(holder.worldAtChange==5 && currentWorld()==5);
 warp(V130,-1,5,false);assert(holder.worldAtChange==5 && currentWorld()==3);
 for(int world:{-1,3,17}){warp(V130,-1,world,true);assert(holder.worldAtChange==3 && currentWorld()==3);}
 warp(V130,5,5,true);assert(holder.worldAtChange==3 && currentWorld()==3);
 warp(V130,-1,5,true,true);assert(holder.worldAtChange==3 && currentWorld()==3);
 warp(V130,-1,5,true,false,true);assert(holder.worldAtChange==3 && currentWorld()==3);
 warp(V100,-1,5,true);assert(holder.worldAtChange==3 && currentWorld()==3);
 // Mailbox command 9 and the Worlds menu supply no CmdGo. A nonempty
 // request can return true even if the holder ignored it.
 auto manual=[&](int main,int sub,bool accept){
  compat::version=V130;worldList.main=main;worldList.sub=sub;currentWorld()=3;
  holder.changed=0;holder.accept=accept;holder.mIsStageChanging=false;
  return HomeMenuWorlds::warpToStage(&holder,"S",-1,nullptr);
 };
 assert(manual(-1,13,true) && holder.worldAtChange==13 && currentWorld()==13);
 assert(!manual(-1,13,false) && holder.worldAtChange==13 && currentWorld()==3);
 assert(manual(13,13,true) && holder.worldAtChange==3);
 for(int world:{-1,3,17}){assert(manual(-1,world,true) && holder.worldAtChange==3);}
 assert(!HomeMenuWorlds::warpToStage(&holder,"S",-1,nullptr) && holder.changed==1);
 holder.mIsStageEnding=true;
 assert(!manual(-1,13,true) && holder.changed==0 && currentWorld()==3);
}
'''
with tempfile.TemporaryDirectory(prefix='lunakit-commands-test-') as d:
    cpp = Path(d) / 'commands.cpp'
    exe = Path(d) / 'commands'
    cpp.write_text(program)
    subprocess.run(['clang++', '-std=c++20', '-g', '-fsanitize=address,undefined', '-I', str(root / 'include'), str(cpp), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
print('PASS: production GO/SECTION parsing: both players, every truncated prefix, invalid player, empty/unterminated/oversized names; 1.3.0 substage world (ASan/UBSan).')
