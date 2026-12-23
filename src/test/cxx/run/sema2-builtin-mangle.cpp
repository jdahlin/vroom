/* cxx-run-flags: -std=c++20 -fsema2 -w */
/* cxx-run-requires: os!=windows */
/* sema2: [impl.clang]: a built-in function named in an expression of a
   signature is mangled L_Z<name>E, of any spelling, a declared library
   function by its name */
extern "C" int printf(const char *, ...);
extern "C" void *memcpy(void *, const void *, __SIZE_TYPE__);
template <class T> auto a(T *p) -> decltype(__atomic_load_n(p, 0)) { return *p; }
template <class T> auto b(T *p) -> decltype(__sync_fetch_and_add(p, 1)) { return *p; }
template <class T> auto c(T p) -> decltype(__builtin_abs(p)) { return p; }
template <class T> auto e(T p) -> decltype(__builtin_abs(0), T()) { return p; }
template <class T> auto f(T *p) -> decltype(__c11_atomic_load((_Atomic(T) *)p, 0)) { return *p; }
template <class T> auto g(T p) -> decltype(memcpy(p, p, 1)) { return p; }
template <class T> auto h(T p) -> decltype(__builtin_memcpy(p, p, 1)) { return p; }
template <class T> auto i(T p, int *q) -> decltype(__atomic_load(q, p, 0)) { __atomic_load(q, p, 0); }
int x; char bytes[4]; void *px = bytes;
template <class T> auto k(T p) -> decltype(__builtin_strlen(p)) { return 1; }
template <class T> auto l(T p) -> decltype(sizeof(__builtin_constant_p(p)), 1) { return 1; }
template <class T> auto m(T p) -> decltype(__builtin_addressof(p)) { return &p; }
int main()
{
    x = 7;
    int values = a(&x) + b(&x) + c(-1);
    e(1);
    f(&x);
    g(px);
    h(px);
    int copy = 0;
    i(&copy, &x);
    k("a");
    l(1);
    m(1);
    printf("%d %d %d\n", values, x, copy);
}
