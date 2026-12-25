#pragma once

#include "compat/GameVersion.h"

#include <span>

namespace compat {

enum class Kind : uint8_t { Reference, Fixed, Branch, Pair, Text, Sdk, StageSize };

struct PatchSite {
    Kind kind;
    uint32_t offset100, original100;
    uint32_t offset130, original130;
    uint32_t replacement130; // B/BL opcode only until the final target is known
    uint32_t secondOriginal = 0; // Pair only, common to both versions
    uint32_t secondReplacement130 = 0;
};

// Indexed by L2 line minus 2. Zero offset means no fixed site in main.
// Text has the same 24 original bytes on both versions, including NUL.
extern const PatchSite patchSites[125];
inline constexpr char moonRefreshOriginal[] = "///////////////////////";

// Boot only. Use Hakkun's trampoline installer separately for hooks needing orig.
// Branch targets are absolute addresses. Data and reference rows are never patched.
[[nodiscard]] bool applyPatch130(unsigned l2Line, uintptr_t target = 0,
                                 GameVersion version = gameVersion());
// Points each BL row from l2Line on at its callback, on 1.0.0 or 1.3.0. Reference rows take
// callback 0 and are only checked. Writes nothing unless every row matches; undone on failure.
[[nodiscard]] bool replaceCalls(unsigned l2Line, std::span<const uintptr_t> callbacks,
                                GameVersion version = gameVersion());
// Address of a Reference row's function in the running main.
[[nodiscard]] uintptr_t mainFunction(unsigned l2Line, GameVersion version = gameVersion());
// Address of a Reference row's function after checking its entry and any audio branch signature.
[[nodiscard]] uintptr_t verifiedMainFunction(unsigned l2Line, GameVersion version = gameVersion());
[[nodiscard]] bool expandStageScene130(GameVersion version = gameVersion());

} // namespace compat
