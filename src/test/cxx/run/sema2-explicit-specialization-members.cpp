/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.expl.spec]/16: member templates of a class template's
   specialization, specialized */
template <class T> struct A {
    template <class U> int g(U) { return 1; }
    template <class U> struct B {
        int h() { return 1; }
    };
    template <class U> static constexpr int v = 1;
    int call() { return g(0) + B<int>().h() + v<int>; }
};

template <> template <class V> int A<int>::g(V x) { return static_cast<int>(sizeof x) + 1; }
template <> template <class V> struct A<int>::B {
    V kept;
    int h() { return 7; }
};
template <> template <class V> constexpr int A<int>::v = static_cast<int>(sizeof(V));

struct Z {};
template <> template <> int A<int>::g(Z) { return 30; }

/* a declaration, defined later */
template <> template <class U> int A<char>::g(U);
int early() { return A<char>().g(0); }
template <> template <class U> int A<char>::g(U) { return static_cast<int>(sizeof(U)); }

static int member_templates()
{
    if (A<long>().call() != 3)
        return 1;
    if (A<int>().g('a') != 2 || A<int>().g(1) != 5 || A<int>().g(Z{}) != 30)
        return 2;
    if (A<int>::B<char>().h() != 7 || sizeof(A<int>::B<double>) != 8)
        return 3;
    static_assert(A<int>::v<char> == 1 && A<int>::v<double> == 8);
    static_assert(A<long>::v<double> == 1);
    if (A<int>().call() != 5 + 7 + 4)
        return 4;
    if (early() != 4)
        return 5;
    return 0;
}

/* [temp.expl.spec]/1: a constexpr static data member, a member enumeration,
   a conversion function, a constructor and a member class template that the
   class template only declares */
template <class T> struct M {
    static constexpr int c = 1;
    enum E : int;
    enum class S : int { s0 };
    operator T() { return T(); }
    M() {}
    int made = 0;
    template <class X> struct B;
};
template <> constexpr int M<int>::c = 5;
template <> enum M<int>::E : int { e1 = 2 };
template <> enum class M<int>::S : int { s1 = 3 };
template <> M<int>::operator int() { return 9; }
template <> M<int>::M() : made(4) {}
template <> template <class X> struct M<int>::B {
    X x;
    int i;
};
static_assert(M<int>::c == 5 && M<long>::c == 1);
static_assert(M<int>::e1 == 2 && static_cast<int>(M<int>::S::s1) == 3);
static_assert(sizeof(M<int>::B<long>) == 2 * sizeof(long));

/* /3: a specialization declared in the class of the template */
struct Holder {
    template <class T> int f() { return 1; }
    template <> int f<char>() { return 2; }
    template <class T> struct N {
        static constexpr int n = 3;
    };
    template <> struct N<char> {
        static constexpr int n = 4;
    };
};

int main()
{
    if (int failed = member_templates())
        return failed;
    const int *c = &M<int>::c;
    M<int> m;
    int converted = m;
    if (*c != 5 || converted != 9 || m.made != 4)
        return 10;
    Holder holder;
    if (holder.f<int>() != 1 || holder.f<char>() != 2)
        return 11;
    if (Holder::N<int>::n != 3 || Holder::N<char>::n != 4)
        return 12;
    return 0;
}
