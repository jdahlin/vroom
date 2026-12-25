/* cxx-run-flags: -std=c++20 -fsema2 */
// [class.union.anon]/4: a nested class's default member initializers are none of
// the union's variant members'
extern "C" int printf(const char *, ...);
union U {
    struct Part { int a = 1; int b = 2; } part;
    struct { int c = 3; int d = 4; };
    long all;
    U() {}
};
int main() { U::Part p; U u; printf("%d %d %d %d\n", p.a, p.b, u.c, u.d); }
