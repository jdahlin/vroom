/* A builtin setjmp destination must preserve inherited callee-saves even
   without automatically promoted locals. Explicit register lifetimes make
   these values live for the reference compiler too. The intermediate frame
   jumps before restoring its asm clobbers, as a promoted frame can do in C. */
#if defined(__x86_64__)
static void *jump_buffer[5];
static volatile unsigned long long before[5], after[5];
static volatile int visits;

__attribute__((noinline, used, noreturn)) void register_locals_jump(void)
{
    __builtin_longjmp(jump_buffer, 1);
    __builtin_unreachable();
}

__attribute__((noinline)) static void intermediate(void)
{
    __asm__ volatile("movq $11, %%rbx\n\tmovq $13, %%r13\n\t"
                     "movq $14, %%r14\n\tmovq $15, %%r15\n\t"
                     "movq $12, %%r12\n\t"
                     "call register_locals_jump"
                     : : : "rbx", "r13", "r14", "r15", "r12", "memory");
    __builtin_unreachable();
}

/* Reserve the captured registers so memory-operand address placement cannot
   overwrite them before the template reads their incoming values. */
#define CAPTURE(array) \
    __asm__ volatile("movq %%rbx, %0\n\tmovq %%r13, %1\n\t" \
                     "movq %%r14, %2\n\tmovq %%r15, %3\n\t" \
                     "movq %%r12, %4" \
                     : "=m"(array[0]), "=m"(array[1]), \
                       "=m"(array[2]), "=m"(array[3]), "=m"(array[4]) \
                     : : "rbx", "r12", "r13", "r14", "r15")

__attribute__((noinline)) static int destination(void)
{
    volatile int preserved = 123;
    register unsigned long long a __asm__("rbx") = 101;
    register unsigned long long b __asm__("r13") = 103;
    register unsigned long long c __asm__("r14") = 107;
    register unsigned long long d __asm__("r15") = 109;
    register unsigned long long f __asm__("r12") = 113;
    __asm__ volatile("" : "+r"(a), "+r"(b), "+r"(c), "+r"(d), "+r"(f));
    CAPTURE(before);
    if (!__builtin_setjmp(jump_buffer)) {
        ++visits;
        intermediate();
    }
    __asm__ volatile("" : "+r"(a), "+r"(b), "+r"(c), "+r"(d), "+r"(f));
    CAPTURE(after);
    if (preserved != 123 || visits != 1) return 1;
    for (int i = 0; i < 5; ++i)
        if (before[i] != after[i]) return 2 + i;
    return 0;
}

/* This skipped frame establishes a different R12 alignment base. */
__attribute__((noinline)) static void aligned_intermediate(void)
{
    volatile unsigned long long space[33] __attribute__((aligned(256)));
    space[0] = 19;
    space[32] = 23;
    if (space[0] + space[32] != 42) __builtin_trap();
    __builtin_longjmp(jump_buffer, 1);
    __builtin_unreachable();
}

/* The first aligned local is lowered only after the resume site. */
__attribute__((noinline)) static int aligned_destination(void)
{
    volatile int preserved = 47;
    if (!__builtin_setjmp(jump_buffer)) {
        ++visits;
        aligned_intermediate();
    }
    volatile unsigned long long late[17] __attribute__((aligned(64)));
    late[0] = 11;
    late[16] = 31;
    if (((unsigned long long)late & 63) || preserved != 47 || visits != 1)
        return 1;
    if (late[0] + late[16] != 42) return 2;
    return 0;
}

static inline __attribute__((always_inline)) int inline_aligned(int input)
{
    volatile int late __attribute__((aligned(128))) = input;
    if ((unsigned long long)&late & 127) return -1;
    return late + 3;
}

/* Here alignment is introduced by an inlined body after setjmp. */
__attribute__((noinline)) static int inline_aligned_destination(void)
{
    volatile int preserved = 59;
    if (!__builtin_setjmp(jump_buffer)) {
        ++visits;
        aligned_intermediate();
    }
    if (inline_aligned(preserved) != 62 || visits != 1) return 1;
    return 0;
}

/* The Windows frame aligns its base below the registers it saved, also
   after the jump; aligned_intermediate leaves another base.  A function has
   that frame for its convention or for the target: both conventions here. */
/* what the frame keeps, outside any frame */
static volatile int mark;
#define ALIGNED_DESTINATION(name, convention) \
    __attribute__((noinline, convention)) static int name(void) \
    { \
        volatile int preserved = mark; \
        if (!__builtin_setjmp(jump_buffer)) { \
            ++visits; \
            aligned_intermediate(); \
        } \
        volatile unsigned long long late[17] __attribute__((aligned(128))); \
        late[0] = 11; \
        late[16] = 31; \
        if (((unsigned long long)late & 127) || preserved != mark || visits != 1) \
            return 1; \
        if (late[0] + late[16] != 42) return 2; \
        return 0; \
    }
ALIGNED_DESTINATION(microsoft_destination, ms_abi)
ALIGNED_DESTINATION(system_v_destination, sysv_abi)

