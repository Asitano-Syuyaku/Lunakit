#pragma once

#include "nn/swkbd/swkbd.h"

// Software keyboard exports are optional in the game's loaded modules. Resolve the
// whole API before calling any of it; declarations alone do not guarantee exports.
struct SoftwareKeyboard {
    decltype(&nn::swkbd::MakePreset) makePreset = nullptr;
    decltype(&nn::swkbd::ShowKeyboard) showKeyboard = nullptr;
    decltype(&nn::swkbd::GetExitReason) getExitReason = nullptr;
    decltype(&nn::swkbd::SetInitialTextUtf8) setInitialTextUtf8 = nullptr;
    decltype(&nn::swkbd::GetRequiredWorkBufferSize) getRequiredWorkBufferSize = nullptr;
    decltype(&nn::swkbd::GetRequiredStringBufferSize) getRequiredStringBufferSize = nullptr;
    const char* missingSymbol = nullptr;

    template <typename Lookup>
    bool tryResolve(const Lookup& lookup) {
        missingSymbol = nullptr;
        return bind(makePreset, "_ZN2nn5swkbd10MakePresetEPNS0_14KeyboardConfigENS0_6PresetE", lookup) &&
               bind(showKeyboard, "_ZN2nn5swkbd12ShowKeyboardEPNS0_6StringERKNS0_15ShowKeyboardArgE", lookup) &&
               bind(getExitReason, "_ZN2nn5swkbd13GetExitReasonEv", lookup) &&
               bind(setInitialTextUtf8, "_ZN2nn5swkbd18SetInitialTextUtf8EPNS0_15ShowKeyboardArgEPKc", lookup) &&
               bind(getRequiredWorkBufferSize, "_ZN2nn5swkbd25GetRequiredWorkBufferSizeEb", lookup) &&
               bind(getRequiredStringBufferSize, "_ZN2nn5swkbd27GetRequiredStringBufferSizeEv", lookup);
    }

private:
    template <typename Function, typename Lookup>
    bool bind(Function& function, const char* name, const Lookup& lookup) {
        function = reinterpret_cast<Function>(lookup(name));
        if (function)
            return true;
        missingSymbol = name;
        return false;
    }
};
