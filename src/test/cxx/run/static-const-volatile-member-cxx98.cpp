/* cxx-run-flags: -std=c++98 */
/* [class.static.data]/4 (C++98): a static const volatile integral member
   takes an in-class initializer; its definition holds that value, read
   as a volatile object. */
struct C {
    static const volatile int cvi = 3;
    static const int vi = 4;
};
const volatile int C::cvi;
int main()
{
    int a[C::vi];
    a[0] = C::cvi;
    if (a[0] != 3 || sizeof a != 4 * sizeof(int))
        return 1;
    return 0;
}
