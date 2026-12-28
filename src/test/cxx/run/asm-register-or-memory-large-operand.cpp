/* An asm operand that may be in a register or in memory ("r,m", "rm") is in memory when no register
   holds its value: Google Benchmark's DoNotOptimize of a class. */
struct Three { char at[3]; };
struct Pair { long first, second; };
struct Counted {
    long values[3];
    static int alive;
    Counted() : values{1, 2, 3} { alive++; }
    ~Counted() { alive--; }
};
int Counted::alive;

template <class T> inline __attribute__((always_inline)) void keep(const T &value)
{
    asm volatile("" : : "r,m"(value) : "memory");
}
template <class T> inline __attribute__((always_inline)) void change(T &value)
{
    asm volatile("" : "+r,m"(value) : : "memory");
}

int main()
{
    Three three{{1, 2, 3}};
    Pair pair{10, 20};
    int array[4] = {1, 2, 3, 4};
    long double real = 1.5L;
    {
        Counted counted;
        keep(three);
        change(three);
        keep(pair);
        asm volatile("" : : "g"(pair));
        keep(array);
        change(array);
        change(real);
        keep(counted);
        change(counted);
        if (counted.values[2] != 3 || Counted::alive != 1)
            return 1;
    }
    if (Counted::alive || three.at[2] != 3 || array[3] != 4 || real != 1.5L)
        return 2;
    /* the operand is the object itself, not a copy */
#if defined(__x86_64__)
    asm("addq $7, %0" : "+r,m"(pair));
#elif defined(__aarch64__)
    asm("ldr x9, %0\n\tadd x9, x9, #7\n\tstr x9, %0" : "+r,m"(pair) : : "x9");
#else
    pair.first += 7;
#endif
    return pair.first != 17 || pair.second != 20;
}
