/* [ext:gnu_va_arg] [expr.call]/12 va_arg of a trivially copyable class
   (an empty one too) and of a wide enumeration. */
struct P { int a, b; };
struct Big { long v[5]; };
struct M { double d; long l; };
struct E {};
enum class W : long { x = 5 };
static long f(int n, ...)
{
    __builtin_va_list ap;
    __builtin_va_start(ap, n);
    P p = __builtin_va_arg(ap, P);
    Big b = __builtin_va_arg(ap, Big);
    M m = __builtin_va_arg(ap, M);
    __builtin_va_arg(ap, E);
    W w = __builtin_va_arg(ap, W);
    int last = __builtin_va_arg(ap, int);
    __builtin_va_end(ap);
    return p.a + p.b * 10 + b.v[4] * 100 + (long)m.d * 1000 + m.l * 10000 + (long)w * 100000 + last * 1000000;
}
int main()
{
    P p{1, 2};
    Big b{{1, 2, 3, 4, 5}};
    M m{3.0, 4};
    return f(1, p, b, m, E(), W::x, 7) != 7543521;
}
