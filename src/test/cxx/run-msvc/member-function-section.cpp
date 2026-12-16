/* cxx-run-xfail: x86-64 -O0 symbols differ from clang's (TODO.md: C++ x86-64 -O0 symbol attributes) */
/* cxx-run-xfail-levels: 0 */
// [ext:gnu_attributes] section on a member function declared in its class
// (abseil's LowLevelAlloc::Alloc): the definition, in the class or out of
// it, goes into that section.
// COFF has no __start_/__stop_ symbols: the linker orders the parts of a grouped section by what follows the
// "$", so markers in member_sec$a and member_sec$z bracket the functions in member_sec$m
// (functions, not data: the linker keeps code and data apart)
__attribute__((section("member_sec$a"), noinline)) void start_mark() {}
__attribute__((section("member_sec$z"), noinline)) void stop_mark() {}
#define __start_member_sec reinterpret_cast<char *>(&start_mark)
#define __stop_member_sec reinterpret_cast<char *>(&stop_mark)

struct arena {
    static int alloc(int n) __attribute__((section("member_sec$m")));
    __attribute__((section("member_sec$m"))) int release(int n)
    {
        return n - 1;
    }
    static int elsewhere(int n);
};

int arena::alloc(int n)
{
    return n + 1;
}

int arena::elsewhere(int n)
{
    return n;
}

template <class T> struct box {
    __attribute__((section("member_sec$m"))) static int size()
    {
        return sizeof(T);
    }
};

bool inside(void *p)
{
    return reinterpret_cast<char *>(p) >= __start_member_sec &&
           reinterpret_cast<char *>(p) < __stop_member_sec;
}

int main()
{
    arena a;
    if (arena::alloc(1) + a.release(5) + box<int>::size() != 10)
        return 1;
    if (!inside(reinterpret_cast<void *>(&arena::alloc)))
        return 2;
    if (!inside(reinterpret_cast<void *>(&box<int>::size)))
        return 3;
    if (inside(reinterpret_cast<void *>(&arena::elsewhere)))
        return 4;
    return 0;
}
