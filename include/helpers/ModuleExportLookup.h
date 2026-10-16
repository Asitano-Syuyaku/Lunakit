#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>

// Bounded ELF64 export lookup for the optional keyboard. Do not traverse the
// RTLD's unchecked hash chains while probing a symbol that may not exist.
namespace ModuleExportLookup {
struct Range {
    uintptr_t start;
    size_t size;

    bool contains(uintptr_t address, size_t length) const {
        return address >= start && address - start <= size && length <= size - (address - start);
    }

    template <typename T>
    bool read(uintptr_t address, T& value) const {
        if (!contains(address, sizeof(T)))
            return false;
        std::memcpy(&value, reinterpret_cast<const void*>(address), sizeof(T));
        return true;
    }
};

struct Module {
    Range text, rodata, data;
    uintptr_t dynamic;
};

// ELF64 ABI structures/tags, independent of the SDK's private RoModule layout.
struct Dynamic {
    int64_t tag;
    uint64_t value;
};

struct Symbol {
    uint32_t name;
    uint8_t info, other;
    uint16_t section;
    uint64_t value, size;
};

static_assert(sizeof(Dynamic) == 16 && sizeof(Symbol) == 24);

inline uintptr_t find(const Module& module, const char* name) {
    const auto& ro = module.rodata;
    const auto relative = [&](uint64_t offset) -> uintptr_t {
        return offset <= std::numeric_limits<uintptr_t>::max() - module.text.start ? module.text.start + offset : 0;
    };
    uintptr_t symbols = 0, strings = 0, hash = 0, gnuHash = 0;
    size_t stringSize = 0, symbolSize = 0;
    bool terminated = false;
    uintptr_t at = module.dynamic;
    Dynamic entry{};
    while (ro.read(at, entry) || module.data.read(at, entry)) {
        if (entry.tag == 0) {
            terminated = true;
            break;
        }  // DT_NULL
        switch (entry.tag) {
        case 4:
            hash = relative(entry.value);
            break;  // DT_HASH
        case 5:
            strings = relative(entry.value);
            break;  // DT_STRTAB
        case 6:
            symbols = relative(entry.value);
            break;  // DT_SYMTAB
        case 10:
            stringSize = entry.value;
            break;  // DT_STRSZ
        case 11:
            symbolSize = entry.value;
            break;  // DT_SYMENT
        case 0x6ffffef5:
            gnuHash = relative(entry.value);
            break;  // DT_GNU_HASH
        }
        if (at > std::numeric_limits<uintptr_t>::max() - sizeof(Dynamic))
            return 0;
        at += sizeof(Dynamic);
    }
    if (!terminated || symbolSize != sizeof(Symbol) || !ro.contains(symbols, sizeof(Symbol)) || !stringSize || !ro.contains(strings, stringSize))
        return 0;
    const size_t maxSymbols = (ro.size - (symbols - ro.start)) / sizeof(Symbol);
    uint32_t count = 0;
    if (hash) {
        uint32_t buckets;
        if (!ro.read(hash, buckets) || !ro.read(hash + 4, count) || !buckets || !count || uint64_t(buckets) + count > (ro.size / 4) ||
            !ro.contains(hash, 8 + (size_t(buckets) + count) * 4))
            return 0;
    } else if (gnuHash) {
        uint32_t buckets, first, bloomWords;
        if (!ro.read(gnuHash, buckets) || !ro.read(gnuHash + 4, first) || !ro.read(gnuHash + 8, bloomWords) || !buckets || !bloomWords ||
            uint64_t(bloomWords) * 8 + uint64_t(buckets) * 4 + 16 > ro.size)
            return 0;
        const size_t prefix = 16 + size_t(bloomWords) * 8 + size_t(buckets) * 4;
        if (!ro.contains(gnuHash, prefix))
            return 0;
        const uintptr_t bucketStart = gnuHash + 16 + size_t(bloomWords) * 8;
        uint32_t largest = 0;
        for (uint32_t i = 0; i < buckets; ++i) {
            uint32_t value;
            if (!ro.read(bucketStart + size_t(i) * 4, value))
                return 0;
            if (value > largest)
                largest = value;
        }
        count = first;
        if (largest >= first) {
            if (largest >= maxSymbols)
                return 0;
            uintptr_t chain = gnuHash + prefix + size_t(largest - first) * 4;
            count = largest;
            uint32_t value;
            do {
                if (count >= maxSymbols || !ro.read(chain, value))
                    return 0;
                ++count;
                chain += 4;
            } while (!(value & 1));
        }
    } else
        return 0;
    if (count > maxSymbols)
        return 0;
    const size_t length = std::strlen(name) + 1;
    for (size_t i = 0; i < count; ++i) {
        Symbol symbol;
        if (!ro.read(symbols + i * sizeof(Symbol), symbol))
            return 0;
        // Only externally visible defined functions; never call an undefined/data/IFUNC entry.
        if (!symbol.section || symbol.section == 0xfff2 || (symbol.info & 15) != 2 || ((symbol.info >> 4) != 1 && (symbol.info >> 4) != 2) ||
            ((symbol.other & 3) == 1 || (symbol.other & 3) == 2) || symbol.name >= stringSize || length > stringSize - symbol.name)
            continue;
        if (std::memcmp(reinterpret_cast<const void*>(strings + symbol.name), name, length) == 0) {
            const uintptr_t address = relative(symbol.value);
            return module.text.contains(address, 1) ? address : 0;
        }
    }
    return 0;
}
}  // namespace ModuleExportLookup
