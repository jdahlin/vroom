/* diag-mode: -c */
/* diag-vxx-flags: -std=c++20 -fsema2 -Wno-vla-cxx-extension */
/* [ext:clang_vla]: an array's end would give an alloca's block back, in
   the array's block and in one inside it */
void use(void *, int *);
void same(int n) { int a[n]; use(__builtin_alloca(4), a); }
void nested(int n) { int a[n]; { use(__builtin_alloca(4), a); } }
