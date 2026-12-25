/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [class.bit]/1: a width that is no constant expression but folds to one is
   taken with a warning ([impl.clang]) */
struct A { int n; }; constexpr A a{16};
struct T { int n : reinterpret_cast<const A*>(&a)->n; };
struct U { int m : (long)(A*)6; };
struct W { int n : *new int(4); };
volatile int gv; int g=3;
struct X { int n : g; };
struct Y { int n : (long)&g; };
static_assert(sizeof(T) == 4);
