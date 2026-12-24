/* cxx-run-flags: -fsema2 */
/* [dcl.fct.default]/4, [temp.inst]: functions a template's body declares, their
   default arguments made with each instantiation and distinct from those of
   other scopes; calls of them overloaded by the instantiation's types */
extern "C" int printf(const char *, ...);
void g(int a, int b) { printf("%d %d\n", a, b); }
void h(int a, long long b) { printf("%d %lld\n", a, b); }
template <class T> void f1() { void g(int, int = sizeof(T)); g(1); { void g(int = 7, int = 8); g(); } g(2); }
template <class... T> void f2() { void g(int, int = 5); void g(int = 4, T...); g(); }
template <class... T> void f3() { void g(int = 4, T...); void g(int, int = 5); g(); g(1); }
template <class T> void f4(T t) { void h(int, T = sizeof(T)); h(1); void h(int = 3, T); h(); }
template <class T> void f6() { void g(int, int = T::x); }

void h(int a, int b) { printf("i%d %d\n", a, b); }
template <class T> void k4(T t) { void h(int, T); h(1, t); }
template <class T> void k5(T t) { void h(int, T); void h(int, char); h(1, t); }
template <class T> void k6(T t) { void h(int, T); h(1, 2); }
int main() { f1<char>(); f1<int>(); f2<int>(); f3<int>(); f4(2LL); f1<int>(); k4(2); k4(3LL); k5(4LL); k6(5LL); k6(6); }
