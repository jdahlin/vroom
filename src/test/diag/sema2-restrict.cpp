/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2: [ext:gnu_restrict] __restrict of a type that is no pointer
   (clang's message) */
void d(int __restrict x) {}
__restrict char c;
