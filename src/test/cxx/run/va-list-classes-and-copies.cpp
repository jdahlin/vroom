/* [cstdarg.syn]: a list read past the argument registers, of classes in general and vector
   registers and in memory, copied, and passed on by its own type */
extern "C" int printf(const char *, ...);
struct P { int x, y; };
struct Big { long a, b, c; };
struct H { double a, b; };
long sum(int count, ...)
{
    __builtin_va_list list;
    __builtin_va_start(list, count);
    long total = 0;
    for (int i = 0; i < count; i++)
        total = total * 3 + __builtin_va_arg(list, int);
    __builtin_va_end(list);
    return total;
}
double mixed(const char *, ...)
{
    __builtin_va_list list, second;
    __builtin_va_start(list, "");
    __builtin_va_copy(second, list);
    double t = __builtin_va_arg(list, double);
    P p = __builtin_va_arg(list, P);
    Big b = __builtin_va_arg(list, Big);
    H h = __builtin_va_arg(list, H);
    long v = __builtin_va_arg(list, long);
    double u = __builtin_va_arg(second, double);
    __builtin_va_end(list);
    __builtin_va_end(second);
    return t + p.x * 10 + p.y * 100 + b.a + b.b * 2 + b.c * 3 + h.a + h.b * 7 + v + u;
}
static int through(int n, __builtin_va_list list) { int t = 0; while (n--) t = t * 2 + __builtin_va_arg(list, int); return t; }
int pass(int n, ...) { __builtin_va_list l; __builtin_va_start(l, n); int r = through(n, l); __builtin_va_end(l); return r; }
int main()
{
    P p{1, 2}; Big b{3, 4, 5}; H h{0.5, 1.5};
    long a = sum(12, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12);
    double m = mixed("", 2.25, p, b, h, 1000L);
    int t = pass(9, 1, 2, 3, 4, 5, 6, 7, 8, 9);
    printf("%ld %g %d\n", a, m, t);
    return a != 398574 || m != 1251.5 || t != 1013;
}
