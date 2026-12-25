/* cxx-run-flags: -std=c++20 -fsema2 */
// [class.union]/6: an assignment begins the lifetime of a member that is no class, of one with a trivial default constructor and
// of an array of such; one with another constructor is assigned where it is alive
struct X {
    int v;
    constexpr X(int i) : v(i) {}
};
struct T {
    int v, w;
};
union U {
    int i;
    X x;
    T t;
    T ts[2];
    constexpr U() : i(1) {}
    constexpr U(X y) : x(y) {}
};
constexpr int assigned()
{
    U b;
    b.t = T{1, 2};
    b.ts[1] = T{3, 4};
    b.ts[0].v = 5;
    U c(X(7));
    c.x = X(8);
    c.x.v += 1;
    X *p = &c.x;
    *p = X(*p);
    return b.ts[0].v * 100 + b.ts[1].w * 10 + c.x.v;
}
static_assert(assigned() == 549);
int main() { return assigned() - 549; }
