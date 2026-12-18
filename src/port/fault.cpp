/* Fatal signals and the machine state at the fault (include/port/fault.h). */
#include "port/fault.h"
#include <cstdlib>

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

#if defined(__linux__) && defined(__x86_64__)
constexpr std::array<const char *, fault_register_count> register_names = {
    "rax", "rbx", "rcx", "rdx", "rsi", "rdi", "rbp", "r8",     "r9",
    "r10", "r11", "r12", "r13", "r14", "r15", "err", "trapno", "cr2"};

void state_take(FaultState *f, const ucontext_t *uc)
{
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
    if (const _libc_fpstate *fp = uc->uc_mcontext.fpregs) {
        f->x87_control = fp->cwd;
        f->x87_status = fp->swd;
        f->x87_tag = fp->ftw;
        f->mxcsr = fp->mxcsr;
        for (size_t i = 0; i < 8; i++)
            __builtin_memcpy(f->x87_stack[i].data(), &fp->_st[i], 10);
    }
    f->registers_valid = true;
    /* the bytes at sp, through a system call that fails instead of faulting */
    iovec local = {.iov_base = f->stack.data(), .iov_len = f->stack.size()};
    iovec remote = {
        .iov_base = reinterpret_cast<void *>(f->sp),
        .iov_len =
            f->stack.size()}; // reinterpret_cast: the saved sp is an address
    ssize_t got = process_vm_readv(getpid(), &local, 1, &remote, 1, 0);
    if (got > 0)
        f->stack_length = static_cast<size_t>(got);
}
#else
constexpr std::array<const char *, fault_register_count> register_names = {};
#endif

void dispatch(int signal, siginfo_t *info, void *context)
{
    FaultState state;
    state.signal = signal;
    state.address = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(
        info->si_addr)); // reinterpret_cast: an address
#if defined(__linux__) && defined(__x86_64__)
    state_take(&state, static_cast<const ucontext_t *>(context));
#else
    (void)context;
#endif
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
            auto frame =
                reinterpret_cast<uintptr_t>(state.frames[static_cast<size_t>(
                    skip)]); // reinterpret_cast: a return address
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
