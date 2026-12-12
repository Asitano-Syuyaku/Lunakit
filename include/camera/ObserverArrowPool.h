#pragma once

#include <cstdint>
#include <cstring>

// The linked memcmp compares one byte per iteration. For the 84 KiB pool
// and 12 KiB ring we only need equality. Use unaligned-safe word loads and
// a reduction so the compiler can vectorize the complete restore check.
template<std::size_t Size>
inline bool observerScratchMatches(const void* live, const unsigned char (&saved)[Size]) {
    static_assert(Size % sizeof(std::uint64_t) == 0);
    auto* bytes = static_cast<const unsigned char*>(live);
    std::uint64_t difference = 0;
    for (std::size_t i = 0; i < Size; i += sizeof(std::uint64_t)) {
        std::uint64_t a, b;
        std::memcpy(&a, bytes + i, sizeof(a));
        std::memcpy(&b, saved + i, sizeof(b));
        difference |= a ^ b;
    }
    return difference == 0;
}

// Native 1.0.0 Arrow result holder: +0x10 is the changing free-list head;
// +0x18 retains the original allocation that also owns the pointer table.
inline bool observerArrowPool(const unsigned char* holder, std::uintptr_t& allocation) {
    if (!holder) return false;
    std::uint32_t count, capacity;
    std::uintptr_t pointers, base;
    std::memcpy(&count,holder,4);
    std::memcpy(&capacity,holder+4,4);
    std::memcpy(&pointers,holder+8,8);
    std::memcpy(&base,holder+0x18,8);
    if (capacity != 512 || count > capacity || !base || base > UINTPTR_MAX-0x15000 || pointers != base+0x14000)
        return false;
    allocation = base;
    return true;
}
