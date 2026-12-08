/* cxx-run-vflags: -fvir-cxx=only */
/* [dcl.init.aggr]/5.1: after a union member's list, a later default member
   initializer's `this` is the enclosing aggregate again. */
extern "C" int printf(const char *, ...);

union U {
    int x;
};

struct S {
    int a;
    U u;
    int b = a;
};

__attribute__((noinline)) void lists(int p)
{
    S s{p, {22}};
    printf("%d %d %d\n", s.a, s.u.x, s.b);
}

int main(int argc, char **) { lists(11 * argc); }
