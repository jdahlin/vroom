#if defined(__x86_64__)
/* [ext:gnu_library_builtins] x86's fences are full barriers, as the C front
   end builds them (MinGW-w64's intrin-impl.h calls them) */
int main()
{
    __builtin_ia32_sfence();
    __builtin_ia32_lfence();
    __builtin_ia32_mfence();
    return 0;
}
#else
int main()
{
    return 0;
}
#endif
