/* diag-mode: -c */
/* diag-flags: --target=x86_64-linux-gnu -std=c++17 */
/* -Wpsabi on the calls of C++ functions from a static helper that only a
   called function reaches (an unused helper is not checked; a vector
   through an ellipsis is refused by analysis today). */
typedef int v8 __attribute__((vector_size(32)));

void sink(v8);
static void helper(v8 *p) { sink(*p); }
void reaches(v8 *p) { helper(p); }
static void unused_helper(v8 *p) { sink(*p); }
