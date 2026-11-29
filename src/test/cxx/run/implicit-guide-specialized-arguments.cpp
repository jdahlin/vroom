/* [over.match.class.deduct]/1.1: an implicit guide is the primary
   template's constructor, also when the deduced arguments choose an
   explicit or partial specialization (V8's Tagged(heap_object_pointer)) */
struct H {
    int x;
};
template <class T> struct Tagged;
template <> struct Tagged<H> {
    Tagged(const H *p) : v(p->x) {}
    int v;
};
template <class T> struct Tagged : Tagged<H> {
    Tagged(const T *p) : Tagged<H>(p) { v += 100; }
};
template <class T> struct Box {
    Box(T *p) : v(*p) {}
    int v;
};
template <class T> struct Box<const T> {
    Box(const T *p) : v(*p + 1000) {}
    int v;
};
static int get(Tagged<H> a) { return a.v; }

int main()
{
    H h{2};
    if (get(Tagged(&h)) != 2)
        return 1;
    const int k = 5;
    Box b(&k);
    if (b.v != 1005)
        return 2;
    return 0;
}
