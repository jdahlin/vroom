/* cxx-run-flags: -std=c++20 */
/* [temp.inst]/4: a template's own definition makes no object, so it needs no destructor of a class
   whose member type is incomplete (Skia's skottie::PropertyHandle); each instantiation needs those
   of what it makes, also where nothing it makes depends on a parameter.  [expr.delete]: deleting an
   object whose class only declares its destructor needs no subobject's */
struct Incomplete;
template <class T> void unref(T *p)
{
    if (p)
        p->unref();
}
template <class T> struct Pointer {
    T *p = nullptr;
    Pointer() = default;
    Pointer(Pointer &&o) : p(o.p) { o.p = nullptr; }
    ~Pointer() { unref(p); }
};
template <class V> struct Handle {
    explicit Handle(Pointer<Incomplete> r) : member(static_cast<Pointer<Incomplete> &&>(r)) {}
    ~Handle();
    const Pointer<Incomplete> member;
};
struct Holder {
    virtual void on(Handle<int> *) {}
    template <class V> Handle<V> *get() { return nullptr; }
};
template <class V> void in_template(Pointer<Incomplete> r)
{
    Pointer<Incomplete> moved(static_cast<Pointer<Incomplete> &&>(r));
}
void drop(Holder &h) { delete h.get<int>(); }
template <> Handle<int>::~Handle();

static int gone;
template <int N> struct Counted {
    int v = 1;
    Counted() {}
    explicit Counted(int i) : v(i) {}
    ~Counted() { gone += N; }
};
template <class T> struct Within {
    T t;
};
template <class V> void makes()
{
    Counted<1> variable(1);
    static_cast<void>(Counted<10>(2));
    Within<Counted<100>> defaulted;
    Within<Counted<1000>> listed{};
}
template <class V> struct Makes : Counted<10000> {
    Counted<100000> member;
    Makes() : Counted<10000>(3), member(4) {}
};

struct Incomplete {
    void unref() {}
};
template <> Handle<int>::~Handle() {}

int main()
{
    Holder h;
    drop(h);
    makes<int>();
    if (gone != 1111)
        return 1;
    {
        Makes<int> m;
        if (m.v != 3 || m.member.v != 4)
            return 2;
    }
    if (gone != 111111)
        return 3;
    return 0;
}
