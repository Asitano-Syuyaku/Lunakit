#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>

// Storage and an admission guard for a future private native Arrow query.
// Nothing here hooks the game, performs a query, validates the caller's holder,
// or protects borrowed CollisionParts/KCL/Actor data against mutation/deletion.
// A caller must establish those separate lifetime and synchronization contracts.
class ObserverArrowScratch {
public:
    static constexpr std::uint32_t Capacity = 512;

    // Native KCHitInfo contains non-owning pointers. Their interpretation and
    // lifetime are intentionally outside this storage class.
    struct Entry {
        std::uintptr_t header;
        std::uintptr_t prism;
        std::uint32_t distanceBits;
        std::uint32_t locationBits;
    };
    struct Ring {
        Entry* entries;
        std::uint32_t capacity;
        std::uint32_t start;
        std::uint32_t count;
        std::uint32_t reserved;
    };
    static_assert(sizeof(std::uintptr_t) == 8, "native ring requires 64-bit pointers");
    static_assert(sizeof(Entry) == 0x18 && offsetof(Entry, prism) == 0x08 &&
                  offsetof(Entry, distanceBits) == 0x10 && offsetof(Entry, locationBits) == 0x14);
    static_assert(sizeof(Ring) == 0x18 && offsetof(Ring, capacity) == 0x08 &&
                  offsetof(Ring, start) == 0x0c && offsetof(Ring, count) == 0x10);

    // The holder must be independently verified as the observer's private
    // Arrow result holder and kept live for the entire use of this object.
    // There must be only one scratch/guard for that holder; separate instances
    // cannot exclude each other. The scratch must outlive every Access.
    explicit ObserverArrowScratch(const void* privateHolder) : mPrivateHolder(privateHolder) {}
    ObserverArrowScratch(const ObserverArrowScratch&) = delete;
    ObserverArrowScratch& operator=(const ObserverArrowScratch&) = delete;
    ObserverArrowScratch(ObserverArrowScratch&&) = delete;
    ObserverArrowScratch& operator=(ObserverArrowScratch&&) = delete;

    class Access {
    public:
        // Non-blocking: an active access, including same-thread reentry, fails.
        Access(ObserverArrowScratch& owner, const void* holder) {
            if (!holder || holder != owner.mPrivateHolder || owner.mBusy.test_and_set(std::memory_order_acquire))
                return;
            mOwner = &owner;
            owner.mRing = {owner.mEntries, Capacity, 0, 0, 0};
        }
        ~Access() {
            if (!mOwner) return;
            // Ring hits can contain borrowed native pointers. Remove them when
            // the caller has finished copying every result and released access.
            std::memset(mOwner->mEntries, 0, sizeof(mOwner->mEntries));
            mOwner->mRing = {mOwner->mEntries, Capacity, 0, 0, 0};
            mOwner->mBusy.clear(std::memory_order_release);
        }
        Access(const Access&) = delete;
        Access& operator=(const Access&) = delete;
        Access(Access&&) = delete;
        Access& operator=(Access&&) = delete;

        explicit operator bool() const { return mOwner && !mFailed; }

        // One Part must cover each native part query and its ring consumption.
        // The Access and its Parts are confined to one thread, and Access must
        // outlive every Part. Capacity alone does not establish query safety.
        class Part {
        public:
            Part(Access& access, const void* holder, std::uint32_t count, std::uint32_t capacity) {
                if (!access.mOwner || access.mFailed) return;
                if (access.mPartActive || holder != access.mOwner->mPrivateHolder ||
                    capacity != Capacity || count >= capacity) {
                    access.mFailed = true;
                    return;
                }
                access.mPartActive = true;
                mAccess = &access;
            }
            ~Part() { if (mAccess) mAccess->mPartActive = false; }
            Part(const Part&) = delete;
            Part& operator=(const Part&) = delete;
            Part(Part&&) = delete;
            Part& operator=(Part&&) = delete;
            explicit operator bool() const { return mAccess && !mAccess->mFailed; }
            // Do not retain this raw pointer beyond the Part's lifetime.
            Ring* ring() { return *this ? &mAccess->mOwner->mRing : nullptr; }

        private:
            Access* mAccess = nullptr;
        };

    private:
        ObserverArrowScratch* mOwner = nullptr;
        bool mFailed = false;
        bool mPartActive = false;
    };

private:
    const void* const mPrivateHolder;
    std::atomic_flag mBusy = ATOMIC_FLAG_INIT;
    Ring mRing{};
    Entry mEntries[Capacity]{};
};
