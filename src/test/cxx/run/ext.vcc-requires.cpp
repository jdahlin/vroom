// cxx-run-args: -std=c++17
// [ext:vcc_requires]: __requires is requires in every edition.
template <class T> struct Box {
    union {
        T value;
        char none;
    };
    bool has;
    Box() : none(0), has(false) {}
    Box(const Box &) __requires(__is_trivially_copyable(T)) = default;
    Box(const Box &other) __requires(!__is_trivially_copyable(T) && __is_constructible(T, const T &)) : none(0), has(other.has)
    {
        if (has)
            new (&value) T(other.value);
    }
    ~Box() __requires(__is_trivially_destructible(T)) = default;
    ~Box() __requires(!__is_trivially_destructible(T))
    {
        if (has)
            value.~T();
    }
    void *operator new(decltype(sizeof 0), void *p) { return p; }
};
inline void *operator new(decltype(sizeof 0), void *p) { return p; }
static int alive;
struct Counted {
    Counted() { alive++; }
    Counted(const Counted &) { alive++; }
    ~Counted() { alive--; }
};
struct Once {
    Once(const Once &) = delete;
};
static_assert(__is_trivially_copyable(Box<int>) && __is_trivially_destructible(Box<int>));
static_assert(!__is_trivially_constructible(Box<Counted>, const Box<Counted> &) && __is_constructible(Box<Counted>, const Box<Counted> &));
static_assert(!__is_constructible(Box<Once>, const Box<Once> &));
template <class T> __requires(sizeof(T) == 1) int pick(T) { return 1; }
template <class T> int pick(T) { return 2; }
int main()
{
    {
        Box<Counted> a;
        new (&a.value) Counted;
        a.has = true;
        Box<Counted> b(a);
        if (alive != 2)
            return 1;
    }
    return alive + pick('a') - 1 + pick(1) - 2;
}
