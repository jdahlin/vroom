/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [lex.fcon]: a long double literal has its type; its value is not in the
   model, so what reads it is refused rather than answered */
static_assert(1.0L);
constexpr long double x = 1.0L;
