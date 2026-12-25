/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2 [expr.const]: why each of these is no constant expression, with
   the notes clang gives */
int f();
extern int g;
int m = 3;
const int c = 3;
const int d = c + 1;
int ok[d];
constexpr int self = self;
constexpr int mutable_read = m;
constexpr int call = f();
constexpr int undefined = g;
static_assert(m == 3);
static_assert(d / (c - 3) == 0);
enum E { big = 2147483647 + 1 };
constexpr int shifted = 1 << 40;
