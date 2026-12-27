// [expr.prim.lambda]: type-constraints, requires-clauses and default template
// arguments of a generic lambda, and throw() of a lambda-declarator.
extern "C" int putchar(int);
static void number(int n)
{
    if (n < 0) {
        putchar('-');
        n = -n;
    }
    if (n > 9)
        number(n / 10);
    putchar('0' + n % 10);
}
static void P(const char *name, int a = 0, int b = 0)
{
    for (; *name; name++)
        putchar(*name);
    putchar(' ');
    number(a);
    putchar(' ');
    number(b);
    putchar('\n');
}
template <class T> concept Small = sizeof(T) <= 4;
template <class T, class U> concept Same = __is_same(T, U);
int main() {
  auto a = []<Small T>(T t) { return t + 1; }; P("a", a(1));
  auto b = []<class T>(T t) requires Small<T> { return t + 2; }; P("b", b(1));
  auto c = []<class T> requires Same<T, long> (T t) { return (int)t + 3; }; P("c", c(4L));
  auto d = []<class T = int, int N = 3>(int k) { return (int)sizeof(T) * N + k; }; P("d", d(1));
  auto e = []() throw() { return 6; }; P("e", e(), noexcept(e()));
}
