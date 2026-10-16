#include <array>
#include <cassert>
#include <cstring>
#include <limits>

#include "helpers/ModuleExportLookup.h"

using namespace ModuleExportLookup;

struct Fixture {
    std::array<unsigned char, 4096> memory{};
    uintptr_t base = reinterpret_cast<uintptr_t>(memory.data());
    Module view{{base, 128}, {base + 128, 2048}, {base + 2304, 512}, base + 2304};

    template <typename T>
    void put(size_t offset, T value) {
        std::memcpy(memory.data() + offset, &value, sizeof value);
    }

    Fixture(bool gnu = false) {
        const Dynamic dynamic[] = {{5, 512}, {6, 256}, {10, 64}, {11, 24}, {gnu ? 0x6ffffef5 : 4, 768}, {0, 0}};
        std::memcpy(memory.data() + 2304, dynamic, sizeof dynamic);
        const char name[] = "\0keyboard_export";
        std::memcpy(memory.data() + 512, name, sizeof name);
        put(256 + 24, Symbol{1, 0x12, 0, 1, 64, 4});
        if (gnu) {
            const uint32_t header[] = {1, 1, 1, 6};
            std::memcpy(memory.data() + 768, header, sizeof header);
            put<uint64_t>(784, ~uint64_t(0));
            put<uint32_t>(792, 1);
            put<uint32_t>(796, 1);
        } else {
            const uint32_t hash[] = {1, 2, 1, 0, 0};
            std::memcpy(memory.data() + 768, hash, sizeof hash);
        }
    }
};

int main() {
    for (bool gnu : {false, true}) {
        Fixture f(gnu);
        assert(find(f.view, "keyboard_export") == f.base + 64);
        assert(find(f.view, "missing") == 0);
        assert(find(f.view, "keyboard") == 0);
        f.put(256 + 24, Symbol{1, 0x12, 0, 0, 64, 4});  // Undefined, never callable.
        assert(find(f.view, "keyboard_export") == 0);
        f.put(256 + 24, Symbol{1, 0x11, 0, 1, 64, 4});  // Data, never callable.
        assert(find(f.view, "keyboard_export") == 0);
        f.put(256 + 24, Symbol{1, 0x12, 0, 1, 4000, 4});  // Outside code.
        assert(find(f.view, "keyboard_export") == 0);
    }
    {
        Fixture f;
        f.view.dynamic = 1;
        assert(find(f.view, "keyboard_export") == 0);
    }
    {
        Fixture f;
        f.view.data.size = 5 * sizeof(Dynamic);
        assert(find(f.view, "keyboard_export") == 0);
    }
    {
        Fixture f;
        f.put(2304, Dynamic{5, std::numeric_limits<uint64_t>::max()});
        assert(find(f.view, "keyboard_export") == 0);
    }
    {
        Fixture f;
        f.put(2304 + 16, Dynamic{6, 4000});
        assert(find(f.view, "keyboard_export") == 0);
    }
    {
        Fixture f;
        f.put(2304 + 32, Dynamic{10, 10});
        assert(find(f.view, "keyboard_export") == 0);
    }
    {
        Fixture f;
        f.put<uint32_t>(768, 0);
        assert(find(f.view, "keyboard_export") == 0);
    }
    {
        Fixture f;
        f.put<uint32_t>(772, 0xffffffff);
        assert(find(f.view, "keyboard_export") == 0);
    }
    {
        Fixture f(true);
        f.put<uint32_t>(768, 0);
        assert(find(f.view, "keyboard_export") == 0);
    }
    {
        Fixture f(true);
        f.put<uint32_t>(776, 0xffffffff);
        assert(find(f.view, "keyboard_export") == 0);
    }
    {
        Fixture f(true);
        f.put<uint32_t>(792, 0xffffffff);
        assert(find(f.view, "keyboard_export") == 0);
    }
    {
        Fixture f(true);
        f.put<uint32_t>(796, 0);
        assert(find(f.view, "keyboard_export") == 0);
    }
    {
        Fixture f;
        f.put(256 + 24, Symbol{63, 0x12, 0, 1, 64, 4});
        assert(find(f.view, "keyboard_export") == 0);
    }
}
