/* [temp.constr.atomic]/3: "E shall be a constant expression of type bool":
   an atomic constraint that calls constexpr functions is evaluated (V8's
   DstRangeRelationToSrcRange, libc++'s __has_native_atomic_wait) */

constexpr bool yes() { return true; }
template <class T> concept always = yes();

template <class T>
constexpr bool eight_bytes()
{
    if (alignof(T) % sizeof(T) != 0)
        return false;
    switch (sizeof(T)) {
    case 8:
        return true;
    default:
        return false;
    };
}
template <class T>
concept native_wait = __is_trivially_copyable(T) && eight_bytes<T>();

template <class T>
struct limits {
    static constexpr T lowest() { return T(-1); }
    static constexpr T max() { return T(100); }
};
template <class T, template <class> class Bounds = limits>
concept ordered = Bounds<T>::lowest() < Bounds<T>::max();

template <class T>
struct pick {
    static int which() { return 1; }
};
template <class T>
    requires native_wait<T>
struct pick<T> {
    static int which() { return 2; }
};

template <class T>
struct bounded {
    static int which() { return 3; }
};
template <class T>
    requires(limits<T>::lowest() < limits<T>::max())
struct bounded<T> {
    static int which() { return 4; }
};

static_assert(always<int>);
static_assert(native_wait<long long>);
static_assert(!native_wait<int>);
static_assert(ordered<int>);
static_assert(ordered<double>);
static_assert(!ordered<unsigned>);

int main()
{
    if (pick<int>::which() != 1 || pick<long long>::which() != 2)
        return 1;
    if (bounded<int>::which() != 4 || bounded<unsigned>::which() != 3)
        return 2;
    return 0;
}
