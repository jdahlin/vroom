//% skip when=arch:wasm32 why=asserts LP64's layout (clang fails its checks too)
/* [impl.clang], [expr.const]/5: an address as an integer is
   followed only where __builtin_constant_p asks; predefined names in a lambda's
   exception specification are the enclosing function's */
using Integer = __INTPTR_TYPE__;
int x;
constexpr Integer number(const void *p)
{
    return __builtin_constant_p(1) ? (Integer)p : (Integer)p;
}
constexpr int *pointer(Integer n)
{
    return __builtin_constant_p(1) ? (int *)n : (int *)n;
}
static_assert(!__builtin_constant_p(number(&x)));
static_assert(__builtin_constant_p(pointer(123)));
static_assert(!__builtin_constant_p(number(&x) + 1));
static_assert(__builtin_constant_p(number(nullptr)));
static_assert(__builtin_constant_p(number("foo")));
static_assert(pointer(number(&x)) == &x);

template <class T> int names()
{
    static constexpr auto pretty = sizeof(__PRETTY_FUNCTION__);
    auto same = []() noexcept(sizeof(__PRETTY_FUNCTION__) == pretty) {};
    static_assert(noexcept(same()));
    auto length = []() noexcept(sizeof(__func__) == 6) {};
    static_assert(noexcept(length()));
    return 0;
}
int main()
{
    return names<int>() + names<long>();
}
