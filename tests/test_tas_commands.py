#!/usr/bin/env python3
"""Exercise production GO/SECTION parsing against malformed command payloads."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = (root / 'src/smo-tas/STAS.cpp').read_text()
reader = source[source.index('template <typename T>'):source.index('inline bool invalidCmd')]
validation = source[source.index('inline bool invalidCmd'):source.index('void STAS::teleportMario')]
worlds = (root / 'src/devgui/homemenu/HomeMenuWorlds.cpp').read_text()
warp = worlds[worlds.index('bool HomeMenuWorlds::warpToStage'):]
def command(name, following):
    return source.split(f'    case CommandType::{name}: {{', 1)[1].split(f'    case CommandType::{following}:', 1)[0].rsplit('    }', 1)[0]

prefix = r'''
#include <cassert>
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
struct GameDataHolder {int changed=0;void changeNextStage(ChangeStageInfo*){++changed;}} holder;
GameDataHolder* tryGetGameDataHolder(){return &holder;}
struct ChangeStageInfo {enum SubScenarioType {NO_SUB_SCENARIO};ChangeStageInfo(GameDataHolder*,const char* entrance,const char* stage,bool,int,SubScenarioType){assert(std::string(stage)=="S");assert(std::string(entrance)=="E");}};
struct GameDataHolderAccessor {GameDataHolder* mData;GameDataHolderAccessor(GameDataHolder* h):mData(h){}};
struct HomeMenuWorlds {static bool warpToStage(GameDataHolderAccessor,const char*,int,const CmdGo*);};
int* tryGetPlayerActor(){assert(false);return nullptr;}
namespace PlayerFunction {bool isPlayerDeadStatus(int*){return false;}}
namespace GameDataFunction {bool tryChangeNextStage(GameDataHolder*,ChangeStageInfo*){assert(false);return false;}}
struct Command {CommandType type;u64 size;u8* data;};
'''
program = prefix + warp + reader + validation + r'''
struct STAS {
 const char* mCurMarTASer="";const char* mCurCapTASer="";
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
}
'''
with tempfile.TemporaryDirectory(prefix='lunakit-commands-test-') as d:
    cpp = Path(d) / 'commands.cpp'
    exe = Path(d) / 'commands'
    cpp.write_text(program)
    subprocess.run(['clang++', '-std=c++20', '-g', '-fsanitize=address,undefined', str(cpp), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
print('PASS: production GO/SECTION parsing: both players, every truncated prefix, invalid player, empty/unterminated/oversized names (ASan/UBSan).')
