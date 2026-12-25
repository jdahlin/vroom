/* cxx-run-flags: -std=c++20 -fsema2 -mno-popcnt */
/* cxx-run-requires: cpu=x86_64, os!=windows */
/* sema2: [ext:gnu_attributes] target: a function made for the program (an
   initializer, a thread's, an implicit member, a thunk) has its own
   instruction set, not the function's lowered before it, in either order */
unsigned input = 0xf0f;
__attribute__((target("popcnt"))) int before(int x) { return x + 1; }
int count = __builtin_popcount(input);
int plain(int x) { return x + 2; }
int counted = __builtin_popcount(input) + 1;
__attribute__((target("popcnt"))) int again(unsigned x)
{
    return __builtin_popcount(x);
}
thread_local int each = __builtin_popcount(input) + 2;

struct Member {
    int bits = __builtin_popcount(input);
};
__attribute__((target("popcnt"))) int between(int x) { return x + 3; }
Member member;

/* (the thunk forwards x as the overrider takes it: in a register) */
typedef long long Wide __attribute__((vector_size(32)));
struct First {
    long long first = 1;
    virtual int f() { return 1; }
};
struct Other {
    long long other = 2;
    __attribute__((target("avx"))) virtual long long g(Wide x);
};
struct Both : First, Other {
    __attribute__((target("avx"))) long long g(Wide x) override;
};
__attribute__((target("avx"))) long long Other::g(Wide x) { return x[0]; }
__attribute__((target("avx"))) long long Both::g(Wide x)
{
    return x[3] + other;
}
__attribute__((target("avx"), noinline)) long long call(Other *o)
{
    Wide x = {1, 2, 3, 40};
    return o->g(x);
}
Both both;
int last(int x) { return x + 4; }

int main()
{
    if (count != 8 || counted != 9 || each != 10 || member.bits != 8)
        return 1;
    if (__builtin_cpu_supports("popcnt") && again(input) != 8)
        return 2;
    if (__builtin_cpu_supports("avx") && call(&both) != 42)
        return 3;
    return 0;
}
