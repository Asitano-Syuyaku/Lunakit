#pragma once

#include "nn/fs/fs_types.h"

#include <string>
#include <vector>

#include "helpers/Sha256.h"

// Incremental directory scan; each file chunk is opened, read and closed in one step.
class FileMonitor {
public:
    enum class Result { Idle, Working, Read, BaselineReady, ContentChanged, ListChanged };
    using AllocationCheck = bool (*)(std::size_t bytes, void* context);

    explicit FileMonitor(const char* directory, AllocationCheck check = nullptr, void* context = nullptr)
        : mPath(directory), mAllocationCheck(check), mAllocationContext(context) {}
    ~FileMonitor();
    FileMonitor(const FileMonitor&) = delete;
    FileMonitor& operator=(const FileMonitor&) = delete;

    Result step(double now, void* buffer, std::size_t capacity);
    void suspend();

private:
    struct File {
        std::string name;
        long size = 0;
        Sha256::Digest hash{};
        bool operator==(const File&) const = default;
    };
    enum class Phase { Wait, Entry, Read, CloseDirectory };

    void close();
    Result fail(double now);
    Result complete(double now);

    const char* mPath;
    AllocationCheck mAllocationCheck;
    void* mAllocationContext;
    Phase mPhase = Phase::Wait;
    nn::fs::DirectoryHandle mDirectory{};
    nn::fs::FileHandle mFile{};
    bool mDirectoryOpen = false;
    bool mFileOpen = false;
    bool mInitialized = false;
    bool mPendingValid = false;
    double mNextScan = 0;
    nn::fs::DirectoryEntry mEntry{};
    std::string mFilePath;
    std::vector<File> mBaseline;
    std::vector<File> mPending;
    std::vector<File> mScan;
    std::size_t mCount = 0;
    long mSize = 0;
    long mOffset = 0;
    Sha256 mHash;
};
