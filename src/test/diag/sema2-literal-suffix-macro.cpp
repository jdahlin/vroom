/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [lex.ext]: "a"i is a user-defined literal although i names a macro: no
   literal operator, not a pointer plus one */
#define i +1
auto x = "a"i;
