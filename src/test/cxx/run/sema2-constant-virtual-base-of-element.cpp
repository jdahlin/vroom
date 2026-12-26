/* [class.mi]/4, [expr.const]: a virtual base of an array's element, at its
   address as a constant and at run time */
struct V { int v = 7; };
struct D : virtual V { int d; };
struct E : D { int e; };
D a[3];
E b[2][2];
constinit V *p0 = a, *p1 = a + 1, *p2 = &a[2], *q = &b[1][0], *r = static_cast<D *>(&b[1][1]);
int main()
{
    V *volatile x0 = a, *volatile x1 = a + 1, *volatile x2 = &a[2], *volatile y = &b[1][0];
    D *volatile d = &b[1][1];
    V *volatile z = d;
    return !(p0 == x0 && p1 == x1 && p2 == x2 && q == y && r == z && p2->v == 7);
}
