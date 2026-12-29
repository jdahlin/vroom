/* diag-vxx-flags: -std=c++23 */
/* [stmt.ambig]: a statement that can be a declaration is one: what an
   undeclared qualified name at its start should name is a type */
namespace s
{
int v;
}
int f;
struct C {
    static int g;
};
void declarations(int *q)
{
    s::a1 *p1;
    s::a2 *p2 = 0;
    s::a3 *q2;
    s::a5 &r = *q;
    s::a7(f);
    s::b4(q[3]);
    s::b5(f), f;
}
void expressions()
{
    s::b8(f, f);
    s::b6(3);
    int y = s::b7(f);
}