__attribute__((noinline, ms_abi)) static void vector_intermediate(void)
{
    __asm__ volatile("pcmpeqd %%xmm6, %%xmm6\n\tpcmpeqd %%xmm7, %%xmm7\n\t"
                     "pcmpeqd %%xmm8, %%xmm8\n\tpcmpeqd %%xmm9, %%xmm9\n\t"
                     "pcmpeqd %%xmm10, %%xmm10\n\tpcmpeqd %%xmm11, %%xmm11\n\t"
                     "pcmpeqd %%xmm12, %%xmm12\n\tpcmpeqd %%xmm13, %%xmm13\n\t"
                     "pcmpeqd %%xmm14, %%xmm14\n\tpcmpeqd %%xmm15, %%xmm15"
                     : : : "xmm6", "xmm7", "xmm8", "xmm9", "xmm10", "xmm11",
                       "xmm12", "xmm13", "xmm14", "xmm15");
    __builtin_longjmp(jump_buffer, 1);
    __builtin_unreachable();
}

__attribute__((noinline, used, ms_abi)) void microsoft_vector_destination(void)
{
    if (!__builtin_setjmp(jump_buffer)) vector_intermediate();
}

/* ... and with 256-bit values, for which no register is kept across a call */
typedef double wide __attribute__((vector_size(32)));
static wide wide_a = {1, 2, 3, 4}, wide_b = {5, 6, 7, 8};
__attribute__((noinline, used, ms_abi, target("avx2")))
void microsoft_wide_destination(void)
{
    wide sum = wide_a + wide_b;
    if (!__builtin_setjmp(jump_buffer)) vector_intermediate();
    wide_b = sum * wide_a;
}

/* xmm6 to xmm15, zero before the call, are the caller's in that convention,
   though the skipped frame did not restore them. */
#define VECTORS_LOST(destination, left) \
    __asm__ volatile("movq %%rsp, %%rbx\n\tleaq -192(%%rsp), %%rsp\n\t" \
                     "andq $-16, %%rsp\n\t" \
                     "pxor %%xmm6, %%xmm6\n\tpxor %%xmm7, %%xmm7\n\t" \
                     "pxor %%xmm8, %%xmm8\n\tpxor %%xmm9, %%xmm9\n\t" \
                     "pxor %%xmm10, %%xmm10\n\tpxor %%xmm11, %%xmm11\n\t" \
                     "pxor %%xmm12, %%xmm12\n\tpxor %%xmm13, %%xmm13\n\t" \
                     "pxor %%xmm14, %%xmm14\n\tpxor %%xmm15, %%xmm15\n\t" \
                     "call " destination "\n\t" \
                     "movq %%rbx, %%rsp\n\t" \
                     "por %%xmm7, %%xmm6\n\tpor %%xmm8, %%xmm6\n\t" \
                     "por %%xmm9, %%xmm6\n\tpor %%xmm10, %%xmm6\n\t" \
                     "por %%xmm11, %%xmm6\n\tpor %%xmm12, %%xmm6\n\t" \
                     "por %%xmm13, %%xmm6\n\tpor %%xmm14, %%xmm6\n\t" \
                     "por %%xmm15, %%xmm6\n\tmovq %%xmm6, %0" \
                     : "=r"(left) \
                     : : "rax", "rbx", "rcx", "rdx", "r8", "r9", "r10", "r11", \
                       "xmm0", "xmm1", "xmm2", "xmm3", "xmm4", "xmm5", "xmm6", \
                       "xmm7", "xmm8", "xmm9", "xmm10", "xmm11", "xmm12", \
                       "xmm13", "xmm14", "xmm15", "cc", "memory")

__attribute__((noinline)) static int microsoft_vectors_kept(void)
{
    unsigned long long left;
    VECTORS_LOST("microsoft_vector_destination", left);
    if (left) return 1;
    if (!__builtin_cpu_supports("avx2")) return 0;
    VECTORS_LOST("microsoft_wide_destination", left);
    if (left) return 2;
    if (wide_b[0] != 6 || wide_b[3] != 48) return 3;
    return 0;
}

#endif

int main(void)
{
#if defined(__x86_64__)
    int result = destination();
    if (result) return result;
    visits = 0;
    result = aligned_destination();
    if (result) return 10 + result;
    visits = 0;
    result = inline_aligned_destination();
    if (result) return 20 + result;
    /* at every 16-byte step of the stack below an alignment of 128, each with
       a value of its own: the wrong base may be the last call's frame */
    for (int step = 0; step < 8; ++step) {
        *(volatile char *)__builtin_alloca(16) = 0;
        visits = 0;
        mark = 50 + step;
        result = microsoft_destination();
        if (result) return 30 + result;
        visits = 0;
        mark = 60 + step;
        result = system_v_destination();
        if (result) return 40 + result;
    }
    result = microsoft_vectors_kept();
    if (result) return 50 + result;
    return 0;
#else
    return 0;
#endif
}
