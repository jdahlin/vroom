/* diag-vxx-flags: -std=c++98 */
/* A narrowing conversion is an error since C++11: C++98 converts. */
template <bool> struct S {
};
S<100> a;
struct T {
    char c;
};
T t = {300};
int f(char c)
{
    switch (c) {
    case 300:
        return 1;
    }
    return 0;
}
