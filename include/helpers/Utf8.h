#pragma once

#include <cstddef>
#include <cstdint>

namespace Utf8 {
// Decode complete Unicode scalar values only; never leave half of a UTF-8 sequence.
inline uint32_t next(const char*& text) {
    const auto* bytes = reinterpret_cast<const unsigned char*>(text);
    uint32_t value = bytes[0];
    int length = 1;
    uint32_t minimum = 0;
    if (value >= 0xc2 && value <= 0xdf) {
        value &= 0x1f;
        length = 2;
        minimum = 0x80;
    } else if (value >= 0xe0 && value <= 0xef) {
        value &= 0x0f;
        length = 3;
        minimum = 0x800;
    } else if (value >= 0xf0 && value <= 0xf4) {
        value &= 7;
        length = 4;
        minimum = 0x10000;
    } else if (value >= 0x80) {
        ++text;
        return 0xfffd;
    }
    for (int i = 1; i < length; ++i) {
        if ((bytes[i] & 0xc0) != 0x80) {
            ++text;
            return 0xfffd;
        }
        value = (value << 6) | (bytes[i] & 0x3f);
    }
    text += length;
    if (value < minimum || value > 0x10ffff || (value >= 0xd800 && value <= 0xdfff))
        return 0xfffd;
    return value;
}

inline void copy(char* output, size_t capacity, const char* text, size_t maxCharacters) {
    if (!capacity)
        return;
    size_t size = 0;
    if (text) {
        while (*text && maxCharacters--) {
            const char* start = text;
            const uint32_t value = next(text);
            if (value == 0xfffd)
                break;
            const size_t length = text - start;
            if (size + length >= capacity)
                break;
            for (size_t i = 0; i < length; ++i)
                output[size++] = start[i];
        }
    }
    output[size] = '\0';
}

}  // namespace Utf8
