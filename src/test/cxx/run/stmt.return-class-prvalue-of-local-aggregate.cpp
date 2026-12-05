// The result object a return statement builds in place is the caller's
// object; the local variables destroyed after it ([stmt.return]/3,
// [stmt.jump]/2) may update it, and those updates stay: LLVM's
// LoopUtils.cpp returns std::make_pair(First, Second) of PointerBounds,
// and destroying First unlinks its TrackingVH from the list the result's
// handles are in.  No copy of the result's bytes is held across the
// destructions and stored back.
struct link {
    link *partner = nullptr;
    int value = 0;
    link() {}
    link(const link &o) : partner(nullptr), value(o.value) {
        /* the copy is the source's partner, as a use list's neighbour */
        const_cast<link &>(o).partner = this;
    }
    ~link() {
        if (partner)
            partner->value += 100;
    }
};
struct bounds {
    link start;
    int *stride;
};
template <class A, class B> struct pair {
    A first;
    B second;
    pair(const A &a, const B &b) : first(a), second(b) {}
};
static pair<bounds, int> made_in_place(int v)
{
    bounds local;
    local.start.value = v;
    return pair<bounds, int>(local, v);
}
static pair<bounds, int> named(int v)
{
    bounds local;
    local.start.value = v;
    pair<bounds, int> r(local, v);
    return r;
}
int main()
{
    pair<bounds, int> a = made_in_place(1);
    if (a.first.start.value != 101)
        return 1;
    pair<bounds, int> b = named(2);
    return b.first.start.value == 102 ? 0 : 2;
}
