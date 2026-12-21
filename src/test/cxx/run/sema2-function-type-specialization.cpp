/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.class.spec], [temp.deduct.type]/8: function types matched by a
   partial specialization and by a call's parameter */
template <class T> struct A { static constexpr int n = 0; };
template <class T> struct A<T(int)> { static constexpr int n = 1; };
template <class R, class P> struct A<R(P, char)> { static constexpr int n = 2; };
static_assert(A<void(int)>::n == 1);
static_assert(A<long(int, char)>::n == 2);
static_assert(A<void()>::n == 0);
template <class T> void f(T (*p)(int)) {}
void g(int) {}
int main() { f(&g); return A<void(int)>::n - 1; }
