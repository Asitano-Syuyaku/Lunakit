#include "helpers/FileMonitor.h"

#include "nn/fs/fs_directories.h"
#include "nn/fs/fs_files.h"

#include <algorithm>
#include <cstring>

FileMonitor::~FileMonitor() { close(); }

void FileMonitor::suspend() {
    close();
    mPhase = Phase::Wait;
    mNextScan = 0;
    mPendingValid = false;
}

void FileMonitor::close() {
    if (mFileOpen)
        nn::fs::CloseFile(mFile);
    if (mDirectoryOpen)
        nn::fs::CloseDirectory(mDirectory);
    mFileOpen = mDirectoryOpen = false;
}

FileMonitor::Result FileMonitor::fail(double now) {
    close();
    mPhase = Phase::Wait;
    mNextScan = now + 1.0;
    mPendingValid = false;
    return Result::Idle;
}

FileMonitor::Result FileMonitor::complete(double now) {
    mPhase = Phase::Wait;
    mNextScan = now + 1.0;
    mScan.resize(mCount);
    std::sort(mScan.begin(), mScan.end(), [](const File& a, const File& b) { return a.name < b.name; });
    if (!mInitialized) {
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
    return listChanged ? Result::ListChanged : Result::ContentChanged;
}

FileMonitor::Result FileMonitor::step(double now, void* buffer, std::size_t capacity) {
    if (!buffer || !capacity)
        return Result::Idle;
    switch (mPhase) {
    case Phase::Wait:
        if (now < mNextScan)
            return Result::Idle;
        if (nn::fs::OpenDirectory(&mDirectory, mPath, nn::fs::OpenDirectoryMode_File).IsFailure())
            return fail(now);
        mDirectoryOpen = true;
        mCount = 0;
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
        if (count != 1 || !std::memchr(mEntry.mName, 0, sizeof(mEntry.mName)))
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
        mFilePath.assign(mPath).append("/").append(mEntry.mName);
        mOffset = 0;
        mHash = Sha256();
        mPhase = Phase::Read;
        break;
    }
    case Phase::Read: {
        // Do not retain a read handle between frames: FTP may need to overwrite the file.
        if (nn::fs::OpenFile(&mFile, mFilePath.c_str(), nn::fs::OpenMode_Read).IsFailure())
            return fail(now);
        mFileOpen = true;
        long size = 0;
        if (nn::fs::GetFileSize(&size, mFile).IsFailure() || size < 0 ||
            (mOffset == 0 ? size != mEntry.mFileSize : size != mSize))
            return fail(now);
        mSize = size;
        const auto bytes = std::min(static_cast<std::size_t>(mSize - mOffset), capacity);
        if (bytes && nn::fs::ReadFile(mFile, mOffset, buffer, bytes).IsFailure())
            return fail(now);
        if (nn::fs::GetFileSize(&size, mFile).IsFailure() || size != mSize)
            return fail(now);
        nn::fs::CloseFile(mFile);
        mFileOpen = false;
        mHash.update(buffer, bytes);
        mOffset += bytes;
        if (mOffset == mSize) {
            mScan[mCount].size = mSize;
            mScan[mCount++].hash = mHash.finish();
            mPhase = Phase::Entry;
        }
        return Result::Read;
    }
    case Phase::CloseDirectory:
        nn::fs::CloseDirectory(mDirectory);
        mDirectoryOpen = false;
        return complete(now);
    }
    return Result::Working;
}
