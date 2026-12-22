/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [dcl.init.list]/7.4 of the 128-bit integers to a floating-point type:
   a constant narrows where the target does not hold it */
float i{((unsigned __int128)1 << 100) + 1};
double j{(unsigned __int128)1 << 127};
double n{(1LL << 62) + 1};
/* [lex.fcon]: a long double literal and its value */
static_assert(1.0L);
constexpr long double x = 1.0L;
