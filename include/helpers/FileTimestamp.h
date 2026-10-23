#pragma once

#include "helpers/FileMonitor.h"
#include "nn/fs/fs_files.h"

namespace FileTimestamp {
using Function = decltype(&nn::fs::GetFileTimeStampForDebug);

// Kept separate from export lookup so SDK failures/unsupported timestamps are testable.
inline FileMonitor::TimeResult readWith(Function function, const char* path, std::uint64_t& modified) {
    if (!function)
        return FileMonitor::TimeResult::Unavailable;
    nn::fs::FileTimeStamp timestamp{};
    if (function(&timestamp, path).IsFailure())
        return FileMonitor::TimeResult::Failed;
    if (!timestamp.unkBool)
        return FileMonitor::TimeResult::Unavailable;
    modified = timestamp.mTime2;
    return FileMonitor::TimeResult::Known;
}

FileMonitor::TimeResult read(const char* path, std::uint64_t& modified);
}  // namespace FileTimestamp
