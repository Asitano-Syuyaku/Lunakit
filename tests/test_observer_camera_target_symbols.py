#!/usr/bin/env python3
"""Compile observer camera helpers with target flags and inspect dependencies."""
import os
import argparse
import json
from pathlib import Path
import shlex
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("compile_commands", nargs="?", type=Path,
                    default=root / os.environ.get("LUNAKIT_TEST_BUILD", "build-hakkun") / "compile_commands.json")
args = parser.parse_args()
commands = json.loads(args.compile_commands.read_text())
entry = next(item for item in commands if item["file"].endswith("/src/ghost/GhostManager.cpp"))
command = entry.get("arguments") or shlex.split(entry["command"])
output_index = command.index("-o")
with tempfile.TemporaryDirectory(prefix="lunakit-observer-symbols-") as directory:
    source, obj = Path(directory) / "test.cpp", Path(directory) / "test.o"
    source.write_text('#include "camera/ObserverArrowScratch.h"\n'
                      'bool check(ObserverArrowScratch& s, const void* h, unsigned n) { '
                      'ObserverArrowScratch::Access a(s,h); '
                      'ObserverArrowScratch::Access::Part p(a,h,n,512); return p && p.ring(); }\n')
    subprocess.run(command[:output_index] + ["-c", str(source), "-o", str(obj)],
                   cwd=entry["directory"], check=True)
    symbols = subprocess.run(["llvm-nm", "--undefined-only", str(obj)], text=True,
                             capture_output=True, check=True).stdout
    unexpected = [line for line in symbols.splitlines() if line.strip() and line.split()[-1] != "memset"]
    if unexpected:
        raise SystemExit("unexpected private Arrow scratch dependency: " + ", ".join(unexpected))
    source.write_text('#include "camera/ObserverCameraInput.h"\n'
                      'ObserverCameraInput test;\n'
                      'al::ICameraInput* get() { return &test; }\n')
    subprocess.run(command[:output_index] + ["-c", str(source), "-o", str(obj)],
                   cwd=entry["directory"], check=True)
    symbols = subprocess.run(["llvm-nm", "--undefined-only", str(obj)], text=True,
                             capture_output=True, check=True).stdout
    # The neutral gyro override should not import the game's static axis symbols.
    for axis in ("ex", "ey", "ez"):
        if f"_ZN4sead7Vector3IfE2{axis}E" in symbols:
            raise SystemExit(f"unexpected axis-symbol dependency: {axis}")
    source.write_text('#include "camera/ScopedObserverCameraDraw.h"\n'
                      'void check(sead::LookAtCamera& c, al::Projection& p, al::Projection& b, '
                      'const al::Projection& q, const al::SceneCameraInfo& scene) { ScopedObserverCameraDraw::Pose v{}; '
                      'ScopedObserverCameraDraw::Backup backup(b); '
                      'ScopedObserverCameraDraw s(scene,c,p,backup,v,q); asm volatile("" ::: "memory"); }\n')
    subprocess.run(command[:output_index] + ["-c", str(source), "-o", str(obj)],
                   cwd=entry["directory"], check=True)
    symbols = subprocess.run(["llvm-nm", "--undefined-only", str(obj)], text=True,
                             capture_output=True, check=True).stdout
    if "_ZN4sead21PerspectiveProjectionD1Ev" in symbols:
        raise SystemExit("unexpected PerspectiveProjection destructor dependency")
    source.write_text('#include "camera/ObserverDrawCopy.h"\n'
                      'bool check(const al::SceneCameraInfo& s, sead::LookAtCamera& c, '
                      'const ObserverDrawPose& p) { return applyObserverDrawCopy(s,c,p); }\n')
    subprocess.run(command[:output_index] + ["-c", str(source), "-o", str(obj)],
                   cwd=entry["directory"], check=True)
    symbols = subprocess.run(["llvm-nm", "--undefined-only", str(obj)], text=True,
                             capture_output=True, check=True).stdout
    if symbols.strip():
        raise SystemExit("unexpected private draw-pose dependency: " + symbols.strip())
    source.write_text('#include "camera/ObserverDrawSite.h"\n'
                      'ObserverDrawSiteStatus check(const unsigned char* id, const unsigned char* text, '
                      'std::size_t len, std::uintptr_t hook) '
                      '{ return ObserverDrawSite::check(id,16,text,len,hook); }\n')
    subprocess.run(command[:output_index] + ["-c", str(source), "-o", str(obj)],
                   cwd=entry["directory"], check=True)
    symbols = subprocess.run(["llvm-nm", "--undefined-only", str(obj)], text=True,
                             capture_output=True, check=True).stdout
    if symbols.strip():
        raise SystemExit("unexpected draw-site guard dependency: " + symbols.strip())
    source.write_text('#include "camera/ObserverDrawMailbox.h"\n'
                      'bool write(ObserverDrawMailbox& m, const ObserverDrawMailbox::Snapshot& s) '
                      '{ return m.tryPublish(s); }\n'
                      'bool read(ObserverDrawMailbox& m, unsigned long long g, ObserverDrawMailbox::Snapshot& s) '
                      '{ return m.tryRead(g,s); }\n')
    subprocess.run(command[:output_index] + ["-c", str(source), "-o", str(obj)],
                   cwd=entry["directory"], check=True)
    symbols = subprocess.run(["llvm-nm", "--undefined-only", str(obj)], text=True,
                             capture_output=True, check=True).stdout
    if symbols.strip():
        raise SystemExit("unexpected observer mailbox dependency: " + symbols.strip())
    source.write_text('#include "camera/ObserverDiagnosticLease.h"\n'
                      'bool check(ObserverDiagnosticLease& g, unsigned& epoch) { '
                      'if (!g.tryStart(epoch)) return false; '
                      'if (g.tryAcquire(epoch)) g.release(epoch); '
                      'return g.tryQuiesce(epoch) && g.tryRetire(epoch); }\n')
    subprocess.run(command[:output_index] + ["-c", str(source), "-o", str(obj)],
                   cwd=entry["directory"], check=True)
    symbols = subprocess.run(["llvm-nm", "--undefined-only", str(obj)], text=True,
                             capture_output=True, check=True).stdout
    if symbols.strip():
        raise SystemExit("unexpected diagnostic lease dependency: " + symbols.strip())
    source.write_text('#include "camera/ObserverPrivateInput.h"\n'
                      'ObserverPrivateInputStatus check(al::CameraDirector* a, al::CameraDirector* b, '
                      'al::CameraPoserSceneInfo* s, al::ICameraInput* i, ObserverSetViewInput f) '
                      '{ return ObserverPrivateInput::install(a,b,s,i,f); }\n')
    subprocess.run(command[:output_index] + ["-c", str(source), "-o", str(obj)],
                   cwd=entry["directory"], check=True)
    symbols = subprocess.run(["llvm-nm", "--undefined-only", str(obj)], text=True,
                             capture_output=True, check=True).stdout
    if symbols.strip():
        raise SystemExit("unexpected private input dependency: " + symbols.strip())
    source.write_text('#include "camera/ObserverPrivateScene.h"\n'
                      'ObserverPrivateInputStatus check(al::CameraDirector* a, al::CameraDirector* b, '
                      'al::CameraPoserSceneInfo* s, al::CameraInputHolder* h, al::ICameraInput* i, '
                      'ObserverSetViewInput f, al::CollisionDirector* c) { return prepareObserverPrivateScene(a,b,s,h,i,f,c); }\n')
    subprocess.run(command[:output_index] + ["-c", str(source), "-o", str(obj)],
                   cwd=entry["directory"], check=True)
    symbols = subprocess.run(["llvm-nm", "--undefined-only", str(obj)], text=True,
                             capture_output=True, check=True).stdout
    if symbols.strip():
        raise SystemExit("unexpected private scene dependency: " + symbols.strip())
    source.write_text('#include "camera/ObserverPrivateNative.h"\n'
                      'ObserverPrivateNativeStatus check(const unsigned char* id, const unsigned char* text, '
                      'std::size_t len, ObserverPrivateNativeFunctions& f) '
                      '{ return resolveObserverPrivateNative(id,16,true,text,len,f); }\n')
    subprocess.run(command[:output_index] + ["-c", str(source), "-o", str(obj)],
                   cwd=entry["directory"], check=True)
    symbols = subprocess.run(["llvm-nm", "--undefined-only", str(obj)], text=True,
                             capture_output=True, check=True).stdout
    unexpected = [line for line in symbols.splitlines() if line.strip() and line.split()[-1] != "memcmp"]
    if unexpected:
        raise SystemExit("unexpected private native resolver dependency: " + ", ".join(unexpected))
    source.write_text('#include "camera/ObserverPrivateClone.h"\n'
                      'ObserverPrivateCloneResult check(al::CameraDirector* d, const ObserverPrivateNativeFunctions& f, '
                      'ObserverPrivateAllocate a, void* ctx, al::CollisionDirector* c) '
                      '{ return createObserverPrivateClone(d,f,a,ctx,nullptr,c); }\n')
    subprocess.run(command[:output_index] + ["-c", str(source), "-o", str(obj)],
                   cwd=entry["directory"], check=True)
    symbols = subprocess.run(["llvm-nm", "--undefined-only", str(obj)], text=True,
                             capture_output=True, check=True).stdout
    # Constructing ObserverCameraInput emits C++ RTTI vtable references. The
    # final module must supply both locally; they must not become game imports.
    rtti = {"_ZTVN10__cxxabiv117__class_type_infoE", "_ZTVN10__cxxabiv120__si_class_type_infoE"}
    unexpected = [line for line in symbols.splitlines() if line.strip() and line.split()[-1] not in {"strcmp", "memcmp"} | rtti]
    if unexpected:
        raise SystemExit("unexpected private clone dependency: " + ", ".join(unexpected))
    final_symbols = subprocess.run(["llvm-nm", "--defined-only", str(Path(entry["directory"]) / "smo-lunakit.nss")],
                                   text=True, capture_output=True, check=True).stdout
    defined = {line.split()[-1] for line in final_symbols.splitlines() if line.split()}
    if not rtti <= defined:
        raise SystemExit("C++ RTTI vtables are not defined in the built module")
    source.write_text('#include "camera/ObserverPreparedClone.h"\n'
                      'bool put(ObserverPreparedClone& s, const al::Scene* scene, al::CameraTicket* t, '
                      'std::uint64_t g, const ObserverCloneRequest& r) { return s.publish(scene,t,g,r); }\n'
                      'al::CameraTicket* get(ObserverPreparedClone& s, const al::Scene* scene, '
                      'const ObserverCloneRequest& r) { return s.get(scene,r); }\n')
    subprocess.run(command[:output_index] + ["-c", str(source), "-o", str(obj)],
                   cwd=entry["directory"], check=True)
    symbols = subprocess.run(["llvm-nm", "--undefined-only", str(obj)], text=True,
                             capture_output=True, check=True).stdout
    if symbols.strip():
        raise SystemExit("unexpected prepared clone handoff dependency: " + symbols.strip())
    source.write_text('#include "camera/ObserverPrivateCollisionNative.h"\n#include <cstddef>\n'
                      'static_assert(sizeof(al::CollisionDirector)==0x58);\n'
                      'static_assert(sizeof(al::ExecuteDirector)==0x30);\n'
                      'static_assert(__builtin_offsetof(al::CollisionDirector,mActivePartsKeeper)==0x8);\n'
                      'static_assert(__builtin_offsetof(al::CollisionDirector,mStrikeArrowHitInfos)==0x30);\n'
                      'static_assert(__builtin_offsetof(al::ExecuteDirector,mUpdateTableCount)==0xc);\n'
                      'static_assert(__builtin_offsetof(al::ExecuteDirector,mDrawTableCount)==0x18);\n'
                      'ObserverPrivateCollisionNativeStatus check(const unsigned char* id,const unsigned char* text, '
                      'std::size_t len, ObserverPrivateCollisionNativeFunctions& f) '
                      '{ return ObserverPrivateCollisionNative::resolve(id,16,true,text,len,f); }\n')
    subprocess.run(command[:output_index] + ["-c", str(source), "-o", str(obj)],
                   cwd=entry["directory"], check=True)
    symbols = subprocess.run(["llvm-nm", "--undefined-only", str(obj)], text=True,
                             capture_output=True, check=True).stdout
    unexpected = [line for line in symbols.splitlines() if line.strip() and line.split()[-1] != "memcmp"]
    if unexpected:
        raise SystemExit("unexpected private collision resolver dependency: " + ", ".join(unexpected))
    source.write_text('#include "camera/ObserverPrivateCollision.h"\n'
                      'ObserverPrivateCollisionResult check(const al::CollisionDirector* d, '
                      'const ObserverPrivateCollisionNativeFunctions& f, ObserverPrivateCollisionAllocate a, void* c) '
                      '{ return createObserverPrivateCollision(d,f,a,c); }\n')
    subprocess.run(command[:output_index] + ["-c", str(source), "-o", str(obj)],
                   cwd=entry["directory"], check=True)
    symbols = subprocess.run(["llvm-nm", "--undefined-only", str(obj)], text=True,
                             capture_output=True, check=True).stdout
    if symbols.strip():
        raise SystemExit("unexpected private collision creation dependency: " + symbols.strip())
    source.write_text('#include "camera/ObserverCollisionCandidateCollector.h"\n'
                      'ObserverCollisionCandidateCollector<128> candidates;\n'
                      'sead::IDelegate1<al::CollisionParts*>* get() { return &candidates; }\n')
    subprocess.run(command[:output_index] + ["-c", str(source), "-o", str(obj)],
                   cwd=entry["directory"], check=True)
    symbols = subprocess.run(["llvm-nm", "--undefined-only", str(obj)], text=True,
                             capture_output=True, check=True).stdout
    unexpected = [line for line in symbols.splitlines() if line.strip() and line.split()[-1] not in rtti]
    if unexpected:
        raise SystemExit("unexpected collision collector dependency: " + ", ".join(unexpected))
    source.write_text('#include "al/Library/Collision/CollisionParts.h"\n'
                      'static_assert(__builtin_offsetof(al::CollisionParts,mConnectedSensor)==0x138);\n'
                      'static_assert(__builtin_offsetof(al::CollisionParts,mSpecialPurpose)==0x140);\n'
                      'static_assert(__builtin_offsetof(al::CollisionParts,mIsValidatedByUser)==0x168);\n'
                      'static_assert(__builtin_offsetof(al::CollisionParts,mIsValidatedBySystem)==0x169);\n')
    subprocess.run(command[:output_index] + ["-c", str(source), "-o", str(obj)],
                   cwd=entry["directory"], check=True)
    source.write_text('#include "camera/ObserverCameraPartsFilter.h"\n'
                      'ObserverCameraPartsFilter filter;\n'
                      'al::CollisionPartsFilterBase* get() { return &filter; }\n')
    subprocess.run(command[:output_index] + ["-c", str(source), "-o", str(obj)],
                   cwd=entry["directory"], check=True)
    symbols = subprocess.run(["llvm-nm", "--undefined-only", str(obj)], text=True,
                             capture_output=True, check=True).stdout
    unexpected = [line for line in symbols.splitlines() if line.strip() and line.split()[-1] not in rtti | {"strcmp"}]
    if unexpected:
        raise SystemExit("unexpected camera collision filter dependency: " + ", ".join(unexpected))
    source.write_text('#include "camera/ObserverSceneTraceSite.h"\n'
                      'ObserverSceneTraceSite::Status check(const unsigned char* id,const unsigned char* bytes, '
                      'std::size_t n,const ObserverSceneTraceSite::Target* targets) '
                      '{ return ObserverSceneTraceSite::check(id,16,true,bytes,n,targets); }\n')
    subprocess.run(command[:output_index] + ["-c", str(source), "-o", str(obj)],
                   cwd=entry["directory"], check=True)
    symbols = subprocess.run(["llvm-nm", "--undefined-only", str(obj)], text=True,
                             capture_output=True, check=True).stdout
    unexpected = [line for line in symbols.splitlines() if line.strip() and line.split()[-1] != "memcmp"]
    if unexpected:
        raise SystemExit("unexpected scene trace site dependency: " + ", ".join(unexpected))
    source.write_text('#include "camera/ObserverPhaseTraceSite.h"\n'
                      'ObserverPhaseTraceSite::Status check(const unsigned char* id,const unsigned char* text, '
                      'std::size_t n,const unsigned char* data,std::size_t dn,std::size_t off, '
                      'const ObserverPhaseTraceSite::Target* targets) '
                      '{ return ObserverPhaseTraceSite::check(id,16,true,text,n,data,dn,off,targets); }\n')
    subprocess.run(command[:output_index] + ["-c", str(source), "-o", str(obj)],
                   cwd=entry["directory"], check=True)
    symbols = subprocess.run(["llvm-nm", "--undefined-only", str(obj)], text=True,
                             capture_output=True, check=True).stdout
    unexpected = [line for line in symbols.splitlines() if line.strip() and line.split()[-1] != "memcmp"]
    if unexpected:
        raise SystemExit("unexpected phase trace site dependency: " + ", ".join(unexpected))
    source.write_text('#include "camera/ObserverPhaseTrace.h"\n'
                      'ObserverPhaseTrace trace;\n'
                      'void update(void* s,void* p,const float* c,float r,std::uintptr_t t,std::uint64_t tick) {'
                      'auto f=trace.begin(s,t,tick); '
                      'trace.cameraPose(p,c,c,c,c,c,c,c,true,t,tick); '
                      'auto u=trace.colliderBegin(p,c,c,t,tick); '
                      'trace.director(ObserverPhaseTrace::Event::CameraExecuteBegin,p,t,tick); '
                      'auto q=trace.sphere(p,c,r,t,tick); trace.sphereResult(p,t,tick,q); '
                      'trace.colliderEnd(p,t,tick,u); '
                      'trace.end(s,t,tick,f); }\n')
    subprocess.run(command[:output_index] + ["-c", str(source), "-o", str(obj)],
                   cwd=entry["directory"], check=True)
    symbols = subprocess.run(["llvm-nm", "--undefined-only", str(obj)], text=True,
                             capture_output=True, check=True).stdout
    if symbols.strip():
        raise SystemExit("unexpected phase trace dependency: " + symbols.strip())
    source.write_text('#include "camera/ObserverSphereTraceSite.h"\n'
                      'ObserverSphereTraceSite::Status check(const unsigned char* id,const unsigned char* text, '
                      'std::size_t n,std::uintptr_t callback) '
                      '{ return ObserverSphereTraceSite::check(id,16,true,text,n,callback,callback,callback); }\n')
    subprocess.run(command[:output_index] + ["-c", str(source), "-o", str(obj)],
                   cwd=entry["directory"], check=True)
    symbols = subprocess.run(["llvm-nm", "--undefined-only", str(obj)], text=True,
                             capture_output=True, check=True).stdout
    unexpected = [line for line in symbols.splitlines() if line.strip() and line.split()[-1] != "memcmp"]
    if unexpected:
        raise SystemExit("unexpected sphere trace site dependency: " + ", ".join(unexpected))
    source.write_text('#include "camera/ObserverSceneTrace.h"\n'
                      'using T=ObserverSceneTrace<128>; T trace;\n'
                      'void put(void* scene,std::uintptr_t thread,std::uint64_t tick) '
                      '{ trace.record(T::Event::MovementBegin,scene,thread,tick); }\n'
                      'bool get(std::uint64_t seq,std::uint64_t session,T::Record& out) '
                      '{ return trace.read(seq,session,out); }\n')
    subprocess.run(command[:output_index] + ["-c", str(source), "-o", str(obj)],
                   cwd=entry["directory"], check=True)
    symbols = subprocess.run(["llvm-nm", "--undefined-only", str(obj)], text=True,
                             capture_output=True, check=True).stdout
    if symbols.strip():
        raise SystemExit("unexpected scene trace dependency: " + symbols.strip())
    source.write_text('#include "camera/ObserverPhysicalInput.h"\n'
                      'void sample(ObserverCameraInput& i) { sampleObserverPhysicalInput(i); }\n')
    subprocess.run(command[:output_index] + ["-c", str(source), "-o", str(obj)],
                   cwd=entry["directory"], check=True)
    symbols = subprocess.run(["llvm-nm", "--undefined-only", str(obj)], text=True,
                             capture_output=True, check=True).stdout
    unexpected = [line for line in symbols.splitlines() if line.strip() and not line.split()[-1].startswith("_ZN11InputHelper")]
    if unexpected:
        raise SystemExit("unexpected physical input dependency: " + ", ".join(unexpected))
    source.write_text('#include "camera/ObserverCameraPreflight.h"\n'
                      'ObserverCameraPreflight check(const al::CameraDirector* p) '
                      '{ return checkObserverCameraPreflight(p,true); }\n')
    subprocess.run(command[:output_index] + ["-c", str(source), "-o", str(obj)],
                   cwd=entry["directory"], check=True)
    symbols = subprocess.run(["llvm-nm", "--undefined-only", str(obj)], text=True,
                             capture_output=True, check=True).stdout
    unexpected = [line for line in symbols.splitlines() if line.strip() and line.split()[-1] != "strcmp"]
    if unexpected:
        raise SystemExit("unexpected preflight dependency: " + ", ".join(unexpected))
    source.write_text('#include "camera/ScopedObserverViewInfo.h"\n#include <new>\n'
                      'al::CameraViewInfo* copy(void* p,const al::CameraViewInfo& v) '
                      '{ return new (p) al::CameraViewInfo(v); }\n'
                      'void check(al::CameraPoseUpdater& u,const al::SceneCameraInfo& s,al::CameraViewInfo& v) '
                      '{ ScopedObserverViewInfo x(u,s,v); asm volatile("" ::: "memory"); }\n')
    subprocess.run(command[:output_index] + ["-c", str(source), "-o", str(obj)],
                   cwd=entry["directory"], check=True)
    symbols = subprocess.run(["llvm-nm", "--undefined-only", str(obj)], text=True,
                             capture_output=True, check=True).stdout
    if symbols.strip():
        raise SystemExit("unexpected private view dependency: " + symbols.strip())
    source.write_text('#include "camera/ObserverCameraClone.h"\n'
                      'ObserverCameraCloneResult check(al::CameraDirector* d, ObserverNativeCameraCreate f, '
                      'al::CameraDirector* p, const al::ICameraInput* i) '
                      '{ return createObserverCameraClone(d,true,f,p,i); }\n')
    subprocess.run(command[:output_index] + ["-c", str(source), "-o", str(obj)],
                   cwd=entry["directory"], check=True)
    symbols = subprocess.run(["llvm-nm", "--undefined-only", str(obj)], text=True,
                             capture_output=True, check=True).stdout
    unexpected = [line for line in symbols.splitlines() if line.strip() and line.split()[-1] != "strcmp"]
    if unexpected:
        raise SystemExit("unexpected native-camera clone dependency: " + ", ".join(unexpected))
    source.write_text('#include "camera/ObserverCloneRequest.h"\nObserverCloneRequest request;\n'
                      'void check() { request.resetForScene(&request); request.request(&request); '
                      'std::uint64_t g=0; request.consume(&request,&g); request.markAttempted(&request,g); }\n')
    subprocess.run(command[:output_index] + ["-c", str(source), "-o", str(obj)],
                   cwd=entry["directory"], check=True)
    symbols = subprocess.run(["llvm-nm", "--undefined-only", str(obj)], text=True,
                             capture_output=True, check=True).stdout
    if symbols.strip():
        raise SystemExit("unexpected clone request dependency: " + symbols.strip())
print("PASS: target observer helpers avoid the checked game symbol imports")
