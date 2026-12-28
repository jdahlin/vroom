/* diag-vxx-flags: -ferror-limit=0 -std=c++20  */
/* sema2: static_assert and extern "C", as clang diagnoses them */
constexpr int N = 2;
static_assert(true);
static_assert(false);
static_assert(false, "message here");
static_assert(0);
static_assert(N > 3);
static_assert(N > 3, "too small");
static_assert((N + 1) * 2 == 7);
static_assert(1 == 2);
static_assert(N);
static_assert(N - 2);
static_assert(!N);
static_assert(0x10 == 17u);
int v = 1;
static_assert(v == 1);
static_assert(1.5 > 2.0);
static_assert('a' == 98);
static_assert(N == -3L);
void f() { static_assert(N < 0); }
struct S { static_assert(N == 0); };
constexpr double D = 1.5;
static_assert(D);
static_assert(D < 1.0);
constexpr bool B = false;
static_assert(B == true);
static_assert(1 / 0);
constexpr char C = 'b';
static_assert(C == 'a');
static_assert(-1 > 0, "neg" "ative");
constexpr unsigned U = 3;
static_assert(1, "\n");
int g();
static_assert(g() == 1);
static_assert((int)2.5 == 3);
static_assert(static_cast<int>(D) == 3);
extern "D" int unknown();
/* the condition and the message as the parse keeps them: one token,
   nested parentheses, a comma inside parentheses, adjacent
   string-literals */
static_assert(true);
static_assert(false);
static_assert(((1 == 2)), "nested");
static_assert((0, false), "comma " "inside");
static_assert(0, "concatenated " "message " "pieces");
