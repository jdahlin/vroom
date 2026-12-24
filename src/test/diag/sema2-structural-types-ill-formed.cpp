/* diag-vxx-flags: -std=c++20 -fsema2 -fsyntax-only */
/* [temp.param]/7: a structural type is "a literal class type with" public,
   non-mutable bases and members of structural types */
struct NoConstexpr {
    NoConstexpr();
    int x;
};
struct Destroyed {
    constexpr Destroyed()
    {
    }
    ~Destroyed();
};
struct Private {
    constexpr Private()
    {
    }

  private:
    int x = 0;
};
struct Plain {
    int x;
};
template <NoConstexpr n> struct A {};
template <Destroyed d> struct B {};
template <Private p> struct C {};
template <Plain p> struct D {};
template <NoConstexpr &r, NoConstexpr *p> struct E {};
template <class T> struct Of {
    template <T t> struct Inner {};
};
Of<Plain> fine;
/* a closure's captures are members that are not public */
template <auto x> struct S {};
template <auto x> concept Names = true;
constexpr auto none = [] { return 1; };
S<none> a;
S<[] { return 2; }> b;
S<Private{}> c;
void captures()
{
    constexpr int i = 3;
    constexpr auto copied = [i] { return i; };
    constexpr auto made = [j = 4] { return j; };
    S<copied> d;
    S<made> e;
    /* (nothing is captured) */
    S<[=] { return i; }> f;
}
