#include "helpers/FileMonitor.h"

#include "nn/fs/fs_directories.h"

#include <algorithm>
#include <cstring>

FileMonitor::~FileMonitor() { close(); }

void FileMonitor::suspend() {
    mManual = false;
    mPhase = mDirectoryOpen ? Phase::Abort : Phase::Wait;
    mNextScan = 0;
    mPendingValid = false;
}

void FileMonitor::requestRefresh() {
    suspend();
    mManual = true;
}

bool FileMonitor::copyEntries(nn::fs::DirectoryEntry*& entries, s64& count) const {
    const auto n = mBaseline.size();
    constexpr auto cost = sizeof(nn::fs::DirectoryEntry) + sizeof(bool);
    if (n > SIZE_MAX / cost || (n && mAllocationCheck && !mAllocationCheck(n * cost, mAllocationContext)))
        return false;
    entries = n ? new nn::fs::DirectoryEntry[n]{} : nullptr;
    if (n && !entries)
        return false;
    count = n;
    for (const auto& file : mBaseline) {
        auto& entry = entries[file.order];
        std::memcpy(entry.mName, file.name.c_str(), file.name.size() + 1);
        entry.mFileSize = file.size;
    }
    return true;
}

void FileMonitor::close() {
    if (mDirectoryOpen)
        nn::fs::CloseDirectory(mDirectory);
    mDirectoryOpen = false;
}

FileMonitor::Result FileMonitor::fail(double now) {
    mManual = false;
    mPhase = mDirectoryOpen ? Phase::Abort : Phase::Wait;
    mNextScan = now + 1.0;
    mPendingValid = false;
    return Result::Idle;
}

FileMonitor::Result FileMonitor::complete(double now) {
    mPhase = Phase::Wait;
    if (!mBaseline.empty())
        mCursor = (mCursor + 4) % mBaseline.size();
    mTimestampUnavailable = mScanTimeUnavailable;
    mScan.resize(mCount);
    std::sort(mScan.begin(), mScan.end(), [](const File& a, const File& b) { return a.name < b.name; });
    if (!mInitialized || mManual) {
        mManual = false;
        mPendingValid = false;
        mBaseline.swap(mScan);
        mInitialized = true;
        return Result::BaselineReady;
    }
    if (mScan == mBaseline) {
        mPendingValid = false;
        return Result::Working;
    }
    if (!mPendingValid || mScan != mPending) {
        mPending.swap(mScan);
        mPendingValid = true;
        return Result::Working;
    }
    bool listChanged = mScan.size() != mBaseline.size();
    for (std::size_t i = 0; !listChanged && i < mScan.size(); ++i)
        listChanged = mScan[i].name != mBaseline[i].name || mScan[i].size != mBaseline[i].size;
    mBaseline.swap(mScan);
    mPendingValid = false;
    return listChanged ? Result::ListChanged : Result::MetadataChanged;
}

FileMonitor::Result FileMonitor::step(double now) {
    switch (mPhase) {
    case Phase::Abort:
        close();
        mPhase = Phase::Wait;
        return Result::Idle;
    case Phase::Wait:
        if (now < mNextScan)
            return Result::Idle;
        if (nn::fs::OpenDirectory(&mDirectory, mPath, nn::fs::OpenDirectoryMode_File).IsFailure())
            return fail(now);
        mNextScan = now + 1.0;
        mDirectoryOpen = true;
        mCount = 0;
        mScanTimeUnavailable = false;
        mPhase = Phase::Entry;
        break;
    case Phase::Entry: {
        s64 count = 0;
        if (nn::fs::ReadDirectory(&count, &mEntry, mDirectory, 1).IsFailure())
            return fail(now);
        if (count == 0) {
            mPhase = Phase::CloseDirectory;
            break;
        }
        if (count != 1 || mEntry.mFileSize < 0 || !std::memchr(mEntry.mName, 0, sizeof(mEntry.mName)))
            return fail(now);
        std::size_t reserve = mScan.capacity();
        std::size_t allocation = 0;
        if (mCount == reserve) {
            if (reserve > mScan.max_size() / 2)
                return fail(now);
            reserve = std::max(std::size_t(1), reserve * 2);
            allocation = reserve * sizeof(File);
        }
        const auto nameSize = std::strlen(mEntry.mName);
        const auto nameCapacity = mCount < mScan.size() ? mScan[mCount].name.capacity() : std::string().capacity();
        if (nameSize > nameCapacity)
            allocation += 2 * (nameSize + 1);
        const auto pathSize = std::strlen(mPath) + 1 + nameSize;
        if (pathSize > mFilePath.capacity())
            allocation += 2 * (pathSize + 1);
        // Check only on growth; unchanged scans reuse all existing storage.
        if (allocation && mAllocationCheck && !mAllocationCheck(allocation + 256, mAllocationContext))
            return fail(now);
        mScan.reserve(reserve);
        if (mCount == mScan.size())
            mScan.emplace_back();
        mScan[mCount].name = mEntry.mName;
        mFilePath.reserve(pathSize);
        auto& file = mScan[mCount];
        file.order = mCount;
        file.size = mEntry.mFileSize;
        // Rotate over sorted names, independent of directory enumeration order.
        // Recheck a pending timestamp before accepting a stable change.
        auto find = [&](const auto& files) {
            return std::lower_bound(files.begin(), files.end(), file.name,
                                    [](const File& a, const auto& name) { return a.name < name; });
        };
        auto old = find(mBaseline);
        if (old != mBaseline.end() && old->name == file.name && old->size == file.size &&
            (old - mBaseline.begin() + mBaseline.size() - mCursor % mBaseline.size()) % mBaseline.size() >= 4) {
            auto pending = find(mPending);
            if (!mPendingValid || pending == mPending.end() || pending->name != file.name || *pending == *old) {
                file.modified = old->modified;
                file.timeKnown = old->timeKnown;
                mScanTimeUnavailable |= !file.timeKnown;
                ++mCount;
                break;
            }
        }
        mFilePath.assign(mPath).append("/").append(mEntry.mName);
        mPhase = Phase::Timestamp;
        break;
    }
    case Phase::Timestamp: {
        std::uint64_t modified = 0;
        const auto result = mTimestampRead ? mTimestampRead(mFilePath.c_str(), modified) : TimeResult::Unavailable;
        if (result == TimeResult::Failed) {
            mTimestampUnavailable = true;
            return fail(now);
        }
        auto& file = mScan[mCount++];
        file.timeKnown = result == TimeResult::Known;
        file.modified = file.timeKnown ? modified : 0;
        mScanTimeUnavailable |= !file.timeKnown;
        mPhase = Phase::Entry;
        break;
    }
    case Phase::CloseDirectory:
        nn::fs::CloseDirectory(mDirectory);
        mDirectoryOpen = false;
        return complete(now);
    }
    return Result::Working;
}
