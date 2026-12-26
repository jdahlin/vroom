/*
 * -march=native's reads of the host (CPUID, XCR0), behind a table of functions: a test feeds
 * missing leaves and OS-save masks without executing unsupported instructions on the test
 * machine.  x86native.h fills the table for the host; the generated policy
 * (x86native-data.h) reads through it.
 */
#pragma once

namespace port
{
/* Injectable reads let tests exercise missing leaves and OS-save masks without
 * executing unsupported instructions on the test machine. Return true on error. */
struct X86NativeIo {
    void *context;
    bool (*cpuid)(void *, unsigned, unsigned, unsigned *, unsigned *,
                  unsigned *, unsigned *);
    bool (*xcr0)(void *, unsigned *, unsigned *);
};
static inline bool x86_native_cpuid(const port::X86NativeIo *io, unsigned leaf,
                                    unsigned sub, unsigned *a, unsigned *b,
                                    unsigned *c, unsigned *d)
{
    return io->cpuid(io->context, leaf, sub, a, b, c, d);
}
static inline bool x86_native_cpuid0(const port::X86NativeIo *io, unsigned leaf,
                                     unsigned *a, unsigned *b, unsigned *c,
                                     unsigned *d)
{
    return port::x86_native_cpuid(io, leaf, 0, a, b, c, d);
}
static inline bool x86_native_xcr0(const port::X86NativeIo *io, unsigned *a,
                                   unsigned *d)
{
    return io->xcr0(io->context, a, d);
}

} // namespace port
