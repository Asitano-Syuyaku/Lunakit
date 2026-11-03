#pragma once

#include <cstdint>
#include <cstring>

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
