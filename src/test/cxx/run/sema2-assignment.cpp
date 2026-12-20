/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: [expr.ass] simple and compound assignment of arithmetic and
   pointer objects: globals, locals, parameters, references, through a
   pointer, volatile, chained (right to left), an assignment as an lvalue,
   E1 evaluated once (counted), narrowing and floating values.  The exit
   status is the number of wrong values */
int global = 1;
volatile int seen;
int counted;
int *next(int *p)
{
    counted = counted + 1;
    return p;
}
int simple(int x)
{
    int y;
    y = x;
    global = y + 1;
    return y + global;
}
int compound(int x)
{
    int r = 100;
    r += x;
    r -= 2;
    r *= 3;
    r /= 5;
    r %= 7;
    r <<= 4;
    r >>= 1;
    r &= 0x3c;
    r |= 0x101;
    r ^= 0x11;
    return r;
}
int narrowing()
{
    char c = 0;
    c = 300;
    unsigned char u = 250;
    u += 10;
    short s = 1;
    s *= 1000;
    s *= 1000;
    return c + u + s;
}
double floating(double d)
{
    float f = 1.5f;
    f += d;
    d *= f;
    int i = 0;
    i = d;
    i += 0.75;
    return d + i;
}
int references(int x)
{
    int &r = x;
    r = r * 10;
    r += 1;
    int a = 0, b = 0;
    a = b = r;
    (a = 5) += 2;
    return a + b + x;
}
int pointers()
{
    int a = 1, b = 2;
    int *p = &a;
    *p = 7;
    p = &b;
    *p += 3;
    *next(p) += 4;
    *next(&a) *= 2;
    return a * 100 + b + counted * 1000;
}
int volatiles()
{
    seen = 1;
    seen += 2;
    int v = seen;
    return v;
}
/* [expr.ass]/1: "The right operand is sequenced before the left
   operand": the right operand's effects come before the object is
   formed, and of E1 op= E2 before E1 is read */
int order_x;
int order_y;
int *order_place()
{
    order_x = 4;
    return &order_y;
}
int order_change()
{
    order_x = 2;
    return 3;
}
int order_compound()
{
    int v = 1;
    v += (v = 2);
    return v;
}
int order_simple()
{
    *order_place() = order_change();
    return order_x;
}
int order_compound_place()
{
    *order_place() += order_change();
    return order_x * 10 + order_y;
}

int main()
{
    int wrong = (simple(5) != 11) + (global != 6);
    wrong = wrong + (compound(4) != 312) + (narrowing() != 17008);
    wrong = wrong + (floating(2.0) != 14.0);
    wrong = wrong + (references(4) != 89);
    wrong = wrong + (pointers() != 3409) + (volatiles() != 3);
    wrong = wrong + (order_compound() != 4) + (order_simple() != 4);
    wrong = wrong + (order_compound_place() != 46);
    /* [expr.ass]/1, /6: the inner assignment and the address of the
       outer object each have a side effect. Evaluate both exactly once. */
    int a = 2, b = 3;
    counted = 0;
    *next(&a) += (*next(&b) *= (a + 1));
    wrong = wrong + (a != 11) + (b != 9) + (counted != 2);
    return wrong;
}
