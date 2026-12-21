/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: [dcl.init]/8.2: T() of a class without a user-provided default
   constructor: zero-initialized, then default-initialized by the implicit
   default constructor when that is non-trivial (default member
   initializers, a virtual table pointer), as clang does; aggregates and
   not, of a member and of an argument; noexcept ([except.spec]/7) */
struct P { int x; int y = 4; double d; };
struct Q { P p; int z; };
class Hidden {
    int a;
    int b = 9;
  public:
    int sum() const { return a + b; }
};
struct Plain { int u, v; };
struct Poly { int w; virtual int get() const { return w + 1; } };
int take(P p) { return p.x + p.y + static_cast<int>(p.d); }
static_assert(noexcept(P()), "");
static_assert(noexcept(Plain()), "");
int main()
{
    P a = P();
    Q q = Q();
    Hidden h = Hidden();
    Plain plain = Plain();
    Poly poly = Poly();
    int r = take(P());
    return (a.x != 0) + 2 * (a.y != 4) + 4 * (q.p.y != 4) + 8 * (q.z != 0) +
           16 * (r != 4) + 32 * (h.sum() != 9) + 64 * (plain.u + plain.v) +
           128 * (poly.get() != 1);
}
