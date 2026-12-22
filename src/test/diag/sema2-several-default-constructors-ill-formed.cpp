/* diag-vxx-flags: -fsema2 -std=c++20 -fsyntax-only */
/* [class.default.ctor]/2.7: overload resolution to find M's default
   constructor results in an ambiguity */
struct M { M(int = 3); M(long = 4, int = 1); };
struct D { M m; };
struct E : M {};
struct F { M m; F() {} };
D d;
E e;
/* (an implicit default constructor may use a private one of a friend's) */
class Q { Q(int = 1); friend struct R; };
struct R : Q {};
R r;
