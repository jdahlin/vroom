/* cxx-run-flags: -std=c++20 -fsema2 */
// [basic.scope.block]/1, [stmt.if]: an if statement that is the else substatement of another
// declares a name the first one's condition or init-statement has
extern "C" int printf(const char *, ...);
struct A { int v; }; struct B { int v; };
template <class T> T *cast(void *p, int kind) { return kind == T::kind ? static_cast<T *>(p) : nullptr; }
struct X { static const int kind = 1; int v; }; struct Y { static const int kind = 2; int v; };
int plain(void *o, int k)
{
    if (X *p = cast<X>(o, k)) return p->v;
    else if (Y *p = cast<Y>(o, k)) return p->v + 100;
    else if (int p = k) return p;
    return -1;
}
struct S { int n; ~S() { printf("~%d ", n); } };
template <class T> int with_init(T o)
{
    if (S s{o}; s.n == 1) return 1;
    else if (S s{o + 10}; s.n == 12) return 2;
    else while (S *s = nullptr) return s->n;
    return 0;
}
int main()
{
    X x{5}; Y y{6};
    printf("%d %d %d %d\n", plain(&x, 1), plain(&y, 2), plain(&y, 7), plain(&y, 0));
    printf("%d\n", with_init(1)); printf("%d\n", with_init(2)); printf("%d\n", with_init(3));
}
