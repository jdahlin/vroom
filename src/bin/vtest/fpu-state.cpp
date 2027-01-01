#include "fpu-state.h"
#include "port/fd.h"
#include "port/memory.h"
#include <algorithm>
#include <array>
#include <stdarg.h>
#include <bit>
#include <fenv.h>
#include <stdio.h>
#include <string.h>

#if defined(__x86_64__) && defined(__linux__)
#include <signal.h>
#include <ucontext.h>
#endif

namespace vtest_fpu
{

#if defined(__x86_64__) && defined(__linux__)

namespace
{

/* printf to a file descriptor through port (one write of up to 511 bytes: a line or two of a report) */
[[gnu::format(printf, 2, 3)]] void emit(int fd, const char *format, ...)
{
    std::array<char, 512> text = {};
    va_list arguments{};
    va_start(arguments, format);
    int length = vsnprintf(text.data(), text.size(), format, arguments);
    va_end(arguments);
    if (length > 0)
        port::file_write_bytes(
            fd, text.data(),
            std::min(static_cast<size_t>(length), text.size() - 1));
}

} // namespace

namespace
{

struct Incident {
    bool valid = false;
    int sig = 0;
    unsigned long long address = 0, pc = 0, sp = 0, flags = 0;
    std::array<unsigned long long, 16> regs =
        {}; /* rax rbx rcx rdx rsi rdi rbp r8..r15, rsp */
    unsigned long long err = 0, trapno = 0, cr2 = 0;
    State fpu;
    std::array<unsigned char, 48> stack_bytes = {};
    size_t stack_count = 0;
};

Incident incident;

unsigned little16(const unsigned char *p)
{
    return static_cast<unsigned>(p[0]) | static_cast<unsigned>(p[1]) << 8;
}

/* the 512-byte FXSAVE area: FCW 0, FSW 2, abridged FTW 4, MXCSR 24, ST(i) 32 + 16 i */
State from_fxsave(const unsigned char *area)
{
    State s;
    s.valid = true;
    s.control = little16(area);
    s.status = little16(area + 2);
    s.tag = area[4];
    s.mxcsr = little16(area + 24) | little16(area + 26) << 16;
    for (int i = 0; i < 8; i++)
        memcpy(s.stack[static_cast<size_t>(i)].data(), area + 32 + 16 * i, 10);
    return s;
}

void print_stack(int fd, const State &s)
{
    for (int i = 0; i < 8; i++) {
        bool zero = true;
        for (unsigned char b : s.stack[static_cast<size_t>(i)])
            zero = zero && b == 0;
        if (zero)
            continue;
        long double value = 0;
        memcpy(&value, s.stack[static_cast<size_t>(i)].data(), 10);
        emit(fd, "          st%d=0x", i);
        for (int k = 9; k >= 0; k--)
            emit(fd, "%02x",
                 s.stack[static_cast<size_t>(i)][static_cast<size_t>(k)]);
        emit(fd, "   (%Lg)\n", value);
    }
}

} // namespace

State read()
{
    alignas(16) std::array<unsigned char, 512> area = {};
    __asm__ volatile("fxsave %0" : "=m"(area));
    return from_fxsave(area.data());
}

void incident_save(int sig, const void *info_pointer, const void *context)
{
    const auto *info = static_cast<const siginfo_t *>(info_pointer);
    const auto *uc = static_cast<const ucontext_t *>(context);
    const greg_t *g = uc->uc_mcontext.gregs;
    incident.sig = sig;
    incident.address = std::bit_cast<unsigned long long>(info->si_addr);
    incident.pc = static_cast<unsigned long long>(g[REG_RIP]);
    incident.sp = static_cast<unsigned long long>(g[REG_RSP]);
    incident.flags = static_cast<unsigned long long>(g[REG_EFL]);
    const std::array<int, 16> order = {
        REG_RAX, REG_RBX, REG_RCX, REG_RDX, REG_RSI, REG_RDI, REG_RBP, REG_R8,
        REG_R9,  REG_R10, REG_R11, REG_R12, REG_R13, REG_R14, REG_R15, REG_RSP};
    for (size_t i = 0; i < 16; i++)
        incident.regs[i] = static_cast<unsigned long long>(g[order[i]]);
    incident.err = static_cast<unsigned long long>(g[REG_ERR]);
    incident.trapno = static_cast<unsigned long long>(g[REG_TRAPNO]);
    incident.cr2 = static_cast<unsigned long long>(g[REG_CR2]);
    /* the kernel's _libc_fpstate starts as the FXSAVE area (cwd, swd, ftw at 0, 2, 4; mxcsr at 24; _st at 32) */
    if (uc->uc_mcontext.fpregs)
        incident.fpu = from_fxsave(static_cast<const unsigned char *>(
            static_cast<const void *>(uc->uc_mcontext.fpregs)));
    /* the stack at sp, read so that an unmapped sp is a short count and not another fault */
    incident.stack_count = port::memory_read_own(
        std::bit_cast<const void *>(incident.sp), incident.stack_bytes.data(),
        incident.stack_bytes.size());
    incident.valid = true;
}

void incident_print(int fd, const char *test)
{
    if (!incident.valid)
        return;
    const Incident &i = incident;
    emit(fd, "%s: incident: signal %d\n", test, i.sig);
    emit(fd,
         "  address 0x%llx\n  pc      0x%llx\n  sp      0x%llx\n  flags   "
         "0x%llx\n",
         i.address, i.pc, i.sp, i.flags);
    const std::array<const char *, 16> names = {
        "rax", "rbx", "rcx", "rdx", "rsi", "rdi", "rbp", "r8",
        "r9",  "r10", "r11", "r12", "r13", "r14", "r15", "rsp"};
    emit(fd, "  regs   ");
    for (size_t k = 0; k < 16; k++) {
        emit(fd, " %s=0x%llx", names[k], i.regs[k]);
        if (k % 4 == 3 && k != 15)
            emit(fd, "\n         ");
    }
    emit(fd, "\n          err=0x%llx trapno=0x%llx cr2=0x%llx\n", i.err,
         i.trapno, i.cr2);
    if (i.fpu.valid) {
        emit(fd, "  x87     cw=0x%x sw=0x%x tag=0x%x mxcsr=0x%x\n",
             i.fpu.control, i.fpu.status, i.fpu.tag, i.fpu.mxcsr);
        print_stack(fd, i.fpu);
    }
    if (i.stack_count > 0) {
        emit(fd, "  stack at sp:\n");
        for (size_t at = 0; at < i.stack_count; at += 16) {
            emit(fd, "    +%04zx ", at);
            for (size_t k = at; k < at + 16 && k < i.stack_count; k++)
                emit(fd, "%02x", i.stack_bytes[k]);
            emit(fd, "\n");
        }
    }
    incident.valid = false;
}

void print(int fd, const char *test, const char *when, const State &s)
{
    if (!s.valid)
        return;
    emit(fd, "%s: fpu %s: cw=0x%x sw=0x%x tag=0x%x mxcsr=0x%x\n", test, when,
         s.control, s.status, s.tag, s.mxcsr);
    print_stack(fd, s);
}

#else

State read()
{
    return State();
}
void incident_save(int, const void *, const void *)
{
}
void incident_print(int, const char *)
{
}
void print(int, const char *, const char *, const State &)
{
}

#endif

bool dirty(const State &s)
{
    if (!s.valid)
        return false;
    return s.tag != 0 || s.control != 0x37f || (s.mxcsr & 0xffc0) != 0x1f80;
}

void reset()
{
#if defined(__x86_64__) && defined(__linux__)
    /* the kernel's initial state for a new program: an empty x87 stack, control word 0x37f, MXCSR 0x1f80.
       (glibc's fesetenv(FE_DFL_ENV) leaves the stack's tags as they were.) */
    const unsigned initial_mxcsr = 0x1f80;
    __asm__ volatile("fninit");
    __asm__ volatile("ldmxcsr %0" : : "m"(initial_mxcsr));
#else
    fesetenv(FE_DFL_ENV);
#endif
}

} // namespace vtest_fpu
