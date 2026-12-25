/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2: a variable read in its own initializer, directly or around a
   cycle, is no constant: the evaluation ends with clang's notes (it used
   to recurse until the stack ran out) */
const int a = a;
static_assert(a);
constexpr int d = d;
extern const int e;
constexpr int f = e;
const int g = g + 1;
constexpr int h = g;
