#pragma once

#include <string_view>

template <const auto& defaults>
struct SettingKey {
    unsigned index;
    consteval SettingKey(const char* name) : index(0) {
        for (const auto& entry : defaults) {
            if (std::string_view(entry.getName()) == name)
                return;
            ++index;
        }
        __builtin_unreachable(); // Unknown literal is a compile-time error.
    }
};
