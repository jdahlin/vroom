/* cxx-run-flags: -std=c++20 -fsema2 */
/* a namespace's enumeration defined outside it, an init-capture named in the
   lambda-declarator, an atomic placeholder, the address of a conversion
   function beside a conversion template, a member of a class made in its own
   default member initializer's neighbour */
extern "C" int printf(const char *, ...);

namespace N { enum E : unsigned char; }
enum N::E : unsigned char { e = 3, f = 4 };

struct S {
    int n = 7;
    operator int() { return n; }
    template <class T> operator T() { return T(n + 1); }
};

int plain(int n) { return n; }

template <class... T> int packs(T... values)
{
    auto l = [... v = values](auto a) noexcept(noexcept(plain(v...))) {
        return a + plain(v...);
    };
    return l(1) + 100 * noexcept(l(1));
}

int main()
{
    printf("%d %d %d\n", N::e, f, (int)sizeof(N::E));
    auto l = [n = 5](auto a) noexcept(noexcept(n + 1)) { return n + a; };
    printf("%d %d\n", l(2), noexcept(l(2)));
    printf("%d\n", packs(20));
    _Atomic auto counter = 5;
    counter += 2;
    printf("%d %d\n", (int)counter, (int)sizeof counter);
    int (S::*convert)() = &S::operator int;
    S s;
    printf("%d\n", (s.*convert)());
}
