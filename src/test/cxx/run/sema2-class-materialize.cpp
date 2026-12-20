/* cxx-run-flags: -std=c++20 -fsema2 */
/* [dcl.init.ref]/5.3, [conv.rval]: the copy assignment's const X& bound
   to a prvalue materializes a temporary, made before the left operand is
   evaluated; chained assignments bind the lvalue result */
struct S { int x, y; };
S *p;
S make(int v) { S s; s.x = v; s.y = p->x; return s; }
S *dest() { p->x = 9; return p; }
int main()
{
    S a; a.x = 1; a.y = 2; p = &a;
    S b; b.x = 5; b.y = 6;
    *dest() = make(3);
    b = a;
    S c; c = b = make(7);
    return a.x * 1000 + a.y * 100 + b.y * 10 + c.x != 3137;
}
