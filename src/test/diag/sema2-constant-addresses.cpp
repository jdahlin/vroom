/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2 [expr.const]/11: addresses in constant expressions, and what the
   builtins read through them ([impl.clang]) */
int x = 1;
constexpr int *cp = &x;
constexpr const int &j = x;
static_assert(cp == &j);
static_assert(__builtin_labs(-3L) == 3);
static_assert(__builtin_strlen("ab") == 2);
static_assert(__builtin_constant_p(__builtin_memcmp("a", "a", 1)));
static_assert(__builtin_strlen("ab") == 3);
