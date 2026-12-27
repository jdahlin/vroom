// [expr.prim.lambda.capture]: captures by copy, by reference, of this, *this,
// arrays and class objects, init-captures and defaults, and no capture of a
// constant that is not odr-used.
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
int g = 3;
struct S {
    int m = 5;
    int run(int k) {
        auto a = [this, k] { return m + k; };
        auto b = [*this, k]() mutable { m += k; return m; };
        auto c = [=] { return m * k; };
        auto d = [&] { m++; return [&] { m += k; return this->m; }(); };
        int r = a() + b() + c() + d();
        P("S", r, m);
        return r;
    }
};
int counter() {
    int n = 0;
    auto inc = [&n](int by) -> int { n += by; return n; };
    inc(1); inc(2);
    auto copy = [n]() mutable { return ++n; };
    copy(); int c = copy();
    P("counter", n, c);
    auto init = [x = n * 2, &y = n] { y++; return x + y; };
    P("init", init(), n);
    const int k = 7;
    constexpr int j = 9;
    auto f = [] { return k + j; };
    auto h = [&] { const int *p = &k; return *p + j; };
    P("const", f(), h());
    P("sizes", sizeof(f), sizeof(h));
    int arr[3]; arr[0]=1; arr[1]=2; arr[2]=3;
    auto ar = [arr] { return arr[0] + arr[1] * arr[2]; };
    arr[0] = 100;
    P("arr", ar(), sizeof(ar));
    auto nest = [&, c] { return [=] { return n + c + g; }(); };
    P("nest", nest());
    return [] { return 42; }();
}
struct D { int v; D(int v) : v(v) {} D(const D &o) : v(o.v + 1) { P("copy", v); } ~D() { P("~D", v); } };
void cls() {
    D d(10);
    auto a = [d] { return d.v; };
    P("a", a());
}
int gl = [] { return 11; }();
inline int fi(int x) { auto l = [x](int y) { return x * y; }; return l(3) + [x] { return x; }(); }
int main() { S s; s.run(2); P("m", counter()); cls(); P("g", gl, fi(4)); [] { P("void"); }(); }
