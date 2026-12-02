// [namespace.udecl]/15, [over.match.funcs]/4: a base's functions brought in
// beside the class's own member template of the name take the derived
// class's object, so a non-template ties with the template's specialization
// and wins by [over.match.best]/2.4 (abseil btree_set_container::extract)
extern "C" int printf(const char *, ...);

struct Base {
    int extract(int *p) { return 1; }
    int extract(const int *p) { return 2; }
};
struct C : Base {
    template <class K> int extract(const K &k) { return 10; }
    using Base::extract;
    int g(int *p) { return extract(p); }
};

template <class T> struct TBase {
    int extract(int *p) { return 1; }
    int extract(const int *p) { return extract(const_cast<int *>(p)) + 1; }
};
template <class T> struct TSet : TBase<T> {
    using super_type = TBase<T>;
    template <class K = T> int extract(const K &k) { return 10; }
    using super_type::extract;
};
template <class T> struct TMap : TSet<T> {
    using super_type = TSet<T>;
    using super_type::super_type;
};

int main()
{
    int i = 0;
    const int *ci = &i;
    C c;
    TSet<long> s;
    TMap<long> m;
    printf("%d %d %d %d\n", c.extract(&i), c.extract(ci), c.extract(5L),
           c.g(&i));
    printf("%d %d %d %d\n", s.extract(&i), s.extract(ci), s.extract(5L),
           m.extract(5L));
}
