//% flags -std=c++20
/* [class.member.lookup]/3, /6: compare the declarations introduced by
   using enum, even when both enumerators have the same value. */
/* diag-differs: clang lists both candidates */
enum class E { a };
enum class F { a };
struct A { using enum E; };
struct B { using enum F; };
struct C { using enum E; };
struct Same : A, C {};
static_assert(Same::a == E::a);
struct AB : A, B {};
struct BA : B, A {};
auto x = AB::a;
auto y = BA::a;
