#include "smo-tas/STAS.h"

#include <cstdio>
#include <cstring>

#include "devgui/DevGuiManager.h"
#include "devgui/windows/WindowTAS.h"
#include "ghost/GhostManager.h"
#include "hk/svc/api.h"

namespace {
struct alignas(16) Mailbox {
    char magic[8];
    u32 version, size;
    u32 cmd_seq, cmd, arg_flags, arg_value;
    char arg_name[256];
    u32 ack_seq;
    s32 result;
    char message[128];
    u32 heartbeat, running, pending, frame, speed, script_count;
    char loaded[256];
};

static_assert(alignof(Mailbox) == 16 && sizeof(Mailbox) == 0x2C0);
static_assert(offsetof(Mailbox, magic) == 0x000);
static_assert(offsetof(Mailbox, version) == 0x008);
static_assert(offsetof(Mailbox, size) == 0x00C);
static_assert(offsetof(Mailbox, cmd_seq) == 0x010);
static_assert(offsetof(Mailbox, cmd) == 0x014);
static_assert(offsetof(Mailbox, arg_flags) == 0x018);
static_assert(offsetof(Mailbox, arg_value) == 0x01C);
static_assert(offsetof(Mailbox, arg_name) == 0x020);
static_assert(offsetof(Mailbox, ack_seq) == 0x120);
static_assert(offsetof(Mailbox, result) == 0x124);
static_assert(offsetof(Mailbox, message) == 0x128);
static_assert(offsetof(Mailbox, heartbeat) == 0x1A8);
static_assert(offsetof(Mailbox, running) == 0x1AC);
static_assert(offsetof(Mailbox, pending) == 0x1B0);
static_assert(offsetof(Mailbox, frame) == 0x1B4);
static_assert(offsetof(Mailbox, speed) == 0x1B8);
static_assert(offsetof(Mailbox, script_count) == 0x1BC);
static_assert(offsetof(Mailbox, loaded) == 0x1C0);

constinit volatile Mailbox box __attribute__((__section__(".data"))) = {"LKMCPv1", 1, sizeof(Mailbox)};

template <size_t N>
void publish(volatile char (&dest)[N], const char* text) {
    size_t i = 0;
    for (; i + 1 < N && text[i]; ++i)
        dest[i] = text[i];
    dest[i] = 0;
}

struct Reply {
    s32 result = 0;
    const char* message = "";
};

Reply execute(STAS& tas, u32 seq) {
    static bool waiting;
    static u32 refreshSeq;
    const u32 cmd = box.cmd;
    switch (cmd) {
    case 0:
        return {};
    case 1:
    case 5: {
        const bool load = cmd == 1;
        if (load && tas.isRunning())
            return {3, "TAS is running"};
        const bool requested = waiting && refreshSeq == seq;
        if (requested) {
            auto* window = DevGuiManager::instance()->getWindow<WindowTAS>(windowNameTas);
            if (window && window->refreshPending())
                return {-1};
            waiting = false;
            if (!window || window->refreshFailed())
                return {4, "Directory refresh failed"};
        }
        if (load) {
            char name[sizeof(box.arg_name)];
            size_t n = 0;
            while (n < sizeof(name) && (name[n] = box.arg_name[n]) != 0)
                ++n;
            if (!n || n == sizeof(name))
                return {1, "Invalid script name"};
            for (s64 i = 0; i < tas.getEntryCount(); ++i) {
                const auto& entry = tas.getScripts()[i];
                if (std::strcmp(entry.mName, name) == 0) {
                    tas.setScript(entry);
                    return {};
                }
            }
            if (requested)
                return {2, "Script not found"};
        } else if (requested) {
            return {};
        }
        auto* window = DevGuiManager::instance()->getWindow<WindowTAS>(windowNameTas);
        if (!window)
            return {4, "TAS window unavailable"};
        window->requestRefresh(true);
        refreshSeq = seq;
        waiting = true;
        return {-1};
    }
    case 2: {
        const u32 flags = box.arg_flags;
        if (!flags || (flags & ~7u))
            return {1, "Invalid start flags"};
        auto* ghosts = GhostManager::instance();
        tas.mIsSpeedupDone = false;
        const bool script = !(flags & 1) || !tas.tryStartScript().failed();
        const bool record = !(flags & 2) || ghosts->tryStartRecord();
        const bool replay = !(flags & 4) || ghosts->tryStartReplay();
        if (!script)
            return {4, "TAS start failed"};
        if (!record)
            return {4, "Recording start failed"};
        if (!replay)
            return {4, "Replay start failed"};
        return {};
    }
    case 3:
        tas.endScript();
        GhostManager::instance()->endRecord();
        GhostManager::instance()->endReplay();
        return {};
    case 4: {
        const u32 speed = box.arg_value;
        if (speed < 1 || speed > 10)
            return {1, "Speed must be 1 to 10"};
        tas.setUserSpeed(speed);
        return {};
    }
    default:
        return {1, "Unknown command"};
    }
}
} // namespace

void STAS::logMailbox() {
    char line[80];
    std::snprintf(line, sizeof(line), "[LunaKit] MCP mailbox address=0x%lx\n", reinterpret_cast<uintptr_t>(&box));
    hk::svc::OutputDebugString(line, std::strlen(line));
}

void STAS::pollMailbox() {
    const u32 seq = __atomic_load_n(&box.cmd_seq, __ATOMIC_ACQUIRE);
    const bool command = seq != box.ack_seq;
    const Reply reply = command ? execute(*this, seq) : Reply{};

    box.running = isRunning();
    box.pending = (mStartTasks.load(std::memory_order_relaxed) & Pending) != 0;
    box.frame = mCurFrame < 0 ? 0 : static_cast<u32>(mCurFrame);
    box.speed = userSpeed();
    box.script_count = static_cast<u32>(mEntryCount);
    publish(box.loaded, mEntryLoaded ? mLoadedEntry.mName : "");
    box.heartbeat = box.heartbeat + 1;
    if (command && reply.result >= 0) {
        box.result = reply.result;
        publish(box.message, reply.message);
        __atomic_store_n(&box.ack_seq, seq, __ATOMIC_RELEASE);
    }
}
