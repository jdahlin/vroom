/* _ExtInt is _BitInt's legacy spelling: the same types, called across files (WIDTH from the command line) */
typedef _ExtInt(WIDTH) S;
typedef unsigned _ExtInt(WIDTH) U;
_Static_assert(__builtin_types_compatible_p(S, _BitInt(WIDTH)), "signed identity");
_Static_assert(__builtin_types_compatible_p(U, unsigned _BitInt(WIDTH)), "unsigned identity");
S add(S, S);
U flip(U);
