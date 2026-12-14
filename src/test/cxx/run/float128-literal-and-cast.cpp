/* cxx-run-requires: cpu=x86_64 */
/* cxx-run-flags: -std=gnu++20 */
/* GNU's __float128: the Q suffix and the functional cast of an extension
   type keyword ([ext:float128]) */
template<typename T> constexpr int bits = sizeof(T) * 8;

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
