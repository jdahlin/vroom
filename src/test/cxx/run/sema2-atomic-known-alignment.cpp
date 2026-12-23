/* cxx-run-flags: -std=c++20 -fsema2 */
/* [ext:clang_atomic]: an object of four bytes whose type is two
   aligned is accessed inline where the address expression shows its
   alignment, as clang does: a libatomic call would not link here */
namespace std
{
template <class T> constexpr T *__addressof(T &r) noexcept
{
    return __builtin_addressof(r);
}
} // namespace std

struct T4 {
    unsigned short k;
    unsigned char a, b;
};
struct Member {
    alignas(4) T4 v;
};
struct Array {
    char c;
    alignas(4) T4 v[3];
};
struct Derived : Member {
};
struct __attribute__((aligned(4))) Whole {
    T4 v;
};

template <class T> struct Atomic {
    alignas(sizeof(T)) T v;
    T load() const
    {
        T r;
        __atomic_load(std::__addressof(v), std::__addressof(r), __ATOMIC_SEQ_CST);
        return r;
    }
};

static Member global;
alignas(4) static T4 variable;
alignas(4) static T4 array[2];

static bool round_trip(T4 *unused, const T4 &expected, const T4 &got)
{
    (void)unused;
    return got.k == expected.k && got.a == expected.a && got.b == expected.b;
}

#define CHECK(n, object)                                                  \
    {                                                                     \
        T4 in = {n, 2, 3}, out = {0, 0, 0}, old = {0, 0, 0};              \
        __atomic_store(object, &in, __ATOMIC_SEQ_CST);                    \
        __atomic_load(object, &out, __ATOMIC_SEQ_CST);                    \
        if (!round_trip(nullptr, in, out))                                \
            return n;                                                     \
        T4 next = {100, 4, 5};                                            \
        __atomic_exchange(object, &next, &old, __ATOMIC_SEQ_CST);         \
        if (!round_trip(nullptr, in, old))                                \
            return n + 100;                                               \
        if (!__atomic_compare_exchange(object, &next, &in, false,         \
                                       __ATOMIC_SEQ_CST,                  \
                                       __ATOMIC_SEQ_CST))                 \
            return n + 200;                                               \
    }

static int check(Member *p, Member &r, Array *h, Derived *d, Whole *w, int i)
{
    CHECK(1, &global.v)
    CHECK(2, &p->v)
    CHECK(3, &r.v)
    CHECK(4, __builtin_addressof(p->v))
    CHECK(5, std::__addressof(p->v))
    CHECK(6, &variable)
    CHECK(7, array)
    CHECK(8, &array[i])
    CHECK(9, &h->v[0])
    CHECK(10, &h->v[i])
    CHECK(11, h->v)
    CHECK(12, &d->v)
    CHECK(13, &w->v)
    CHECK(14, &*&p->v)
    CHECK(15, &p->v + 0)
    return 0;
}

int main()
{
    Member m{};
    Array h{};
    Derived d{};
    Whole w{};
    if (int failed = check(&m, m, &h, &d, &w, 1))
        return failed;
    Atomic<T4> a{{7, 8, 9}};
    T4 got = a.load();
    return got.k == 7 && got.b == 9 ? 0 : 50;
}
