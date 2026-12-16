/* [class.copy.elision]/1: a member initialized by an explicit conversion function's prvalue is that object, whose move is deleted */
/* cxx-run-flags: -std=c++17 */
struct D { int v; D(int x) : v(x) {} D(D &&) = delete; };
struct S { explicit operator D() { return D(3); } };
struct X { D d; X(S s) : d(s) {} };
struct E { int v; E(int x) : v(x) {} E(const E &o) : v(o.v + 1) {} ~E() {} };
struct T { E e{5}; explicit operator E &() { return e; } };
struct Y { E e; Y(T t) : e(t) {} };
int main() { return X(S()).d.v * 10 + Y(T()).e.v != 36; }
