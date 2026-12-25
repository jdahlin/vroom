/* cxx-run-flags: -std=c++17 */
/* [dcl.type.class.deduct]/1, [stmt.ranged]/1: a for-range-declaration's class
   template arguments are deduced from *begin, by the guides too (WebKit's
   for (Ref anchor : anchors)) */
template <class T> struct Ref {
    T *object;
    Ref(T &o) : object(&o) { o.count++; }
    Ref(const Ref &o) : object(o.object) { object->count += 10; }
    ~Ref() { object->count--; }
};
template <class T> struct Pointer {
    T *object;
    Pointer(T *o) : object(o) {}
};
template <class T> struct Wide {
    T value;
    Wide(short v);
};
Wide(short) -> Wide<long>;
template <> Wide<long>::Wide(short v) : value(v) {}

struct Node {
    int count = 0;
};
template <class T> int through(T &nodes)
{
    int seen = 0;
    for (Ref node : nodes)
        seen += node.object->count;
    return seen;
}
int main()
{
    Node nodes[3];
    int seen = 0;
    for (Ref node : nodes)
        seen += node.object->count;
    if (seen != 3 || nodes[0].count || through(nodes) != 3)
        return 1;
    Node *pointers[2] = {&nodes[0], &nodes[2]};
    for (Pointer p : pointers)
        p.object->count = 4;
    if (nodes[0].count != 4 || nodes[1].count || nodes[2].count != 4)
        return 2;
    short shorts[] = {1, 2};
    long sum = 0;
    for (Wide w : shorts) {
        static_assert(sizeof(w.value) == sizeof(long));
        sum += w.value;
    }
    /* a specialization of the template already: a copy */
    Ref<Node> refs[1] = {nodes[1]};
    for (Ref r : refs)
        sum += r.object->count;
    return sum - 3 - 11;
}
