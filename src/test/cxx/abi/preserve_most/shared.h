/* clang's preserve_most and preserve_all on C++ functions: members, a template's member, a
   function template, a static and a virtual member, definitions outside their class.  clang's
   caller keeps values in the registers the callee keeps; the callee's clobber writes them all. */
#ifndef SHARED_H
#define SHARED_H
#define MOST __attribute__((preserve_most))
#define ALL __attribute__((preserve_all))

/* junk in every register a C function may write */
inline void clobber()
{
#ifdef __x86_64__
    asm volatile("movq $-1, %%rax\n movq $-1, %%rcx\n movq $-1, %%rdx\n"
                 "movq $-1, %%rsi\n movq $-1, %%rdi\n movq $-1, %%r8\n"
                 "movq $-1, %%r9\n movq $-1, %%r10\n movq $-1, %%r11\n"
                 "pcmpeqd %%xmm0, %%xmm0\n pcmpeqd %%xmm1, %%xmm1\n"
                 "pcmpeqd %%xmm2, %%xmm2\n pcmpeqd %%xmm3, %%xmm3\n"
                 "pcmpeqd %%xmm4, %%xmm4\n pcmpeqd %%xmm5, %%xmm5\n"
                 "pcmpeqd %%xmm6, %%xmm6\n pcmpeqd %%xmm7, %%xmm7\n"
                 "pcmpeqd %%xmm8, %%xmm8\n pcmpeqd %%xmm9, %%xmm9\n"
                 "pcmpeqd %%xmm10, %%xmm10\n pcmpeqd %%xmm11, %%xmm11\n"
                 "pcmpeqd %%xmm12, %%xmm12\n pcmpeqd %%xmm13, %%xmm13\n"
                 "pcmpeqd %%xmm14, %%xmm14\n pcmpeqd %%xmm15, %%xmm15\n" ::
                     : "rax", "rcx", "rdx", "rsi", "rdi", "r8", "r9", "r10",
                       "r11", "xmm0", "xmm1", "xmm2", "xmm3", "xmm4", "xmm5",
                       "xmm6", "xmm7", "xmm8", "xmm9", "xmm10", "xmm11",
                       "xmm12", "xmm13", "xmm14", "xmm15");
#else
    asm volatile("mov x0, #-1\n mov x1, #-1\n mov x2, #-1\n mov x3, #-1\n"
                 "mov x4, #-1\n mov x5, #-1\n mov x6, #-1\n mov x7, #-1\n"
                 "mov x9, #-1\n mov x10, #-1\n mov x11, #-1\n mov x12, #-1\n"
                 "mov x13, #-1\n mov x14, #-1\n mov x15, #-1\n"
                 "movi v16.16b, #0xff\n movi v17.16b, #0xff\n"
                 "movi v18.16b, #0xff\n movi v19.16b, #0xff\n"
                 "movi v20.16b, #0xff\n movi v21.16b, #0xff\n"
                 "movi v22.16b, #0xff\n movi v23.16b, #0xff\n"
                 "movi v24.16b, #0xff\n movi v25.16b, #0xff\n"
                 "movi v26.16b, #0xff\n movi v27.16b, #0xff\n"
                 "movi v28.16b, #0xff\n movi v29.16b, #0xff\n"
                 "movi v30.16b, #0xff\n movi v31.16b, #0xff\n" ::
                     : "x0", "x1", "x2", "x3", "x4", "x5", "x6", "x7", "x9",
                       "x10", "x11", "x12", "x13", "x14", "x15", "v16", "v17",
                       "v18", "v19", "v20", "v21", "v22", "v23", "v24", "v25",
                       "v26", "v27", "v28", "v29", "v30", "v31");
#endif
}

struct Zone {
    long base;
    MOST long member(long x);
    ALL long defined_later(long x);
    static MOST long fixed();
    virtual MOST long dynamic();
};

template <class T> struct Pool {
    MOST long size();
};
template <class T> MOST long Pool<T>::size()
{
    clobber();
    return sizeof(T);
}
extern template struct Pool<long>;

template <class T> ALL long twice(T x)
{
    clobber();
    return 2 * static_cast<long>(x);
}
extern template long twice<int>(int);

namespace space {
MOST long work(long x);
}

[[clang::preserve_most]] long standard_syntax(long x);
#endif
