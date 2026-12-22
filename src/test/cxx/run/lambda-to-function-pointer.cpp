// [expr.prim.lambda.closure]/7: a closure with no capture converts to a
// pointer to function in initialization, assignment, a call and operators.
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
int run(int (*f)(int), int v) { return f(v); }
int run0(int (*f)()) { return f(); }
template <class T> T tr(T (*f)(T), T v) { return f(v); }
inline int in() { int (*p)(int) = [](int x) { return x + 5; }; return p(1); }
int main() {
  int (*p)(int) = [](int x) { return x * 2; }; P("p", p(4), run([](int x) { return x + 1; }, 3));
  auto l = [](int x) { return x - 1; }; p = l; P("l", p(4), (*l)(9)); P("plus", (+[](int a) { return a; })(8)); P("in", in());
  P("run0", run0([] { return 6; })); auto q = +l; P("q", q(3), sizeof(q)); 
  long (*g)(long) = [](auto x) { return x * 3; }; P("g", (int)g(5)); 
  int (*c)(int) = static_cast<int (*)(int)>(l); P("c", c(1)); if (l) P("nn"); 
  int (*n)(int) noexcept = [](int x) noexcept { return x; }; P("n", n(2)); int (*k)(int) = [](int x) { return x + 7; }; P("k", k(2));
}
