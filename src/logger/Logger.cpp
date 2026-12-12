#include "logger/Logger.hpp"

#include "hk/Result.h"
#include "hk/diag/diag.h"
#include "hk/svc/api.h"

#include "nn/nifm.h"
#include "nn/socket.h"
#include "vapours/results/results_common.hpp"

#include "al/Library/Yaml/ByamlIter.h"
#include "al/Library/Yaml/Writer/ByamlWriter.h"

#include <cstdio>
#include <cstring>
#include <netinet/in.h>
#include <sys/socket.h>

#include "heap/seadHeapMgr.h"
#include "helpers/fsHelper.h"

Logger& Logger::instance() {
    static Logger instance = {};
    return instance;
}

extern "C" void hk::diag::hkLogSink(const char* msg, size len) {
    // Diagnostic text is already formatted and may come from an abort/exception.
    // Never interpret it as a format string or route it through sockets.
    hk::svc::OutputDebugString(msg, len);
}

static constexpr int socketPoolSize = 0x600000;
static constexpr int socketAllocPoolSize = 0x20000;
char socketPool[socketPoolSize + socketAllocPoolSize] __attribute__((aligned(0x1000)));

hk::Result Logger::init(sead::Heap* heap, bool readOnly) {
    if (mState != LoggerState::UNINITIALIZED)
        return -1;

    sead::ScopedCurrentHeapSetter setter(heap);

    // V130 can read an existing configuration without the removed RamStreamSrc constructor.
    if (!readOnly) {
        sead::Stream::Modes streamMode = sead::Stream::Modes::Binary;
        mRamStream = new sead::RamStreamSrc(&mWorkBuf, sizeof(mWorkBuf));
        mWriteStream = new DevGuiWriteStream(mRamStream, streamMode);
    }

    if (!FsHelper::isFileExist(LOGGERSAVEPATH)) {
        if (!readOnly)
            writeLoggerSave(heap, true, "0", 0);
        mIsDisabled = true;
        mState = LoggerState::CONNECTED;
        return 0;
    }

    FsHelper::LoadData loadData = {.path = LOGGERSAVEPATH};

    hk::Result loadResult = FsHelper::loadFileFromPath(loadData);
    if (loadResult.failed() || !loadData.buffer) {
        delete[] loadData.buffer;
        mState = LoggerState::UNAVAILABLE;
        return loadResult.failed() ? loadResult : hk::Result(-1);
    }
    al::ByamlIter root = al::ByamlIter(loadData.buffer);

    root.tryGetBoolByKey(&mIsDisabled, "Disable");

    if (mIsDisabled) {
        delete[] loadData.buffer;
        mState = LoggerState::CONNECTED;
        return 0;
    }

    in_addr hostAddress = {0};
    sockaddr_in serverAddress = {0};

    const char* savedIP = nullptr;
    char ip[16] = {};
    u32 port = 0;

    const bool validAddress = root.tryGetStringByKey(&savedIP, "IP") && savedIP && strlen(savedIP) < sizeof(ip) &&
                              root.tryGetUIntByKey(&port, "Port") && port > 0 && port <= 65535;
    if (validAddress)
        memcpy(ip, savedIP, strlen(savedIP) + 1);
    delete[] loadData.buffer;
    if (!validAddress) {
        mState = LoggerState::UNAVAILABLE;
        return -1;
    }

    hk::Result initResult = nn::socket::Initialize(socketPool, socketPoolSize, socketAllocPoolSize, 0xE).GetInnerValueForDebug();

    if (initResult.failed()) {
        mState = LoggerState::UNAVAILABLE;
        return initResult;
    }
    mSocketInitialized = true;
    if (!nn::socket::InetAton(ip, &hostAddress)) {
        mState = LoggerState::UNAVAILABLE;
        return -1;
    }

    nn::nifm::SubmitNetworkRequest();

    while (nn::nifm::IsNetworkRequestOnHold()) {
    }

    if (!nn::nifm::IsNetworkAvailable()) {
        mState = LoggerState::UNAVAILABLE;
        return -1;
    }

    if ((mSocketFd = nn::socket::Socket(AF_INET, SOCK_STREAM, IPPROTO_IP)) < 0) {
        mState = LoggerState::UNAVAILABLE;
        return -1;
    }

    serverAddress.sin_addr = hostAddress;
    serverAddress.sin_port = nn::socket::InetHtons(port);
    serverAddress.sin_family = nn::socket::InetHtons(AF_INET);

    hk::Result result = nn::socket::Connect(mSocketFd, (sockaddr*)&serverAddress, sizeof(serverAddress)).GetInnerValueForDebug();

    mState = result.succeeded() ? LoggerState::CONNECTED : LoggerState::DISCONNECTED;
    if (result.failed())
        mSocketFd = -1;

    if (mState == LoggerState::CONNECTED)
        Logger::log("Connected!\n");

    return result;
}

void Logger::logDebug(const char* fmt, va_list args) {
    char buffer[0x500] = {};
    va_list copy;
    va_copy(copy, args);
    const int length = vsnprintf(buffer, sizeof(buffer), fmt, copy);
    va_end(copy);
    if (length > 0)
        hk::svc::OutputDebugString(buffer, strlen(buffer));
}

void Logger::log(const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    Logger::log(fmt, args);
    va_end(args);
}

void Logger::log(const char* fmt, va_list args) {
    Logger& logger = instance();
    if (logger.mIsDisabled || !logger.mSocketInitialized || logger.mState != LoggerState::CONNECTED || logger.mSocketFd < 0) {
        logDebug(fmt, args);
        return;
    }
    if (logger.mIsLogging.test_and_set(std::memory_order_acquire)) {
        logDebug(fmt, args);
        return;
    }

    char buffer[0x500] = {};
    va_list copy;
    va_copy(copy, args);
    const int length = vsnprintf(buffer, sizeof(buffer), fmt, copy);
    va_end(copy);
    if (length > 0) {
        const size_t bytes = strlen(buffer);
        const int sent = nn::socket::Send(logger.mSocketFd, buffer, bytes, 0);
        if (sent < 0 || static_cast<size_t>(sent) != bytes) {
            logger.mState = LoggerState::DISCONNECTED;
            logger.mSocketFd = -1;
            hk::svc::OutputDebugString(buffer, bytes);
        }
    }
    logger.mIsLogging.clear(std::memory_order_release);
}

hk::Result Logger::writeLoggerSave(sead::Heap* heap, bool disable, const char* ip, u32 port) {
    if (!mWriteStream)
        return -1;
    if (disable && !mIsDisabled)
        Logger::log("Logger disabled! Goodbye!\n");

    mWriteStream->rewind();
    al::ByamlWriter file = al::ByamlWriter(heap, false);

    file.pushHash();

    file.addBool("Disable", disable);
    file.addString("IP", ip);
    file.addUInt("Port", port);

    file.pop();
    file.write(mWriteStream);

    hk::Result result = FsHelper::writeFileToPath(mWorkBuf, file.calcPackSize(), LOGGERSAVEPATH);
    if (result.succeeded() && disable)
        mIsDisabled = true;
    return result;
}
