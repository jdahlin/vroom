// [temp.expl.spec]/7, [temp.inst]/2, [temp.class.spec.match]: a class template
// specialization that a default template argument names (Info<R>, in the type
// of `m`) needs no complete type there; an explicit specialization declared
// after that is the class a later use completes, and KI::hash in the member's
// body finds its member (llvm's DenseMap<AA::RangeTy, ...> with a
// DenseMapInfo<AA::RangeTy> declared after the header that names the map).
template <class T> struct Info {
};
template <class K, class KI = Info<K>> struct Map {
    unsigned f(const K &k) { return KI::hash(k) + sizeof(KI); }
    K key;
};

struct R {
    int a;
};

Map<R> *m;

template <> struct Info<R> {
    static unsigned hash(const R &r) { return static_cast<unsigned>(r.a); }
    char pad[7];
};

// a partial specialization declared after the naming is the one used, too
template <class T> struct Wrap {
    static int v() { return 1; }
};
template <class T, class W = Wrap<T *>> struct Holder {
    int get() { return W::v(); }
};
Holder<char> *h;
template <class T> struct Wrap<T *> {
    static int v() { return 40 + static_cast<int>(sizeof(T)); }
};

int main()
{
    Map<R> object;
    m = &object;
    R r{3};
    if (m->f(r) != 3u + 7u)
        return 1;
    Holder<char> held;
    h = &held;
    if (h->get() != 41)
        return 2;
    return 0;
}
