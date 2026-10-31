#!/usr/bin/env python3
"""Verify the production input update reports unsuccessful controller reads."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = (root / "src/helpers/InputHelper.cpp").read_text()
start = source.index("void InputHelper::updatePadState()")
brace = source.index("{", start)
end, depth = brace + 1, 1
while depth:
    depth += (source[end] == "{") - (source[end] == "}")
    end += 1
function = source[start:end]
program = r'''
#include <cassert>
namespace nn::hid {void GetKeyboardState(int*){} void GetMouseState(int*){}}
struct DevGuiManager {static DevGuiManager* instance(){static DevGuiManager x;return &x;}bool isMenuActive(){return true;}};
struct InputHelper {
 inline static int curControllerState=7,prevControllerState=0,curKeyboardState=0,prevKeyboardState=0,curMouseState=0,prevMouseState=0;
 inline static unsigned long selectedPort=0;
 inline static bool hasControllerState=false,toggleInput=false,success=false;
 static void setIsHandheldMode(){}
 static bool tryGetContState(int* out,unsigned long){if(success)*out=42;return success;}
 static bool isHoldR(){return false;} static bool isHoldZR(){return false;} static bool isPressZL(){return false;}
 static void updatePadState();
};
'''
program += function + "\n"
program += r'''
int main(){
 InputHelper::updatePadState();assert(!InputHelper::hasControllerState && InputHelper::curControllerState==7);
 InputHelper::success=true;InputHelper::updatePadState();assert(InputHelper::hasControllerState && InputHelper::curControllerState==42);
 InputHelper::success=false;InputHelper::updatePadState();assert(!InputHelper::hasControllerState && InputHelper::curControllerState==42);
}
'''
with tempfile.TemporaryDirectory(prefix="lunakit-input-status-") as directory:
    directory = Path(directory)
    cpp, executable = directory / "test.cpp", directory / "test"
    cpp.write_text(program)
    subprocess.run(["clang++", "-std=c++20", "-g", "-fsanitize=address,undefined", str(cpp), "-o", str(executable)], check=True)
    subprocess.run([str(executable)], check=True)
print("PASS: production controller-read status tracks disconnects (ASan/UBSan)")
