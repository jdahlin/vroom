/* diag-vxx-flags: -std=c++20 */
/* [lex.fcon]: zero with an exponent is zero, no value that underflows
   (-Wliteral-range) */
double zero[] = {0e1, 0.0e5, 0e-400, 0E+9};
float zero_float = 0e0f;
double small = 1e-400;
