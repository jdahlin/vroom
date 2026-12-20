/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: [expr.ref] class member access: E1.E2 and E1->E2 of non-static
   data members, read and written, nested, of a prvalue (an xvalue), of a
   union, as a whole object copied ([class.copy.assign]) */
struct P { int x; int y; };
struct Box { char tag; P at; double scale; long tail; };
union U { int i; unsigned u; };
P make(int x, int y) { P p; p.x = x; p.y = y; return p; }
int sum(P p) { return p.x + p.y; }
void move(P *p, int dx) { p->x = p->x + dx; p->y += dx; }
Box g;
int main()
{
    P a = make(3, 4);
    move(&a, 10);
    Box b;
    b.tag = 'b';
    b.at = a;
    b.at.y = b.at.y * 2;
    b.scale = 1.5;
    b.tail = 100;
    Box *pb = &b;
    pb->at.x -= 1;
    g = b;
    U u;
    u.i = -1;
    int r = sum(a) - 27;
    r += make(5, 6).y - 6;
    r += (pb->at.x - 12) + (g.at.y - 28) + (g.tag - 'b');
    r += static_cast<int>(g.scale * 2) - 3 + static_cast<int>(g.tail - 100);
    r += static_cast<int>(u.u - 4294967295u);
    return r;
}
