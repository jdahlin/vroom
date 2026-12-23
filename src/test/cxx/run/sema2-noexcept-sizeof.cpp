/* cxx-run-flags: -std=c++20 -fsema2 -w */
/* sema2: [expr.comma]/1 a written comma whose right operand is a sizeof
   keeps the left one's effects; [ext:clang_vla] the bounds a variably sized
   size is measured after are no exception of the noexcept operand's */
extern "C" int printf(const char *, ...);
int thrown = 2;
int f()
{
    return ++thrown;
}
static_assert(!noexcept((f(), sizeof(int))));
static_assert(noexcept(sizeof(int[f()])));
static_assert(noexcept(sizeof(int[f()][3])));
static_assert(!noexcept((int (*)[f()])nullptr));
template <class T> constexpr bool measured()
{
    return noexcept(sizeof(T[f()]));
}
static_assert(measured<int>());
template <class T> constexpr bool written()
{
    return !noexcept((f(), sizeof(T)));
}
static_assert(written<int>());

void h(int m)
{
    static_assert(noexcept(sizeof(int[f()])));
    static_assert(!noexcept((f(), sizeof(int[m]))));
    static_assert(!noexcept((f(), sizeof(long))));
    static_assert(!noexcept(sizeof(int[m]), f()));
    printf("%d\n", static_cast<int>(sizeof(int[f()]) / sizeof(int)));
}

int main()
{
    h(1);
    printf("%d\n", thrown);
}
