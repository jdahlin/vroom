struct pair { int x, y; };
struct wide { long long x, y; };
int combine(int, int, int, int, int, int);
double weighted(double, double, double, double, double);
struct pair adjust(struct pair, int);
int callback(int (*)(int, int), int, int);
struct wide widen(struct wide, long long);
double mixed(int, double, int, double, int, double);
long long sum_variadic(int, ...);
double sum_floats(int, ...);
static int multiply(int a, int b) { return a * b; }
int exercise(void)
{
    struct pair p = {12, 21};
    struct pair q = adjust(p, 3);
    if (combine(1, 2, 3, 4, 5, 6) != 91) return 1;
    if (weighted(1, 2, 3, 4, 5) != 55) return 2;
    if (q.x != 15 || q.y != 18) return 3;
    if (callback(multiply, 6, 7) != 43) return 4;
    struct wide w = { 123, 456 };
    w = widen(w, 11);
    if (w.x != 134 || w.y != 445) return 5;
    if (mixed(1, 2, 3, 4, 5, 6) != 21) return 6;
    if (sum_variadic(6, 10, 20, 30, 40, 50, 60) != 210) return 7;
    if (sum_floats(5, 1.0, 2.0, 3.0, 4.0, 5.0) != 15.0) return 8;
    return 0;
}
