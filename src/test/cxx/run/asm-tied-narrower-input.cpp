/* [ext:gnu_asm_statements] an input tied to a wider output is extended to
   its width with zeros (linux_syscall_support.h) */
int main()
{
#ifdef __x86_64__
    int small = -5;
    unsigned short u = 65535;
    long long a, b;
    __asm__ __volatile__("" : "=a"(a) : "0"(small));
    __asm__ __volatile__("" : "=c"(b) : "0"(u));
    signed char c = -1;
    long long d;
    __asm__ __volatile__("" : "=d"(d) : "0"(c));
    return !(a == 0xfffffffbLL && b == 65535 && d == 255);
#else
    return 0;
#endif
}
