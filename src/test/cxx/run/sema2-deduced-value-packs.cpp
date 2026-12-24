/* cxx-run-flags: -fsema2 */
/* [temp.param]/17, [temp.deduct.type]/17: the values deduced for template <T... V>
   have the types of the enclosing pack, one each */
template <class... T> struct A { template <T... V> void f(int (&... a)[V]) {  } template <T... V> static constexpr int g(int (&... a)[V]) { return (0 + ... + (int)V); }
 template <T... V> int h(...) { return 1; } template <T... V> int h(int (&... a)[V]) { return 2; } };
template <class T> struct B { template <T... V> void f(int (&... a)[V]) {  } };
int main() { int x[1], y[2], z[300]; A<int, long>().f(x, y); A<char, short>().f(x, y); B<char>().f(x, y); B<long>().f(); A<>().f();
return A<int, int>::g(x, y) - 3; }
