/* cxx-run-requires: os!=windows */
/* (clang has no __float128 on x86_64-pc-windows-msvc; x86-64 only) */
/* cxx-run-flags: -std=gnu++20 */
/* GNU's __float128: the Q suffix and the functional cast of an extension
   type keyword ([ext:float128]) */
template<typename T> constexpr int bits = sizeof(T) * 8;

#if defined(__x86_64__)
volatile double two = 2.0;

int main()
{
    static_assert(bits<__float128> == 128);
    __float128 q = 1.5Q;
    __float128 from_double = __float128(two);
    if (static_cast<double>(q) != 1.5)
        return 2;
    if (static_cast<double>(from_double) != 2.0)
        return 3;
    return 0;
}
#else
int main() { return 0; }
#endif
