/*
 * Fatal signals, their handlers and the machine state at the fault.
 *
 * A tool that runs other code (vtest runs thousands of programs) wants more than "it died": the signal, the faulting
 * address, the program counter, the stack pointer, the flags, the registers, the x87 and SSE control state, a few bytes
 * of the stack and the call frames.  fault_handlers_install takes a handler for a set of fault kinds and calls it with a
 * FaultState on the faulting thread, in signal context: it may only use what a signal handler may use, and it may
 * longjmp out.  What a host cannot give is left as it is (registers_valid false); Windows installs nothing
 * (fault_handlers_install returns false).  Today the register state is x86-64 and arm64 Linux's;
 * the x87 and SSE state is x86-64's alone.
 */
#ifndef VCC_PORT_FAULT_H
#define VCC_PORT_FAULT_H

#include <array>
#include <cstddef>
#include <cstdint>

namespace port
{

/* the faults a handler can ask for; a bit set of them is a `kinds` argument */
inline constexpr unsigned FaultSegmentation = 1u << 0; /* SIGSEGV */
inline constexpr unsigned FaultBus = 1u << 1;          /* SIGBUS */
inline constexpr unsigned FaultIllegal = 1u << 2;      /* SIGILL */
inline constexpr unsigned FaultArithmetic = 1u << 3;   /* SIGFPE */
inline constexpr unsigned FaultAbort = 1u << 4;        /* SIGABRT */
inline constexpr unsigned FaultAlarm = 1u << 5; /* SIGALRM: a timer ran out */
inline constexpr unsigned FaultTrap = 1u << 6;  /* SIGTRAP */
inline constexpr unsigned FaultPipe = 1u << 7;  /* SIGPIPE */
inline constexpr unsigned FaultCrashes =
    FaultSegmentation | FaultBus | FaultIllegal | FaultArithmetic | FaultAbort;

#if defined(__aarch64__)
inline constexpr size_t fault_register_count = 31; /* x0 to x30 */
#else
inline constexpr size_t fault_register_count = 18;
#endif
inline constexpr size_t fault_frame_limit = 24;
inline constexpr size_t fault_stack_bytes = 512;

struct FaultState {
    int signal = 0;
    uint64_t address =
        0; /* si_addr: the address the access used, for a memory fault */
    bool registers_valid = false;
    uint64_t pc = 0, sp = 0, flags = 0;
    std::array<uint64_t, fault_register_count> registers =
        {}; /* named by fault_register_name */
    uint16_t x87_control = 0, x87_status = 0,
             x87_tag =
                 0; /* (the tag as the kernel saves it: one bit per register) */
    uint32_t mxcsr = 0;
    std::array<std::array<uint8_t, 10>, 8> x87_stack =
        {}; /* st0..st7, the 80-bit values, least significant byte first */
    std::array<uint8_t, fault_stack_bytes> stack =
        {}; /* the bytes at sp, as many as were readable */
    size_t stack_length = 0;
    std::array<void *, fault_frame_limit> frames =
        {}; /* the call frames of the fault (when asked for) */
    int frame_count = 0;
};

/* the name of register I of FaultState::registers ("" past the end) */
const char *fault_register_name(size_t index);

using FaultHandler = void (*)(const FaultState &state);

struct FaultOptions {
    bool alternate_stack =
        false; /* run on a stack of its own (a stack overflow can be handled) */
    bool stay_unmasked =
        false; /* the signal is not blocked while the handler runs (it may longjmp out) */
    bool frames =
        false; /* fill in FaultState::frames (a backtrace: not async-signal-safe in every C library) */
};

/* HANDLER for every fault of KINDS; false where the host has no such handlers.  A later call replaces an earlier one. */
bool fault_handlers_install(unsigned kinds, FaultHandler handler,
                            FaultOptions options);

/* the default action again for KINDS */
void fault_handlers_default(unsigned kinds);

/* end the process the way SIGNAL would, after the handler has noted what it wants to keep */
[[noreturn]] void fault_die(int signal);

} // namespace port

#endif
