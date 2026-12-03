// [temp.spec.partial]/1 (and [temp.expl.spec]/2): a partial specialization
// may be declared in a namespace enclosing the primary template's, the
// template found through a using-directive.
namespace lib {
template <class G> struct Traits {
    using Ref = typename G::Unknown;
};
template <class G> typename Traits<G>::Ref first(const G &g)
{
    return Traits<G>::get(g);
}
} // namespace lib

using namespace lib;

template <class D> struct Box {
    D value;
    void check() const;
    friend struct Traits<const Box<D> *>;
};

template <class D> void Box<D>::check() const
{
    using G = const Box<D> *;
    (void)first<G>(this);
}

template <class D> struct Traits<const Box<D> *> {
    using Ref = const D *;
    static Ref get(const Box<D> *const &b) { return &b->value; }
};

int main()
{
    Box<int> b{7};
    b.check();
    if (*first<const Box<int> *>(&b) != 7)
        return 1;
    return 0;
}
