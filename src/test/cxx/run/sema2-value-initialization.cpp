/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: [dcl.init]/8.2: T() of a class without constructors: zero, then
   its default member initializers (as an aggregate from {}), also of a
   member and of an argument */
struct P { int x; int y = 4; double d; };
struct Q { P p; int z; };
int take(P p) { return p.x + p.y + static_cast<int>(p.d); }
int main()
{
    P a = P();
    Q q = Q();
    int r = take(P());
    return (a.x != 0) + 2 * (a.y != 4) + 4 * (q.p.y != 4) + 8 * (q.z != 0) + 16 * (r != 4);
}
