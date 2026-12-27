/* diag-vxx-flags: -std=c++20 */
/* [lex.ext]/10: a suffix without '_' that names no library literal, any such
   of a character literal, and a second literal make no user-defined literal */
#define PASTE(a, b) a##b
const char *a = PASTE("a", x);
char b = PASTE('a', s);
const char *c = PASTE("a", "b");
