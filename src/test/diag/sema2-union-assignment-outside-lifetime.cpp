/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [class.union]/6: an assignment does not begin the lifetime of a member whose
   class has no trivial default constructor */
struct X {
    int v;
    constexpr X(int i) : v(i) {}
};
union U {
    int i;
    X x;
    constexpr U() : i(1) {}
};
constexpr int converted() { U b; b.x = 6; return b.x.v; }
constexpr int member() { U b; b.x.v = 6; return b.x.v; }
constexpr int a = converted();
constexpr int b = member();
