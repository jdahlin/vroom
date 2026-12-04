// [temp.explicit]/10: an explicit instantiation of a class instantiates its
// members but not its member templates, so a member of a specialization of a
// member class template is implicitly instantiated where used, even under
// an explicit instantiation declaration of the enclosing class
// ([temp.explicit]/12 leaves only the class's own members to the other
// TU).  LLVM's GCRegistry::Add<ErlangGC> (extern template class
// Registry<GCStrategy>): vcc left its constructor undefined, and llc did
// not link.  No TU here has R<G>'s explicit instantiation definition, so
// the program links only if Add<V>'s and Add2<V>::Deep's are emitted.
int count;
template <class T> struct R {
    template <class V> struct Add {
        int n;
        Add(int x) : n(x) { count += x; }
    };
    template <class V> struct Add2 {
        struct Deep {
            Deep(int x) { count *= x; }
        };
    };
};
struct G {};
extern template struct R<G>;
namespace {
struct Mine {};
}
int main()
{
    R<G>::Add<Mine> a(3);
    R<G>::Add2<Mine>::Deep d(5);
    if (a.n != 3 || count != 15)
        return 1;
    return 0;
}
