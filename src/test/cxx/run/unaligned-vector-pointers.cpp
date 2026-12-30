// A pointer to a typedef-name of alignment 1 reads from any address, however the pointer was come by; one to the
// type itself, in the same translation unit, may claim the type's alignment.  An aligned load of these would trap.
typedef int V __attribute__((vector_size(16)));
typedef V U __attribute__((aligned(1)));
typedef U *Pointer;
struct Holder {
    U *held;
    Pointer named;
    U *many[2];
};
template <class T> struct Cell {
    T value;
    T *address()
    {
        return &value;
    }
};

static V aligned(const V *a, const V *b)
{
    return *a + *b;
}
static V parameter(V x, U *p)
{
    return x + *p;
}
static V name(V x, Pointer p)
{
    return x + *p;
}
static V reference(V x, U &r)
{
    auto *p = &r;
    return x + *p;
}
static V casts(V x, void *q)
{
    auto *p = static_cast<U *>(q);
    U *w = (U *)q;
    auto again = p;
    return x + *p + *w + *again + *reinterpret_cast<Pointer>(q);
}
static V decltypes(V x, void *q, U *like)
{
    auto p = static_cast<decltype(like)>(q);
    __typeof__(like) w = (__typeof__(like))q;
    return x + *p + *w;
}
static V members(V x, Holder &h)
{
    auto p = h.held;
    auto n = h.named;
    auto [one, two, three] = h;
    for (auto each : h.many)
        x += *each;
    return x + *p + *n + *one + *two + *three[1];
}
template <class T> static V deduced(V x, T p)
{
    T q = p;
    auto r = (T)(void *)p;
    return x + *q + *r;
}
template <class T> static V given(V x, void *q)
{
    auto p = static_cast<T *>(q);
    auto cell = static_cast<Cell<T> *>(q)->address();
    return x + *p + *cell;
}

alignas(16) static char bytes[64];

static bool is(V v, int each)
{
    return v[0] == each && v[1] == each * 2 && v[2] == each * 3 &&
           v[3] == each * 4;
}

int main()
{
    V one = {1, 2, 3, 4}, none = {};
    void *volatile at = bytes + 1;
    void *q = at;
    __builtin_memcpy(q, &one, sizeof one);
    U *p = (U *)q;
    if (!is(aligned(&one, &one), 2))
        return 1;
    if (!is(parameter(none, p), 1) || !is(name(none, p), 1))
        return 2;
    if (!is(reference(none, *p), 1))
        return 3;
    if (!is(casts(none, q), 4))
        return 4;
    if (!is(decltypes(none, q, p), 2))
        return 5;
    Holder h = {p, p, {p, p}};
    if (!is(members(none, h), 7))
        return 6;
    if (!is(deduced(none, p), 2) || !is(deduced(none, h.held), 2))
        return 7;
    if (!is(given<U>(none, q), 2))
        return 8;
    if (!is([](V x, auto r) { auto s = r; return x + *s; }(none, p), 1))
        return 9;
    return 0;
}
