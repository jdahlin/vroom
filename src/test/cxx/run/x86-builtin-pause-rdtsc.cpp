/* [ext:gnu_library_builtins] x86's __builtin_ia32_pause and __builtin_ia32_rdtsc,
   one instruction each (libstdc++'s __thread_relax in <bits/atomic_wait.h>,
   clang's _mm_pause): declared, and lowered as the instruction. */
#if defined(__x86_64__)
int main()
{
    __builtin_ia32_pause();
    unsigned long long first = __builtin_ia32_rdtsc();
    unsigned long long second = __builtin_ia32_rdtsc();
    return second >= first ? 0 : 1;
}
#else
int main()
{
    return 0;
}
#endif
