/* [dcl.init.aggr]/5.1: a default member initializer that names members of
   the aggregate being initialized, nested aggregates too */
extern "C" int printf(const char *, ...);

struct Inner {
    int a = 2;
    int b = a * 10;
    int *p = &b;
};
struct Outer {
    int first = 7;
    Inner inner = {first};
    int sum = first + inner.b + *inner.p;
};
struct Holder {
    Outer one = {};
    Outer two = {1, {4}};
};

int main()
{
    Holder h = {};
    printf("%d %d %d %d %d %d\n", h.one.inner.a, h.one.inner.b, h.one.sum,
           h.two.inner.a, h.two.inner.b, h.two.sum);
    return h.two.inner.p != &h.two.inner.b;
}
