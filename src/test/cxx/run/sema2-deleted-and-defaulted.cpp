/* cxx-run-flags: -std=c++20 -fsema2 -fno-rtti */
/* [dcl.fct.def.delete]: deleted function templates, members and friends take
   part in overload resolution; [dcl.fct.def.default]/5: a class template's
   members defaulted after their first declaration */
extern "C" int printf(const char *, ...);

template <class T> int only_int(T) = delete;
template <> int only_int(int i)
{
    return i + 1;
}
template <class T> constexpr bool takes = requires(T t) { only_int(t); };
static_assert(takes<int>);
static_assert(!takes<long>);
static_assert(!takes<char>);

struct Guarded {
    int set(int v) { return v; }
    template <class T> int set(T) = delete;
    template <class T> friend int look(const Guarded &, T) = delete;
    friend int look(const Guarded &, int v) { return v * 2; }
    friend int never(const Guarded &) = delete;
};
template <class T>
constexpr bool sets = requires(Guarded g, T t) { g.set(t); };
template <class T>
constexpr bool looks = requires(Guarded g, T t) { look(g, t); };
template <class T> constexpr bool nevers = requires(T t) { never(t); };
static_assert(sets<int> && !sets<double>);
static_assert(looks<int> && !looks<double>);
static_assert(!nevers<Guarded>);

int copies, destroyed;
struct Counted {
    int n = 5;
    Counted() = default;
    Counted(const Counted &other) : n(other.n) { copies++; }
    Counted &operator=(const Counted &other)
    {
        n = other.n;
        copies += 10;
        return *this;
    }
    ~Counted() { destroyed++; }
};

template <class T> struct Holder {
    T item;
    int count = 3;
    Holder();
    Holder(const Holder &);
    Holder &operator=(const Holder &);
    ~Holder();
};
template <class T> Holder<T>::Holder() = default;
template <class T> Holder<T>::Holder(const Holder &) = default;
template <class T> Holder<T> &Holder<T>::operator=(const Holder &) = default;
template <class T> Holder<T>::~Holder() = default;

struct Message {
    int value = 4;
    void old() = delete("use value");
};

struct Base {
    virtual int f() { return 1; }
    virtual void g() = delete;
    virtual ~Base() = default;
};
struct Derived : Base {
    int f() override { return 2; }
    void g() override = delete;
};

int main()
{
    if (only_int(4) != 5)
        return 1;
    Guarded g;
    if (g.set(3) != 3 || look(g, 4) != 8)
        return 2;
    {
        Holder<Counted> a;
        if (a.item.n != 5 || a.count != 3)
            return 3;
        a.item.n = 8;
        a.count = 9;
        Holder<Counted> b(a);
        if (b.item.n != 8 || b.count != 9 || copies != 1)
            return 4;
        b.item.n = 1;
        a = b;
        if (a.item.n != 1 || copies != 11)
            return 5;
    }
    if (destroyed != 2)
        return 7;
    Message message;
    if (message.value != 4)
        return 8;
    Derived d;
    Base &b = d;
    if (b.f() != 2)
        return 9;
    printf("ok\n");
    return 0;
}
