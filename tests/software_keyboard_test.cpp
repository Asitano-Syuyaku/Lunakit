// Host regression test. SDK calls below are test doubles, never linked into the mod.
#include <cassert>
#include <cstdint>
#include <cstring>
#include <string>

#include "helpers/SoftwareKeyboard.h"

namespace {
int sdkCalls = 0;

void makePreset(nn::swkbd::KeyboardConfig*, nn::swkbd::Preset) {
    ++sdkCalls;
}

int showKeyboard(nn::swkbd::String*, const nn::swkbd::ShowKeyboardArg&) {
    ++sdkCalls;
    return 0;
}

nn::applet::ExitReason getExitReason() {
    ++sdkCalls;
    return nn::applet::ExitReason::Normal;
}

void setInitialTextUtf8(nn::swkbd::ShowKeyboardArg*, const char*) {
    ++sdkCalls;
}

ulong getRequiredWorkBufferSize(bool) {
    ++sdkCalls;
    return 4096;
}

ulong getRequiredStringBufferSize() {
    ++sdkCalls;
    return 256;
}

struct Export {
    const char* name;
    uintptr_t address;
};

const Export exports[] = {
    {"_ZN2nn5swkbd10MakePresetEPNS0_14KeyboardConfigENS0_6PresetE", reinterpret_cast<uintptr_t>(&makePreset)},
    {"_ZN2nn5swkbd12ShowKeyboardEPNS0_6StringERKNS0_15ShowKeyboardArgE", reinterpret_cast<uintptr_t>(&showKeyboard)},
    {"_ZN2nn5swkbd13GetExitReasonEv", reinterpret_cast<uintptr_t>(&getExitReason)},
    {"_ZN2nn5swkbd18SetInitialTextUtf8EPNS0_15ShowKeyboardArgEPKc", reinterpret_cast<uintptr_t>(&setInitialTextUtf8)},
    {"_ZN2nn5swkbd25GetRequiredWorkBufferSizeEb", reinterpret_cast<uintptr_t>(&getRequiredWorkBufferSize)},
    {"_ZN2nn5swkbd27GetRequiredStringBufferSizeEv", reinterpret_cast<uintptr_t>(&getRequiredStringBufferSize)},
};
}  // namespace

int main() {
    SoftwareKeyboard keyboard;
    assert(sdkCalls == 0);  // No initialization-time SDK work.
    int lookups = 0;
    auto none = [&](const char*) -> uintptr_t {
        ++lookups;
        return 0;
    };
    assert(!keyboard.tryResolve(none));
    assert(lookups == 1 && sdkCalls == 0);
    assert(std::strcmp(keyboard.missingSymbol, exports[0].name) == 0);

    for (const auto& missing : exports) {
        sdkCalls = 0;
        std::string text = "previous name";
        auto lookup = [&](const char* name) -> uintptr_t {
            for (const auto& entry : exports)
                if (std::strcmp(entry.name, name) == 0)
                    return std::strcmp(name, missing.name) == 0 ? 0 : entry.address;
            assert(false);
            return 0;
        };
        // Same all-or-nothing gate as the production button. No null call or text mutation.
        if (keyboard.tryResolve(lookup)) {
            keyboard.showKeyboard(nullptr, {});
            text = "unexpected";
        }
        assert(text == "previous name" && sdkCalls == 0);
        assert(std::strcmp(keyboard.missingSymbol, missing.name) == 0);
    }

    auto all = [](const char* name) -> uintptr_t {
        for (const auto& entry : exports)
            if (std::strcmp(entry.name, name) == 0)
                return entry.address;
        assert(false);
        return 0;
    };
    assert(keyboard.tryResolve(all));
    assert(keyboard.missingSymbol == nullptr && sdkCalls == 0);
    nn::swkbd::ShowKeyboardArg args{};
    keyboard.makePreset(&args.keyboardConfig, nn::swkbd::Preset::Default);
    keyboard.setInitialTextUtf8(&args, "日本語");
    assert(keyboard.getRequiredWorkBufferSize(false) == 4096);
    assert(keyboard.getRequiredStringBufferSize() == 256);
    assert(keyboard.showKeyboard(nullptr, args) == 0);
    assert(keyboard.getExitReason() == nn::applet::ExitReason::Normal);
    assert(sdkCalls == 6);

    // A failed retry after success still reports failure; callers must not invoke stale pointers.
    assert(!keyboard.tryResolve(none));
    assert(keyboard.makePreset == nullptr);
}
