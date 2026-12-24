/* diag-vxx-flags: -std=c++20 -fsema2 -fsyntax-only */
/* [dcl.pre]/6: a failed static_assert that is a whole substatement leaves the
   function defined too */
constexpr int f(int i) { if (true) static_assert(sizeof(int) == 5); return i; }
static_assert(f(1) == 1);
