#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>

// Streaming SHA-256; no allocations or SDK imports.
class Sha256 {
public:
    using Digest = std::array<std::uint8_t, 32>;

    void update(const void* input, std::size_t size) {
        auto* bytes = static_cast<const std::uint8_t*>(input);
        mBytes += size;
        while (size) {
            const auto count = std::min(size, sizeof(mBlock) - mUsed);
            std::memcpy(mBlock + mUsed, bytes, count);
            mUsed += count;
            bytes += count;
            size -= count;
            if (mUsed == sizeof(mBlock)) {
                transform();
                mUsed = 0;
            }
        }
    }

    Digest finish() {
        const std::uint64_t bits = mBytes * 8;
        mBlock[mUsed++] = 0x80;
        if (mUsed > 56) {
            std::memset(mBlock + mUsed, 0, sizeof(mBlock) - mUsed);
            transform();
            mUsed = 0;
        }
        std::memset(mBlock + mUsed, 0, 56 - mUsed);
        for (unsigned i = 0; i < 8; ++i)
            mBlock[63 - i] = static_cast<std::uint8_t>(bits >> (8 * i));
        transform();
        Digest result;
        for (unsigned i = 0; i < result.size(); ++i)
            result[i] = static_cast<std::uint8_t>(mState[i / 4] >> (24 - 8 * (i % 4)));
        return result;
    }

private:
    static std::uint32_t rotate(std::uint32_t value, unsigned count) { return (value >> count) | (value << (32 - count)); }

    void transform() {
        static constexpr std::uint32_t constants[] = {
            0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
            0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
            0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
            0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
            0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
            0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
            0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
            0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};
        std::uint32_t words[64];
        for (unsigned i = 0; i < 16; ++i) {
            const auto* p = mBlock + i * 4;
            words[i] = (std::uint32_t(p[0]) << 24) | (std::uint32_t(p[1]) << 16) | (std::uint32_t(p[2]) << 8) | p[3];
        }
        for (unsigned i = 16; i < 64; ++i) {
            const auto x = words[i - 15], y = words[i - 2];
            words[i] = words[i - 16] + (rotate(x, 7) ^ rotate(x, 18) ^ (x >> 3)) + words[i - 7]
                     + (rotate(y, 17) ^ rotate(y, 19) ^ (y >> 10));
        }
        auto a = mState[0], b = mState[1], c = mState[2], d = mState[3];
        auto e = mState[4], f = mState[5], g = mState[6], h = mState[7];
        for (unsigned i = 0; i < 64; ++i) {
            const auto t1 = h + (rotate(e, 6) ^ rotate(e, 11) ^ rotate(e, 25)) + ((e & f) ^ (~e & g)) + constants[i] + words[i];
            const auto t2 = (rotate(a, 2) ^ rotate(a, 13) ^ rotate(a, 22)) + ((a & b) ^ (a & c) ^ (b & c));
            h = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
        }
        mState[0] += a; mState[1] += b; mState[2] += c; mState[3] += d;
        mState[4] += e; mState[5] += f; mState[6] += g; mState[7] += h;
    }

    std::uint32_t mState[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    std::uint64_t mBytes = 0;
    std::uint8_t mBlock[64] = {};
    std::size_t mUsed = 0;
};
