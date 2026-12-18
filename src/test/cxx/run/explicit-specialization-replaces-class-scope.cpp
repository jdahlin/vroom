/* [temp.expl.spec]: a specialization for one class replaces the one the
   class template gives its member template: its body runs. */
template<int> struct A {
 template<int> constexpr int f() const { return 1; }
 template<> constexpr int f<0>() const { return 2; }
};
template<> template<int> constexpr int A<0>::f() const { return 3; }
template<> template<> constexpr int A<0>::f<0>() const { return 4; }
int main() { A<0> a; A<1> b; return !(a.f<0>() == 4 && b.f<0>() == 2 && a.f<1>() == 3); }
