// Access to the console's own folders through GoldHEN. See sandbox.h.
//
// The command numbers, the call and the layout of the saved state come from the
// GoldHEN Plugin SDK (https://github.com/GoldHEN/GoldHEN_Plugins_SDK), MIT
// License, Copyright (c) 2022 GoldHEN. Full notice: docs/THIRD_PARTY.md.
#include "sandbox.h"
#include <orbis/libkernel.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

// The kernel library's own functions, with the FreeBSD layout below. The headers
// of the toolchain describe a different (Linux style) sigaction structure.
extern "C" {
int as5_sigaction(int number, const void* now, void* before) __asm__("sigaction");
int as5_kill(int pid, int number) __asm__("kill");
}

namespace sandbox {

static const char* INSTALLED = "/user/app";
static const char* CRASH_LOG = "/data/AS5/crash.log";

static const int GOLDHEN_SYSCALL = 500;
static const uint64_t CMD_JAILBREAK = 2;
static const uint64_t CMD_UNJAILBREAK = 3;

struct Backup {   // struct jailbreak_backup of the SDK
    uint32_t cr_uid, cr_ruid, cr_rgid, cr_groups;
    uint64_t cr_paid;
    uint64_t cr_caps[2];
    void* cr_prison;
    void* fd_cdir;
    void* fd_jdir;
    void* fd_rdir;
    uint8_t spare[128];   // room for a GoldHEN that saves more
};

static Backup s_before;
static bool s_outside = false;
static volatile int s_changed = 0;   // GoldHEN changed this process and s_before can undo it
static std::string s_note = "not asked yet";
static std::string s_root = "/app0";

// 0 = done, otherwise an errno value.
static int goldhen(uint64_t command, Backup* state) {
    long result = GOLDHEN_SYSCALL;
    unsigned char failed = 0;
    __asm__ volatile("syscall; setc %1"
                     : "+a"(result), "=q"(failed)
                     : "D"(command), "S"(state)
                     : "rcx", "rdx", "r8", "r9", "r10", "r11", "memory", "cc");
    if (failed) return result ? (int)result : -1;
    return (int)result;
}

static bool canList(const char* path) {
    DIR* d = opendir(path);
    if (!d) return false;
    closedir(d);
    return true;
}

// ---- signals (FreeBSD numbers) ----
struct SignalAction { void (*handler)(int, void*, void*); int flags; uint32_t mask[4]; };
enum { S_ILL = 4, S_TRAP = 5, S_ABRT = 6, S_FPE = 8, S_KILL = 9, S_BUS = 10, S_SEGV = 11, S_SYS = 12 };
enum { F_NODEFER = 0x10, F_SIGINFO = 0x40 };

static void undo() {
    if (__sync_lock_test_and_set(&s_changed, 0)) goldhen(CMD_UNJAILBREAK, &s_before);
}

// A crash outside the sandbox can leave a process the console can't close.
// Note it, go back inside and end at once.
static void crashed(int number, void*, void*) {
    static volatile int once = 0;
    if (!__sync_lock_test_and_set(&once, 1)) {
        int f = open(CRASH_LOG, O_WRONLY | O_CREAT | O_TRUNC, 0666);
        if (f >= 0) {
            char line[64];
            int n = snprintf(line, sizeof(line), "AS5 stopped by signal %d\n", number);
            if (n > 0) { ssize_t w = write(f, line, (size_t)n); (void)w; }
            close(f);
        }
        undo();
        as5_kill(getpid(), S_KILL);
    }
    for (;;) sceKernelUsleep(1000000);
}

static void onSignal(int number, void (*handler)(int, void*, void*), int flags) {
    SignalAction a;
    memset(&a, 0, sizeof(a));
    a.handler = handler;
    a.flags = flags;
    as5_sigaction(number, &a, nullptr);
}

// "/app0" only exists inside the sandbox. From outside, the same files are
// under the place where the system mounted the package.
static bool findPackage() {
    static const char* places[] = { "/mnt/sandbox/pfsmnt/NGLN00001-app0", "/mnt/sandbox/NGLN00001_000/app0", "/app0" };
    for (const char* p : places) {
        if (access((std::string(p) + "/assets/fonts/Regular.ttf").c_str(), F_OK) == 0) { s_root = p; return true; }
    }
    return false;
}

bool leave() {
    if (s_outside) return true;
    if (canList(INSTALLED)) {
        s_outside = true;
        s_note = "readable without help";
        return true;
    }
    // Without GoldHEN this call does not exist, and the system answers an
    // unknown call with SIGSYS. Ignored, it comes back as an ordinary error.
    onSignal(S_SYS, (void (*)(int, void*, void*))1 /* SIG_IGN */, 0);
    memset(&s_before, 0, sizeof(s_before));
    int r = goldhen(CMD_JAILBREAK, &s_before);
    if (r != 0) {
        s_note = "GoldHEN did not answer (error " + std::to_string(r) + "): is it running?";
        return false;
    }
    s_changed = 1;
    if (!canList(INSTALLED)) {
        int err = errno;
        undo();
        s_note = "GoldHEN answered, but /user/app can't be listed (errno " + std::to_string(err) + ")";
        return false;
    }
    for (int n : { (int)S_ILL, (int)S_TRAP, (int)S_ABRT, (int)S_FPE, (int)S_BUS, (int)S_SEGV })
        onSignal(n, crashed, F_SIGINFO | F_NODEFER);
    s_outside = true;
    s_note = "opened through GoldHEN";
    if (!findPackage()) s_note += "; AS5's own files were not found from there, so sounds may be missing";
    return true;
}

bool outside() { return s_outside; }
const std::string& note() { return s_note; }
std::string appFile(const std::string& relative) { return s_root + "/" + relative; }

} // namespace sandbox
