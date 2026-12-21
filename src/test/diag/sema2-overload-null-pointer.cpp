/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [over.ics.rank]/3.2.5 orders sequences that differ only in their
   qualification conversion: two null pointer conversions do not, so
   neither f is better (as clang) */
int f(int *);
int f(const int *);
int g() { return f(nullptr); }
int h() { return f(0); }
