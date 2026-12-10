/* cxx-run-flags: -std=c++98 */
/* sizeof and __is_constructible define no implicit member, so an
   ill-formed one is not reported (CodeRabbit on #1208). */
extern "C" int printf(const char *, ...);
struct A {
    A() {}

private:
    A(const A &);
    A &operator=(const A &);
};
struct B {
    A a;
    B() {}
};
int main()
{
    B x, y;
    int assigned = sizeof(x = y);
    int constructible = __is_constructible(B, const B &);
    printf("%d %d\n", assigned, constructible);
    return 0;
}
