/* cxx-run-flags: -std=c++20 */
/* [ext:gnu_float128]: a constexpr __float128 initialized by a literal a double
   holds is a constant initialization, and reads back its value. */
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
