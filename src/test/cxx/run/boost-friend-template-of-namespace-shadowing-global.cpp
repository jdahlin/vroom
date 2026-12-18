// A class template declared alone in a namespace hides a global one of the
// same name, so the friend xp::mr<B> names it (boost/xpressive results_cache).
template <class B, class A> class mr { };
namespace xp {
template <class B> struct mr;
template <class B> struct nr {
    friend struct xp::mr<B>;
    int v = 3;
};
template <class B> struct mr { static int get(const nr<B> &n) { return n.v; } };
}

int main()
{
    xp::nr<int> n;
    return xp::mr<int>::get(n) == 3 ? 0 : 1;
}
