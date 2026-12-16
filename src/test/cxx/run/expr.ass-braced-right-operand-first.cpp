/* [expr.ass]/1, [over.match.oper]/2: the right operand, a braced list too, is evaluated first */
/* cxx-run-flags: -std=c++17 */
int order = 0;
struct X { X() {} X(const X &) {} X &operator=(const X &) { return *this; } };
X g;
X &lhs() { order = order * 10 + 1; return g; }
X rhs() { order = order * 10 + 2; return X(); }
int main() { lhs() = {rhs()}; return order != 21; }
