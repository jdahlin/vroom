/* diag-vxx-flags: -std=c++20 */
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
/* ... nor one through a pointer */
struct Y {
    int v;
};
union V {
    int i;
    Y y;
};
constexpr int pointed() { V b{1}; Y *p = &b.y; *p = Y{6}; return 0; }
constexpr int scalar() { V b{.y = {1}}; int *p = &b.i; *p = 6; return 0; }
constexpr int c = pointed();
constexpr int d = scalar();
