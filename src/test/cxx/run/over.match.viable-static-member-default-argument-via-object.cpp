/* [over.match.viable]/2, [expr.ref]/1: a static member function with a
   default argument, called through an object expression (p->f(x), r.f(x), or
   a class type's operator->), takes its default (V8's Map::SetPrototype). */
struct Tag {};
struct M {
    static int sum(Tag *, M *, int x, int bonus = 10) { return x + bonus; }
};
template <class T> struct Handle {
    T *p;
    T *operator->() const { return p; }
};

int main()
{
    M m;
    Tag t;
    M *p = &m;
    Handle<M> h{p};
    if (p->sum(&t, p, 1) != 11)
        return 1;
    if (m.sum(&t, p, 2) != 12)
        return 2;
    if (h->sum(&t, p, 3) != 13)
        return 3;
    if (h->sum(&t, p, 3, 1) != 4)
        return 4;
    return 0;
}
