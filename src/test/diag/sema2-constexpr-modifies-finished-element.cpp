/* diag-vxx-flags: -std=c++20 -fsema2 -fsyntax-only */
/* [dcl.type.cv]/4, [class.ctor]/5: an element of a constant array is const once its constructor is
   done, also while the array's other elements are made; the one under construction is not */
struct A {
    int v;
    constexpr A(int i, A *other) : v(i)
    {
        v++;
        if (other)
            other->v = 9;
    }
};
constexpr A later[2] = {{1, nullptr}, {2, const_cast<A *>(&later[0])}};
constexpr A itself[2] = {{1, nullptr}, {2, const_cast<A *>(&itself[1])}};
static_assert(itself[0].v == 2 && itself[1].v == 9);
