/* [class.temporary]/4, [class.conv.fct]: a conversion function called on a
   prvalue of a class in a namespace-scope initializer; the temporary lives
   until the end of the initialization, */
extern "C" int printf(const char *, ...);
struct B {
    int v;
    operator int() const { return v; }
};
int g = 9;
struct D {
    operator int &() { return g; }
};
struct T {
    int v;
    operator int() const { return v; }
};
int a = B{7};
int &ir = D();
int c = T{5} + 1;
int main()
{
    printf("%d %d %d\n", a, ir, c);
    return a + ir + c == 22 ? 0 : 1;
}
