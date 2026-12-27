// [over.oper]/4: operator functions called and named by their operator-function-ids
// std: c++20
extern "C" int printf(const char*, ...);
struct A { int v; A &operator+=(int k) { v += k; return *this; } int operator()(int x) const { return v * x; } int operator[](int i) const { return v + i; }
  int twice() { operator+=(v); return operator()(2); } bool operator==(const A&) const = default; friend bool operator<(const A&, const A&); };

bool operator<(const A &a, const A &b) { return a.v < b.v; }
A operator-(A a) { return A{-a.v}; }
namespace N { struct B { int k; }; int operator*(B b, int x) { return b.k * x; } }
struct F { int a, b; friend bool operator==(const F&, const F&); };
bool operator==(const F&, const F&) = default;
template <class T> int neg(T t) { return operator-(t).v; }
int main() {
  A a{3};
  a.operator+=(4); printf("%d %d %d\n", a.v, a.operator()(2), a.operator[](1));
  printf("%d\n", a.twice());
  A b{14}; printf("%d %d %d\n", a == b, a.operator==(b), operator<(a, b));
  bool (*lt)(const A&, const A&) = operator<; bool (*lt2)(const A&, const A&) = &operator<;
  printf("%d %d\n", lt(A{1}, A{2}), lt2(b, a));
  printf("%d %d %d\n", operator*(N::B{3}, 4), N::operator*(N::B{3}, 5), neg(a));
  printf("%d %d\n", F{1, 2} == F{1, 2}, F{1, 2} != F{1, 2});
}
