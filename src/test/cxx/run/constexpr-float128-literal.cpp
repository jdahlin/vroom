/* cxx-run-requires: os!=windows */
/* cxx-run-flags: -std=c++20 */
/* [ext:gnu_float128]: a constexpr __float128 initialized by a literal a double
   holds is a constant initialization, and reads back its value. */
/* (x86-64 only: clang has no __float128 on aarch64) */
#if defined(__x86_64__)
constexpr __float128 z = 2.5Q;
constexpr __float128 w = 3.141592653589793238462643383279502884Q;
int main()
{
    __float128 a = z;
    if (a != 2.5Q)
        return 1;
    __float128 b = w;
    if (b < 3.14Q || b > 3.15Q)
        return 2;
    return 0;
}
#else
int main() { return 0; }
#endif
