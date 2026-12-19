/* cxx-run-flags: -std=c++20 */
// [class.protected]/1: a derived class constructs its base subobject with a
// protected constexpr constructor template, whose body is analysed on the
// way (boost leaf diagnostic_info_).
struct A { constexpr A(int) {} };
struct B : A { protected: template <class C> constexpr B(int i, C) : A(i) {} };
struct D : B { constexpr D(int i, int c) : B(i, c) {} };
D mk() { return D(1, 2); }
int main() { return 0; }
