// [class.base.init]/3, /6: a delegating constructor names its class by an alias
struct S;
using Alias = S;
struct S { int v; S(int x) : v(x) {} S(long x); S(char); };
S::S(long x) : Alias(static_cast<int>(x)) {}
S::S(char c) : ::Alias(c + 1) {}
int main() { return S(3L).v + S('a').v - 101; }
