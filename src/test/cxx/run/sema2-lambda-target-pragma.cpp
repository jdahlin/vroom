/* cxx-run-flags: -std=c++20 -fsema2 */
/* cxx-run-requires: cpu=x86_64, feature=ssse3 */
/* [ext:clang_pragma_attribute]: a region's target("...") with
   apply_to=function is a lambda's operator() too */
typedef long long V __attribute__((__vector_size__(16)));
typedef char B __attribute__((__vector_size__(16)));
typedef short W __attribute__((__vector_size__(16)));

#pragma clang attribute push(__attribute__((target("ssse3"))),               \
                             apply_to = function)
__attribute__((always_inline)) static inline W madd(B a, B b)
{
    return (W)__builtin_ia32_pmaddubsw128(a, b);
}

int doubled(int x)
{
    auto once = [](int a) {
        B bytes = {static_cast<char>(a)};
        B two = {2};
        return madd(bytes, two)[0];
    };
    return once(x);
}

int tripled(int x)
{
    auto any = [](auto a) {
        B bytes = {static_cast<char>(a)};
        B three = {3};
        return madd(bytes, three)[0];
    };
    return any(x);
}
#pragma clang attribute pop

int main()
{
    return doubled(4) + tripled(4) - 20;
}
