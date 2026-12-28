/* Fatal signals and the machine state at the fault (include/port/fault.h). */
#include "port/fault.h"
#include <bit>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32

namespace port
{

const char *fault_register_name(size_t)
{
    return "";
}

bool fault_handlers_install(unsigned, FaultHandler, FaultOptions)
{
    return false;
}

void fault_handlers_default(unsigned)
{
}

void fault_die(int)
{
    abort();
}

} // namespace port

#else

#include <signal.h>
#include <sys/uio.h>
#include <unistd.h>
#if defined(__linux__)
#include <ucontext.h>
#endif
#if defined(__GLIBC__) || defined(__APPLE__)
#include <execinfo.h>
#endif

namespace port
{

namespace
{

FaultHandler installed_handler;
bool installed_frames;

struct Kind {
    unsigned bit;
    int signal;
};

#ifdef SIGBUS
constexpr int bus_signal = SIGBUS;
#else
constexpr int bus_signal = SIGSEGV;
#endif

const std::array<Kind, 8> kinds_table = {
    {{.bit = FaultSegmentation, .signal = SIGSEGV},
     {.bit = FaultBus, .signal = bus_signal},
     {.bit = FaultIllegal, .signal = SIGILL},
     {.bit = FaultArithmetic, .signal = SIGFPE},
     {.bit = FaultAbort, .signal = SIGABRT},
     {.bit = FaultAlarm, .signal = SIGALRM},
     {.bit = FaultTrap, .signal = SIGTRAP},
     {.bit = FaultPipe, .signal = SIGPIPE}}};

#if defined(__linux__) && (defined(__x86_64__) || defined(__aarch64__))
/* the bytes at sp, through a system call that fails instead of faulting */
void stack_take(FaultState *f)
{
    iovec local = {.iov_base = f->stack.data(), .iov_len = f->stack.size()};
    iovec remote = {.iov_base = std::bit_cast<void *>(f->sp),
                    .iov_len = f->stack.size()};
    ssize_t got = process_vm_readv(getpid(), &local, 1, &remote, 1, 0);
    if (got > 0)
        f->stack_length = static_cast<size_t>(got);
}
#endif

#if defined(__linux__) && defined(__x86_64__)
constexpr std::array<const char *, fault_register_count> register_names = {
    "rax", "rbx", "rcx", "rdx", "rsi", "rdi", "rbp", "r8",     "r9",
    "r10", "r11", "r12", "r13", "r14", "r15", "err", "trapno", "cr2"};

void state_take(FaultState *f, const void *context)
{
    const auto *uc = static_cast<const ucontext_t *>(context);
    const auto &g = uc->uc_mcontext.gregs;
    const std::array<int, fault_register_count> order = {
        REG_RAX, REG_RBX, REG_RCX, REG_RDX, REG_RSI,    REG_RDI,
        REG_RBP, REG_R8,  REG_R9,  REG_R10, REG_R11,    REG_R12,
        REG_R13, REG_R14, REG_R15, REG_ERR, REG_TRAPNO, REG_CR2};
    for (size_t i = 0; i < order.size(); i++)
        f->registers[i] = static_cast<uint64_t>(g[order[i]]);
    f->pc = static_cast<uint64_t>(g[REG_RIP]);
    f->sp = static_cast<uint64_t>(g[REG_RSP]);
    f->flags = static_cast<uint64_t>(g[REG_EFL]);
    if (const auto *fp = uc->uc_mcontext.fpregs) {
        f->x87_control = fp->cwd;
        f->x87_status = fp->swd;
        f->x87_tag = fp->ftw;
        f->mxcsr = fp->mxcsr;
        for (size_t i = 0; i < 8; i++)
            memcpy(f->x87_stack[i].data(), &fp->_st[i], 10);
    }
    f->registers_valid = true;
    stack_take(f);
}
#elif defined(__linux__) && defined(__aarch64__)
constexpr std::array<const char *, fault_register_count> register_names = {
    "x0",  "x1",  "x2",  "x3",  "x4",  "x5",  "x6",  "x7",  "x8",  "x9",  "x10",
    "x11", "x12", "x13", "x14", "x15", "x16", "x17", "x18", "x19", "x20", "x21",
    "x22", "x23", "x24", "x25", "x26", "x27", "x28", "x29", "x30"};

void state_take(FaultState *f, const void *context)
{
    const auto *uc = static_cast<const ucontext_t *>(context);
    const auto &m = uc->uc_mcontext;
    for (size_t i = 0; i < f->registers.size(); i++)
        f->registers[i] = m.regs[i];
    f->pc = m.pc;
    f->sp = m.sp;
    f->flags = m.pstate;
    f->registers_valid = true;
    stack_take(f);
}
#else
constexpr std::array<const char *, fault_register_count> register_names = {};

void state_take(FaultState *, const void *)
{
}
#endif

void dispatch(int signal, siginfo_t *info, void *context)
{
    FaultState state;
    state.signal = signal;
    state.address =
        static_cast<uint64_t>(std::bit_cast<uintptr_t>(info->si_addr));
    state_take(&state, context);
#if defined(__GLIBC__) || defined(__APPLE__)
    if (installed_frames)
        state.frame_count =
            backtrace(state.frames.data(), static_cast<int>(fault_frame_limit));
#endif
    /* the backtrace starts in this handler and the signal trampoline: the first frame of the interrupted code has the
       saved pc as its address (the unwinder may add one) */
    if (state.registers_valid) {
        int skip = 0;
        while (skip < state.frame_count) {
            auto frame = std::bit_cast<uintptr_t>(
                state.frames[static_cast<size_t>(skip)]);
            if (frame == state.pc || frame == state.pc + 1)
                break;
            skip++;
        }
        if (skip < state.frame_count) {
            for (int i = skip; i < state.frame_count; i++)
                state.frames[static_cast<size_t>(i - skip)] =
                    state.frames[static_cast<size_t>(i)];
            state.frame_count -= skip;
        }
    }
    installed_handler(state);
}

} // namespace

const char *fault_register_name(size_t index)
{
    if (index < register_names.size() && register_names[index])
        return register_names[index];
    return "";
}

bool fault_handlers_install(unsigned kinds, FaultHandler handler,
                            FaultOptions options)
{
    installed_handler = handler;
    installed_frames = options.frames;
    (void)installed_frames; /* (read only where a backtrace exists) */
    if (options.alternate_stack) {
        static std::array<char, 1 << 16> stack;
        stack_t ss = {
            .ss_sp = stack.data(), .ss_flags = 0, .ss_size = stack.size()};
        sigaltstack(&ss, nullptr);
    }
    struct sigaction sa = {};
    sa.sa_sigaction = dispatch;
    sa.sa_flags = SA_SIGINFO;
    if (options.alternate_stack)
        sa.sa_flags |= SA_ONSTACK;
    if (options.stay_unmasked)
        sa.sa_flags |= SA_NODEFER;
    sigemptyset(&sa.sa_mask);
    for (const Kind &k : kinds_table)
        if (kinds & k.bit)
            sigaction(k.signal, &sa, nullptr);
    return true;
}

void fault_handlers_default(unsigned kinds)
{
    struct sigaction sa = {};
    sa.sa_handler = SIG_DFL;
    sigemptyset(&sa.sa_mask);
    for (const Kind &k : kinds_table)
        if (kinds & k.bit)
            sigaction(k.signal, &sa, nullptr);
}

void fault_die(int signal)
{
    struct sigaction sa = {};
    sa.sa_handler = SIG_DFL;
    sigemptyset(&sa.sa_mask);
    sigaction(signal, &sa, nullptr);
    /* inside the signal's own handler it is blocked: unblock it, or raise only marks it pending */
    sigset_t unblock;
    sigemptyset(&unblock);
    sigaddset(&unblock, signal);
    sigprocmask(SIG_UNBLOCK, &unblock, nullptr);
    raise(signal);
    _exit(128 + signal);
}

} // namespace port

#endif
