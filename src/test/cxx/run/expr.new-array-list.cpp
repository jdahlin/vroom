// new T[n]{...}: the array list-initialized ([expr.new]/22, [dcl.init.aggr]), the other elements value-
// initialized.
extern "C" int printf(const char *, ...);
struct T {
    int v;
    T(int v = 0) : v(v) { printf("C%d\n", v); }
    ~T() { printf("D%d\n", v); }
};
struct P {
    int a, b;
};
int main()
{
    T *p = new T[3]{1, 2, 3};
    delete[] p;
    T *q = new T[4]{7};
    delete[] q;
    int *i = new int[5]{1, 2};
    printf("%d %d %d\n", i[0], i[1], i[4]);
    delete[] i;
    P *r = new P[3]{{1, 2}, {3}};
    printf("%d %d %d\n", r[0].b, r[1].a, r[2].b);
    delete[] r;
    const char **s = new const char *[2]{"x"};
    printf("%s %d\n", s[0], s[1] == nullptr);
    delete[] s;
}
