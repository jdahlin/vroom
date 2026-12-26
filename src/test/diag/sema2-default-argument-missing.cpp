/* diag-vxx-flags: -std=c++20 */
/* [dcl.fct.default]/1: a parameter's = without an initializer-clause: one
   error, and the function is declared, with a default argument no call can
   use; an array's omitted elements use it ([dcl.constexpr]/10) */
struct S {
    constexpr S(const int &a = ) {}
};
struct T {
    int n;
    constexpr T(int a = , int b = 2) : n(b) {}
    int m(int a = );
};
constexpr S element;
constexpr S empty = {};
constexpr S omitted[2] = {};
constexpr T given(1);
static_assert(given.n == 2);
int member = T(1).m() + T(1).m(1);

constexpr int f(int a = ) { return 1; }
int x = f();
static_assert(f(1) == 1);
template <class U> int g(U u, int a = , int b = 3) { return a; }
int y = g(1) + g(1, 2);
void too_many() { f(1, 2); }
