#!/usr/bin/env python3
"""Exercise the production camera diagnostics with read-only game doubles."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = (root / "src/devgui/windows/WindowTASTools.cpp").read_text()
start = source.index("static void drawCameraDiagnostics(")
brace = source.index("{", start)
end, depth = brace + 1, 1
while depth:
    depth += (source[end] == "{") - (source[end] == "}")
    end += 1
function = source[start:end]

program = r'''
#include <cassert>
#include <cstdarg>
#include <cstdio>
#include <string>
namespace al {
struct CameraPoserFlag {bool isInvalidCollider=false;};
struct CameraPoser {const char* mPoserName=nullptr; CameraPoserFlag* mPoserFlag=nullptr;};
struct CameraTicket {CameraPoser* mPoser=nullptr; int mPriority=0;};
struct CameraViewInfo {bool isValid=false;};
struct CameraPoseUpdater {CameraTicket* mTicket=nullptr; CameraViewInfo* mViewInfo=nullptr; void* mSwitcher=nullptr;};
struct CameraInputHolder {int mInputsSize=0; void** mInputs=nullptr; void* mDefaultInput=nullptr;};
struct CameraDirector {int mCountCameraPoseUpdaters=0; CameraPoseUpdater** mPoseUpdaters=nullptr; CameraInputHolder* mInputHolder=nullptr;};
}
namespace ImGui {
std::string output;
void TextUnformatted(const char* text){output+=text;output+='\n';}
void Text(const char* format, ...){char buffer[512];va_list args;va_start(args,format);vsnprintf(buffer,sizeof(buffer),format,args);va_end(args);output+=buffer;output+='\n';}
}
'''
program += function + "\n"
program += r'''
int main(){
 drawCameraDiagnostics(nullptr);
 assert(ImGui::output.find("unavailable")!=std::string::npos);
 ImGui::output.clear();
 al::CameraDirector director;
 drawCameraDiagnostics(&director);
 assert(ImGui::output.find("View slots: 0")!=std::string::npos);
 director.mCountCameraPoseUpdaters=17;
 al::CameraPoseUpdater* views[2]{};director.mPoseUpdaters=views;
 ImGui::output.clear();drawCameraDiagnostics(&director);
 assert(ImGui::output.find("information is unavailable")!=std::string::npos);
 al::CameraPoserFlag flag{false};al::CameraPoser poser{"FollowLimit",&flag};
 al::CameraTicket ticket{&poser,9};al::CameraViewInfo info{true};
 al::CameraPoseUpdater main{&ticket,&info,&director}, other{&ticket,nullptr,nullptr};
 views[0]=&main;views[1]=&other;director.mCountCameraPoseUpdaters=2;
 void* slots[2]{nullptr,&director};al::CameraInputHolder holder{2,slots,&director};director.mInputHolder=&holder;
 ImGui::output.clear();drawCameraDiagnostics(&director);
 assert(ImGui::output.find("View 0: FollowLimit")!=std::string::npos);
 assert(ImGui::output.find("Valid: yes | Ticket priority: 9")!=std::string::npos);
 assert(ImGui::output.find("Collision disabled flag: no")!=std::string::npos);
 assert(ImGui::output.find("Input: default")!=std::string::npos);
 assert(ImGui::output.find("Input: view-specific")!=std::string::npos);
 assert(ImGui::output.find("Shares poser with view 0: yes")!=std::string::npos);
 assert(director.mPoseUpdaters==views && ticket.mPoser==&poser && !flag.isInvalidCollider);
 views[0]=nullptr;views[1]=nullptr;
 ImGui::output.clear();drawCameraDiagnostics(&director);
 assert(ImGui::output.find("View 0: unavailable")!=std::string::npos);
 assert(ImGui::output.find("View 1: unavailable")!=std::string::npos);
}
'''

with tempfile.TemporaryDirectory(prefix="lunakit-camera-diag-") as directory:
    directory = Path(directory)
    cpp, executable = directory / "test.cpp", directory / "test"
    cpp.write_text(program)
    subprocess.run(["clang++", "-std=c++20", "-g", "-fsanitize=address,undefined", str(cpp), "-o", str(executable)], check=True)
    subprocess.run([str(executable)], check=True)
print("PASS: read-only camera diagnostics, empty scenes, bounds and shared poser (ASan/UBSan)")
