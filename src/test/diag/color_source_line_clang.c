/* diag-vxx-flags: -fcolor-diagnostics -fdiagnostics-style=clang */
/* the quoted line in clang's colours: keywords, literals and comments, not
   names or C++'s words */
int f(int class) { /* block */ const void *s = L"w" "x"; return 0x1fULL / 0 + 'a' + sizeof(s) + 1.5f + class; } // line
/* a comment
   that ends here */ static int g(void) { return __LINE__ / 0 + __func__[0]; }
#if 1 / 1 /* directive */
#warning quoted "text" 42
#endif
