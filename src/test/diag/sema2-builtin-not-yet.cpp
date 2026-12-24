/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [lex.name]/3: a name with a double underscore, or an underscore and an
   uppercase letter, is the implementation's: one that is no builtin is
   undeclared, as any other name */
int called() { return __builtin_is_constant_evaluated(); }
int reserved() { return _Reserved; }
int undeclared() { return plain; }
