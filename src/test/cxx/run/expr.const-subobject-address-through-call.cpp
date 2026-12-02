// [expr.const]/13, [basic.start.static]/2: the address of a member, or of
// an element of an array member, of a constexpr variable is a constant
// also when a constexpr call hands it on (V8's maglev shapes:
// kObjectLayout{..., base::VectorOf(kFields), ...} of a std::array's
// data()).  The variables are constant-initialized: no dynamic
// initializer writes to them before main (one did, into another
// object's copy of the inline variable in read-only memory)
struct field {
    int offset, slot;
};
template <class T> struct vec {
    constexpr vec(T *d, unsigned long n) : data(d), size(n) {}
    T *data;
    unsigned long size;
};
template <class T, unsigned long N> struct array {
    T elems[N];
    constexpr const T *begin() const { return elems; }
    constexpr unsigned long count() const { return N; }
};
template <class T, unsigned long N>
constexpr vec<const T> vector_of(const array<T, N> &a) {
    return {a.begin(), a.count()};
}
struct layout {
    explicit constexpr layout(int h, vec<const field> f, vec<const int> m)
        : header(h), fields(f), map(m) {}
    int header;
    vec<const field> fields;
    vec<const int> map;
};
struct shape {
    static constexpr array<field, 2> fields = {{{0, 0}, {8, 1}}};
    static constexpr array<int, 4> map = {{0, -1, 1, -1}};
    static constexpr layout object_layout{16, vector_of(fields),
                                          vector_of(map)};
};
struct pair {
    int a[2];
    int b;
};
constexpr const int *pass(const int *p) { return p; }
constexpr pair p = {{1, 2}, 3};
constexpr const int *to_b = pass(&p.b);
constexpr const int *to_a1 = pass(&p.a[1]);
constexpr const void *to_b_void = pass(&p.b);
int main() {
    const layout &l = shape::object_layout;
    if (l.header != 16 || l.fields.data != shape::fields.elems ||
        l.fields.size != 2 || l.fields.data[1].slot != 1)
        return 1;
    if (l.map.data != shape::map.elems || l.map.size != 4 || l.map.data[2] != 1)
        return 2;
    if (to_b != &p.b || *to_b != 3 || to_a1 != &p.a[1] || *to_a1 != 2)
        return 3;
    return to_b_void != &p.b;
}
