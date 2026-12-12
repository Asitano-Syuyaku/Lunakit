#pragma once

#include "nn/fs/fs_types.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// Incremental metadata-only directory scan; file contents are never opened.
class FileMonitor {
public:
    enum class Result { Idle, Working, BaselineReady, MetadataChanged, ListChanged };
    enum class TimeResult { Known, Unavailable, Failed };
    using TimestampRead = TimeResult (*)(const char* path, std::uint64_t& modified);
    using AllocationCheck = bool (*)(std::size_t bytes, void* context);

    explicit FileMonitor(const char* directory, TimestampRead timestamp = nullptr, AllocationCheck check = nullptr, void* context = nullptr)
        : mPath(directory), mTimestampRead(timestamp), mAllocationCheck(check), mAllocationContext(context) {}
    ~FileMonitor();
    FileMonitor(const FileMonitor&) = delete;
    FileMonitor& operator=(const FileMonitor&) = delete;

    bool due(double now) const { return mPhase != Phase::Wait || now >= mNextScan; }
    Result step(double now);
    bool timestampsUnavailable() const { return mTimestampUnavailable; }
    void suspend();

private:
    struct File {
        std::string name;
        s64 size = 0;
        std::uint64_t modified = 0;
        bool timeKnown = false;
        bool operator==(const File&) const = default;
    };
    enum class Phase { Wait, Entry, Timestamp, CloseDirectory };

    void close();
    Result fail(double now);
    Result complete(double now);

    const char* mPath;
    TimestampRead mTimestampRead;
    AllocationCheck mAllocationCheck;
    void* mAllocationContext;
    Phase mPhase = Phase::Wait;
    nn::fs::DirectoryHandle mDirectory{};
    bool mDirectoryOpen = false;
    bool mInitialized = false;
    bool mTimestampUnavailable = false;
    bool mScanTimeUnavailable = false;
    bool mPendingValid = false;
    double mNextScan = 0;
    nn::fs::DirectoryEntry mEntry{};
    std::string mFilePath;
    std::vector<File> mBaseline;
    std::vector<File> mPending;
    std::vector<File> mScan;
    std::size_t mCount = 0;
};
