/* cxx-run-flags: -std=c++20 */
/* cxx-run-requires: cpu=x86_64, os!=windows */
/* [ext:gnu_asm] an input wider than the output it matches: the whole register
   goes in, the output is its low part (glibc's FD_ZERO: "=c"(int) : "0"(sizeof ...)) */
extern "C" int printf(const char *, ...);

static long copied(long v, int &low)
{
    long whole;
    int out;
    asm("movq %2, %1" : "=c"(out), "=&r"(whole) : "0"(v));
    low = out;
    return whole;
}
static short halved(int v)
{
    short out;
    asm("shrl $4, %1" : "=r"(out) : "0"(v) : "cc");
    return out;
}
template <class Out> static int cleared(unsigned long (&words)[4])
{
    Out count, at;
    asm volatile("cld; rep; stosq" : "=c"(count), "=D"(at)
                 : "a"(0), "0"(sizeof(words) / sizeof(words[0])), "1"(&words[0])
                 : "memory", "cc");
    return static_cast<int>(count);
}

int main()
{
    int low = 0;
    long whole = copied(0x123456789abcdefL, low);
    printf("%lx %x %x\n", whole, low, halved(0x7123456));
    unsigned long words[4] = {1, 2, 3, 4};
    int left = cleared<long>(words);
    printf("%d %lu %lu\n", left, words[0], words[3]);
    int count;
    long at;
    words[2] = 9;
    asm volatile("cld; rep; stosq" : "=c"(count), "=D"(at)
                 : "a"(0), "0"(sizeof(words) / sizeof(words[0])), "1"(&words[0])
                 : "memory", "cc");
    printf("%d %lu\n", count, words[2]);
}
