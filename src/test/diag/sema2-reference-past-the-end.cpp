/* diag-vxx-flags: -std=c++26 */
/* [impl.clang]: in a constant expression a parameter may refer to one past the end of an object, a variable or a member may not */
constexpr int first(const int &a, const int &) { return a; }
constexpr bool parameter() { int x = 1; const int *end = &x + 1; return first(x, *end) == 1; }
static_assert(parameter());
constexpr bool of_array() { int x[2] = {1}; return first(*x, *(x + 2)) == 1; }
static_assert(of_array());
constexpr bool variable() { int x = 1; const int &r = *(&x + 1); return true; }
static_assert(variable());
