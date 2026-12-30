//% flags -fexceptions -frtti
/* cxx-run-flags: -std=c++20 */
/* [class.temporary]/6: a temporary lives as long as the reference bound to it,
   also when the reference is bound through an operand of ?: or a cast,
   and when the reference is a member of the object that ?: initializes.  The exit status is the number of the first check that failed */
int live;
struct G {
    int v;
    explicit G(int v) : v(v)
    {
        ++live;
    }
    G(const G &) = delete;
    virtual ~G()
    {
        v = -1;
        --live;
    }
};
struct D : G {
    using G::G;
};
struct R {
    const D &r;
};
const G outer(1);

/* one object of the two is made, and alive until the block's end */
static int cast_operand(bool c)
{
    const G &a = c ? (const G &)G(5) : outer;
    return a.v * 10 + live;
}
static int cast_operands(bool c)
{
    const G &a = c ? static_cast<const G &>(G(5)) : static_cast<const G &>(G(6));
    return a.v * 10 + live;
}
static int to_derived()
{
    auto &&b = static_cast<D &&>(static_cast<G &&>(D(6)));
    return b.v * 10 + live;
}
static int dynamically()
{
    auto &&b = dynamic_cast<D &&>(static_cast<G &&>(D(7)));
    return b.v * 10 + live;
}
static int member(bool c)
{
    R s = c ? R{D(3)} : R{D(4)};
    return s.r.v * 10 + live;
}
static int of_static(bool c)
{
    static R s = c ? R{D(3)} : R{D(4)};
    return s.r.v * 10 + live;
}

int main(int argc, char **)
{
    bool yes = argc > 0;
    if (cast_operand(yes) != 52 || live != 1)
        return 1;
    if (cast_operand(!yes) != 11 || live != 1)
        return 2;
    if (cast_operands(yes) != 52 || cast_operands(!yes) != 62 || live != 1)
        return 3;
    if (to_derived() != 62 || live != 1)
        return 4;
    if (dynamically() != 72 || live != 1)
        return 5;
    if (member(yes) != 32 || member(!yes) != 42 || live != 1)
        return 6;
    if (of_static(yes) != 32 || of_static(!yes) != 32 || live != 2)
        return 7;
    return 0;
}
