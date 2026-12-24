/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [dcl.enum]/2: a namespace's unscoped enumeration defined outside it */
namespace N { enum E : int; enum F : int; inline namespace I { enum G : int; } }
enum N::E : int { e };
enum N::G : int { g };
int e_twice = N::e + e + g + N::g;
enum N::Missing : int {};

/* an opaque member enumeration of a specialization */
template <int I> struct Enums { enum class Q : unsigned; enum class R { r }; };
template <int I> struct Uses { using Enums<I>::Q::nothing; };
Uses<1> uses_opaque;
template <int I> struct Uses2 { using Enums<I>::R::absent; using Enums<I>::R::r; };
Uses2<1> uses_absent;

/* [temp.friend]/4: a friend two specializations define */
template <class T> struct Twice { friend void twice(int) {} };
Twice<int> once_;
Twice<char> again;

/* [over.over]: beside a conversion function template */
struct S1 { operator int(); template <class T> operator T(); };
auto undecided = &S1::operator int;
int (S1::*decided)() = &S1::operator int;

/* an atomic placeholder is deduced from a value */
template <class T> concept Never = false;
void atomics(_Atomic(int) q)
{
    _Atomic auto x = 5;
    static_assert(__is_same(decltype(x), _Atomic(int)));
    _Atomic auto &y = q;
    _Atomic Never auto z = 5;
}

/* a base in error is no base */
template <class> struct One;
struct Many : __make_integer_seq<One, int, 3> { int m; };
Many many;
int m = many.m;

/* an init-capture in the lambda-declarator */
int captured(int n)
{
    auto l = [f = n](auto a) noexcept(noexcept(f)) { return f; };
    static_assert(noexcept(l(1)));
    return l(1);
}

/* a class's own object in its default member initializer */
struct Self { int k = [] { return Self().k; }(); };
