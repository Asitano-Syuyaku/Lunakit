"""Run the entry and restore paths with simulated files at both game layouts."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = (root / "src/smo-tas/Checkpoint.cpp").read_text()


def between(start, end):
    return source[source.index(start):source.index(end)]


program = r'''
#include "devgui/settings/LeafWind.h"
#include <cassert>
#include <atomic>
namespace TasRandom { unsigned words[4]={}; auto state(){return words;} }
#include <cstdio>
#include <cstring>
#include "compat/Layout.h"
#include "smo-tas/Rewind.h"
using u8=unsigned char;using u32=unsigned;using s64=long;using u64=unsigned long;
const compat::Layout* layout;
constexpr int maxWorlds=20;
namespace sead { using Vector3f=int;using Quatf=int;
template<int N> struct FixedSafeString {
    char data[N]{};
    const char* cstr() const{return data;}
    void format(const char*,const char* s){std::snprintf(data,N,"%s",s);}
    void clear(){data[0]=0;}
};
}
struct UniqObjInfo {sead::FixedSafeString<128> stageName, objId;};
struct TempSaveData {
    static constexpr int maxObjEntries=64;
    struct Group { UniqObjInfo items[64]; auto begin(){return items;} } mWorldObjects,mMiniGameObjects,mScenarioObjects;
    int mWorldIndex=2,mScenarioIndex=3;
};
struct WorldWarpTalkData {
    int mSize=20,mTipsId=15;
    bool mPrev[20]{},mNext[20]{},mIsTalkFindKoopa=true,mIsTalkBossRaid=false;
};
struct GameProgressData {
    using HomeStatus=int;using WaterfallWorldProgress=int;
    int mHomeStatus=2,mWaterfallWorldProgress=1;
    bool first[20]={true,true};bool* mIsFirstTimeWorld=first;
    struct Worlds { struct List {int size(){return 20;}} mWorldList; } list;
    Worlds* mWorldList=&list;
};
struct GameDataFile {
    alignas(8) unsigned char memory[0xc00]{};
    int coins=10,calls=0,mCoinNum=99,mCurrentHealth=2;
    bool mIsHaveMaxUpItem=false,mIsForceNormalMode=false;
    sead::FixedSafeString<128> mCurrentStageName;
    auto* getPlayerHitPointData(){return this;}
    void initializeData(){coins=0;calls++;mCoinNum=0;mCurrentHealth=3;mCurrentStageName.clear();}
    bool tryReadByamlData(const u8* data){assert(coins==0);coins=*data;return true;}
};
struct GameDataHolder;
struct ChangeStageInfo {
    enum SubScenarioType { Normal, Sub };
    sead::FixedSafeString<128> mPlacementString,mWipeType,stage,entrance;
    bool returning;int scenario,mHintPriority=0; SubScenarioType sub;
    ChangeStageInfo(GameDataHolder*,const char* id,const char* name,bool r,int n,SubScenarioType type)
        : returning(r),scenario(n),sub(type){entrance.format("%s",id);stage.format("%s",name);}
    const char* getStageName()const{return stage.cstr();}
    const char* getChangeStageId()const{return entrance.cstr();}
    const char* getPlacementString()const{return mPlacementString.cstr();}
    int getScenarioNo(){return scenario;}
    bool isReturn()const{return returning;}
    auto getSubScenarioType()const{return sub;}
};
struct GameDataHolder {
    alignas(8) u8 memory[0x300]{};
    GameDataFile file; GameDataFile* mNextFile=nullptr;
    bool mIsStageChanging=false,mIsRequireSave=false,busy=false,warp=false;
    u32 mRequireSaveFrame=0;int slot=1,selected=-1;
    GameDataFile* getGameDataFile(){return &file;}
    int getPlayingFileId(){return slot;}
    void setPlayingFileId(int id){assert(file.coins==25);selected=id;}
    bool getSaveDataAccessSequence(){return true;}
    void startStage(const char*,int);
    void changeNextStage(const ChangeStageInfo* info,int race){
        assert(selected==1 && race==2 && info->scenario==-1 && info->sub==ChangeStageInfo::Sub);
        assert(!strcmp(info->getStageName(),"WaterfallWorldHomeStage"));
        assert(!strcmp(info->getChangeStageId(),"start") && !strcmp(info->getPlacementString(),"obj711"));
        assert(!strcmp(info->mWipeType.cstr(),"WipeCircle") && info->mHintPriority==42);
        mIsStageChanging=true;
    }
};
namespace GameDataFunction {
    void tryChangeNextStageWithDemoWorldWarp(GameDataHolder*,const char*);
    bool isPlayDemoWorldWarp(GameDataHolder* h){return h->warp;}
}
namespace SaveDataAccessFunction {bool isDoneSave(GameDataHolder* h){return !h->busy;}}
bool mockHasBgm=false,mockShopBgm=false,mockAnyBgm=false;
bool sampleEntryBgm(bool& shop,bool& any){if(!mockHasBgm)return false;shop=mockShopBgm;any=mockAnyBgm;return true;}
''' + between("template<class T>", "struct Addons") + r'''
void GameDataHolder::startStage(const char*,int) {
    auto* p=field<GameProgressData*>(&file,layout->GameDataFile_mGameProgressData);
    p->mHomeStatus=4;p->first[1]=false;
    field<int*>(&file,layout->GameDataFile_mScenarios)[1]=8;
    field<UniqObjInfo*>(&file,layout->GameDataFile_mStartedObj)[1].stageName.format("%s","demo");
    field<sead::FixedSafeString<128>>(&file,layout->GameDataFile_mPlayerStartId).format("%s","effective");
}
void GameDataFunction::tryChangeNextStageWithDemoWorldWarp(GameDataHolder* holder,const char* name){
    assert(!strcmp(name,"SandWorldHomeStage") && holder->selected==1);
    assert(field<GameProgressData*>(&holder->file,layout->GameDataFile_mGameProgressData)->mHomeStatus==2);
    holder->warp=true;
    field<int>(&holder->file,layout->GameDataFile_mWorldWarp)=1;
}
struct Logger { static void log(const char*,...){} };
const char* saveError(const u8* data){return *data ? nullptr : "bad-save";}
struct PadState{};
namespace FallRescue { struct SavedPoses {}; }
struct STAS {
    struct Snapshot;
    rewindTas::Checkpoints<Snapshot,262144>::Entry* mResume;
    u32 mTarget=0;bool mRestored=false;
    bool restoreGame(GameDataHolder*);
};
''' + between("struct STAS::Snapshot", "bool STAS::Snapshot::restoreRipple") + between(
    "bool STAS::restoreGame", "bool STAS::waitingForPlacement") + r'''
int main(){
    for(auto* version:{&compat::layout100,&compat::layout130})for(bool warp:{false,true}){
        layout=version;
        GameDataHolder holder;
        auto* file=&holder.file;
        TempSaveData bank,backup;
        field<TempSaveData*>(&holder,layout->GameDataHolder_mTempSaveData)=&bank;
        field<TempSaveData*>(&holder,layout->GameDataHolder_mTempSaveData+8)=&backup;
        auto& obj=bank.mScenarioObjects.items[7];
        obj.stageName.format("%s","stage");obj.objId.format("%s","door");
        file->mCurrentStageName.format("%s","before");
        GameProgressData progress;
        WorldWarpTalkData talk;
        field<WorldWarpTalkData*>(file,layout->GameDataFile_mWorldWarpTalkData)=&talk;
        if(warp){
            field<int>(file,layout->GameDataFile_mCurrentWorldId)=2;
            talk.mTipsId=16;talk.mNext[5]=true;talk.mIsTalkFindKoopa=false;
        }
        UniqObjInfo objects[512]{};
        objects[0].stageName.format("%s","older");
        int scenarios[20]={0,1};
        const char* name=warp?"SandWorldHomeStage":"WaterfallWorldHomeStage";
        ChangeStageInfo req(&holder,"start",name,false,-1,ChangeStageInfo::Sub);
        req.mPlacementString.format("%s","obj711");req.mWipeType.format("%s","WipeCircle");req.mHintPriority=42;
        field<ChangeStageInfo*>(file,layout->GameDataFile_mChangeStageInfo)=&req;
        field<GameProgressData*>(file,layout->GameDataFile_mGameProgressData)=&progress;
        field<UniqObjInfo*>(file,layout->GameDataFile_mStartedObj)=objects;
        field<int*>(file,layout->GameDataFile_mScenarios)=scenarios;
        field<int>(file,layout->GameDataFile_mWorldWarp)=warp;
        field<int>(file,layout->GameDataFile_mRaceType)=2;
        field<int>(file,layout->GameDataFile_mPrevWorldId)=7;
        field<int>(file,layout->GameDataFile_mNextWorldId)=2;
        TasRandom::words[2]=42;
        startStage(&holder,name,1);
        struct Point {rewindTas::Checkpoints<STAS::Snapshot,262144>::Entry e;u8 data[8];} point{};
        auto& s=point.e.state;
        s.entry=current;s.sceneStart=true;s.file=file;s.slot=1;
        s.arrivalWorld=2;s.temporary=atStart;
        obj.stageName.clear();obj.objId.clear();bank.mWorldIndex=9;
        current={};req.mPlacementString.clear();
        field<int>(file,layout->GameDataFile_mPrevWorldId)=0;
        field<sead::FixedSafeString<128>>(file,layout->GameDataFile_mPlayerStartId).clear();
        STAS tas{&point.e};
        assert(!tas.restoreGame(&holder)); // corrupt payload
        point.data[0]=25;holder.busy=true;
        assert(!tas.restoreGame(&holder));
        holder.busy=false;holder.slot=2;
        assert(!tas.restoreGame(&holder));
        holder.slot=1;holder.mNextFile=file;
        assert(!tas.restoreGame(&holder));
        holder.mNextFile=nullptr;
        assert(!file->calls && file->coins==10);
        assert(tas.restoreGame(&holder) && tas.mRestored && file->calls==1 && file->coins==25);
        assert(holder.warp==warp && holder.mIsStageChanging!=warp);
        if(warp)assert(talk.mTipsId==16 && talk.mNext[5] && !talk.mIsTalkFindKoopa);
        assert(bank.mWorldIndex==2 && !strcmp(obj.objId.cstr(),"door"));
        assert(!strcmp(file->mCurrentStageName.cstr(),"before") && file->mCoinNum==99 && file->mCurrentHealth==2);
        assert(progress.first[1] && scenarios[1]==1);
        assert(*objects[0].stageName.cstr() && !*objects[1].stageName.cstr());
        assert(!strcmp(field<sead::FixedSafeString<128>>(file,layout->GameDataFile_mPlayerStartId).cstr(),"effective"));
        assert(field<int>(file,layout->GameDataFile_mPrevWorldId)==7);
        assert(field<int>(file,layout->GameDataFile_mScenarioNoPlacement)==1);
        TasRandom::words[2]=1234;
        startStage(&holder,name,2);
        assert(seedPending && !current.seedApplied && TasRandom::words[2]==1234);
        startStage(&holder,name,1);
        assert(TasRandom::words[2]==42 && current.seedApplied && !seedPending && current.warp==warp);
        TasRandom::words[2]=9;
        startStage(&holder,name,1);
        assert(!current.seedApplied && TasRandom::words[2]==9); // seed consumed once
        // A second restore uses the immutable original, not current.
        holder.mIsStageChanging=false;
        assert(tas.restoreGame(&holder));
        startStage(&holder,name,1);
        assert(current.seedApplied && !seedPending && TasRandom::words[2]==42);

        // Shop status & pre-getDirect shop moon rollback tests (BuyShine, BuyShineMany, None, mid-scene).
        if (!warp) {
            req.mPlacementString.format("%s", "obj711");
            alignas(8) static u8 hints[1024 * 0x238];
            memset(hints, 0, sizeof(hints));
            int shopNums[20]{}, shineNums[20]{};
            alignas(8) u8 seqInfo[16]{};
            alignas(8) u8 shopTalkBuf[0x50]{};
            u8 moonShown[8] = {1, 0, 1, 1, 0, 0, 1, 0};
            field<u8*>(shopTalkBuf, 0x20) = moonShown;
            field<int>(shopTalkBuf, layout->ShopTalkData_mShowNewItemMoonNumCount) = 8;

            field<u8*>(&holder, layout->GameDataHolder_mSequenceInfo) = seqInfo;
            field<int*>(file, layout->GameDataFile_mShopShineNum) = shopNums;
            field<int*>(file, layout->GameDataFile_mShineNum) = shineNums;
            field<u8*>(file, layout->GameDataFile_mHintList) = hints;
            field<u8*>(file, layout->GameDataFile_mShopTalkData) = shopTalkBuf;
            field<int>(file, layout->GameDataFile_mCurrentWorldId) = 4; // Forest World
            shopNums[4] = 0;
            shineNums[4] = 5;
            // Place a shop moon at hint index 37 in world 4 (not yet collected before Shine::getDirect).
            u8* shopHint = hints + 37 * 0x238;
            field<int>(shopHint, 0x1cc) = 4;
            field<bool>(shopHint, 0x1d4) = true;
            field<bool>(shopHint, 0x1d1) = false;
            field<int>(shopHint, 0x1e0) = 0;
            field<u64>(shopHint, 0x1e8) = 0;

            for (int statusVal : {1, 2}) { // BuyShine, BuyShineMany
                shopNums[4] = statusVal == 2 ? 9 : 0;
                shineNums[4] = statusVal == 2 ? 14 : 5;
                field<bool>(shopHint, 0x1d1) = false;
                field<int>(shopHint, 0x1e0) = 0;
                field<u64>(shopHint, 0x1e8) = 0;
                field<int>(seqInfo, 8) = statusVal;
                mockHasBgm = true; mockShopBgm = true; mockAnyBgm = true;
                startStage(&holder, name, 1);
                assert(current.shopStatus == statusVal && current.hasShopShine && current.shopShineCount == 1);
                assert(current.hasBgm && current.shopBgm && current.anyBgm);
                const SceneEntry savedShop = current;

                // Simulate StageScene::init: Shine::getDirect marks shop moon got + increments counts,
                // rs::setShopStatusNone zeroes seqInfo+8, and tryReadByamlData zeroes ShopTalkData moonShown.
                field<bool>(shopHint, 0x1d1) = true;
                field<int>(shopHint, 0x1e0) = 2;
                field<u64>(shopHint, 0x1e8) = 999999ULL;
                shopNums[4] += 1;
                shineNums[4] += 1;
                field<int>(seqInfo, 8) = 0;
                memset(moonShown, 0, sizeof(moonShown));

                holder.mIsStageChanging = false;
                holder.warp = false;
                assert(savedShop.enter(&holder, true));
                assert(field<int>(seqInfo, 8) == statusVal);
                assert(shopNums[4] == (statusVal == 2 ? 9 : 0));
                assert(shineNums[4] == (statusVal == 2 ? 14 : 5));
                assert(!field<bool>(shopHint, 0x1d1) && field<int>(shopHint, 0x1e0) == 0 && field<u64>(shopHint, 0x1e8) == 0);
                assert(moonShown[0] == 1 && moonShown[2] == 1 && moonShown[3] == 1 && moonShown[6] == 1);

                // Mid-scene enter must clear stale shopStatus back to None (0).
                holder.mIsStageChanging = false;
                holder.warp = false;
                assert(savedShop.enter(&holder, false));
                assert(field<int>(seqInfo, 8) == 0);
                s.entry = savedShop;
                s.sceneStart = false;
                startStage(&holder, name, 1);
                assert(!s.entryError());
                s.sceneStart = true;
                assert(s.entryError() && !strcmp(s.entryError(), "shop-status"));
            }

            // A repeat purchase takes the already-got path. Preserve its first time,
            // including when the matching record is the last physical hint.
            memset(hints, 0, sizeof(hints));
            auto* last = hints + 1023 * 0x238;
            field<int>(last, 0x1cc) = 4;
            field<bool>(last, 0x1d4) = field<bool>(last, 0x1d1) = true;
            field<int>(last, 0x1e0) = 2;
            field<u64>(last, 0x1e8) = 123456;
            field<int>(seqInfo, 8) = 2;
            shopNums[4] = 9;
            shineNums[4] = 14;
            startStage(&holder, name, 1);
            const auto repeat = current;
            for (int pass = 0; pass < 2; ++pass) {
                shopNums[4] = 10;
                shineNums[4] = 15;
                field<u64>(last, 0x1e8) = 0;
                holder.mIsStageChanging = false;
                assert(repeat.enter(&holder, true));
                assert(shopNums[4] == 9 && shineNums[4] == 14);
                assert(field<bool>(last, 0x1d1) && field<u64>(last, 0x1e8) == 123456);
            }

            field<int>(seqInfo, 8) = 3;
            startStage(&holder, name, 1);
            s.entry = current;
            assert(!current.hasShopShine);
            holder.mIsStageChanging = false;
            field<int>(seqInfo, 8) = 0;
            assert(s.entry.enter(&holder, true));
            startStage(&holder, name, 1);
            assert(current.shopStatus == 3 && !s.entryError());

            // None (0): must stay None (0) and not roll back moon counts.
            field<int>(seqInfo, 8) = 0;
            shopNums[4] = 1;
            shineNums[4] = 6;
            field<bool>(shopHint, 0x1d1) = true;
            mockHasBgm = true; mockShopBgm = false; mockAnyBgm = true;
            startStage(&holder, name, 1);
            assert(current.shopStatus == 0 && !current.hasShopShine && current.hasBgm && !current.shopBgm);
            const SceneEntry savedNone = current;
            field<int>(seqInfo, 8) = 1; // dirty live value
            holder.mIsStageChanging = false;
            holder.warp = false;
            assert(savedNone.enter(&holder, true));
            assert(field<int>(seqInfo, 8) == 0);
            assert(shopNums[4] == 1 && shineNums[4] == 6 && field<bool>(shopHint, 0x1d1));
            mockHasBgm = false;
        }
    }
}
'''
with tempfile.TemporaryDirectory() as directory:
    exe = Path(directory) / 'stage'
    subprocess.run(['clang++', '-std=c++20', '-fsanitize=address,undefined', '-include', 'initializer_list',
                    '-I', root / 'include', '-x', 'c++', '-', '-o', exe], input=program, text=True, check=True)
    subprocess.run([exe], check=True)
