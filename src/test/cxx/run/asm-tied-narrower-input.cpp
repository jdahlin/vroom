/* [ext:gnu_asm_statements] an input tied to a wider output is extended to
   its width (linux_syscall_support.h's "0"(__NR_name)) */
int main()
{
#ifdef __x86_64__
    int small = -5;
    unsigned short u = 65535;
    long a, b;
    __asm__ __volatile__("" : "=a"(a) : "0"(small));
    __asm__ __volatile__("" : "=c"(b) : "0"(u));
    return !(static_cast<int>(a) == -5 && b == 65535);
#else
    return 0;
#endif
}
