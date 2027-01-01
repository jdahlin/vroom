// [temp.inst]/3: a class template's specialization has its members' declarations
// from its instantiation on.  Of a template in a system header v++ makes those
// of a member function, member function template or typedef where the name is
// first looked up (TemplateRules::declare_waiting): no program sees it.
extern "C" int printf(const char *, ...);

# 1 "members.h" 1 3
template <class T> struct Traits {
    using pointer = T *;
    static pointer none() { return nullptr; }
};

struct Base {
    int plain() { return 1; }
    virtual int replaced() { return 1; }
    virtual ~Base() {}
};

template <class T> class Box
{
    /* declared before what it names is looked up by anything else */
    typename Traits<T>::pointer at;

  public:
    using value_type = T;
    using pointer = typename Traits<value_type>::pointer;
    /* (a data member's and a function's names, a member of an anonymous union's) */
    union {
        T held;
        char bytes[sizeof(T)];
    };
    Box(T v) : at(nullptr), held(v) {}

    /* overloads, a template among them, in the order written */
    int pick(int) { return 1; }
    template <class U> int pick(U) { return 2; }
    int pick(const char *) { return 3; }
    int pick(T *, int = 7) { return 4; }

    /* the type of one names another, and itself */
    T get() { return held; }
    auto first() -> decltype(this->get()) { return get(); }
    template <class U> auto call(U u) -> decltype(u(get())) { return u(get()); }
    int down(int n) { return n ? down(n - 1) + 1 : 0; }

    bool operator==(const Box &o) const { return held == o.held; }
    bool operator!=(const Box &o) const { return !(*this == o); }
    T operator*() const { return held; }
    Box &operator+=(const T &v) { held += v; return *this; }
    operator bool() const { return held != T(); }

    static int count() { return sizeof(value_type); }
    int kept() { return 10; }
    struct Inner {
        value_type v;
        value_type twice() { return v + v; }
    };
    friend int seen(Box &b) { return b.kept(); }
};

/* overrides without `virtual` */
template <class T> struct Derived : Base {
    int replaced() { return 2; }
    using Base::plain;
    int plain(int) { return 3; }
};

/* what is refused for one argument is so only where it is named */
template <class T> struct Detected {
    template <class U> static char test(typename U::value_type *);
    template <class U> static long test(...);
    static const bool value = sizeof(test<T>(nullptr)) == 1;
};
# 76 "temp-inst-members-on-lookup.cpp" 2

template <> int Box<short>::kept() { return 20; }
template <> template <> int Box<short>::pick<long>(long) { return 30; }

template struct Derived<char>;
template class Box<unsigned>;
extern template class Box<long>;
template class Box<long>;

template <class B>
concept HasGet = requires(B b) { b.get(); };
template <class B>
concept HasPut = requires(B b) { b.put(); };
static_assert(HasGet<Box<float>> && !HasPut<Box<float>>);
static_assert(Detected<Box<double>>::value && !Detected<int>::value);

/* the address of one, and a member that hides none of another's */
template <class T> struct Use : Box<T> {
    using Box<T>::Box;
    using typename Box<T>::value_type;
    using Box<T>::pick;
    value_type pick(Use *) { return this->get(); }
};

int main()
{
    Box<int> b(5);
    int failed = 0;
    auto check = [&](int line, bool ok) {
        if (!ok)
            printf("line %d\n", line), failed++;
    };
    int i = 0;
    check(__LINE__, b.pick(1) == 1 && b.pick(1.0) == 2 && b.pick("") == 3 &&
                        b.pick(&i) == 4 && b.pick(&i, 1) == 4);
    check(__LINE__, b.first() == 5 && b.call([](int x) { return x + 1; }) == 6);
    check(__LINE__, b.down(4) == 4 && Box<int>::count() == sizeof(int));
    Box<int> c(6);
    check(__LINE__, b != c && *c == 6 && *(b += 1) == 6 && b == c && b);
    int (Box<int>::*kept)() = &Box<int>::kept;
    check(__LINE__, (b.*kept)() == 10 && seen(b) == 10);
    Box<short> s(1);
    check(__LINE__, s.kept() == 20 && s.pick(1L) == 30 && s.pick('a') == 2);
    Box<int>::Inner inner{21};
    check(__LINE__, inner.twice() == 42);
    Derived<int> d;
    Base &base = d;
    check(__LINE__, base.replaced() == 2 && d.plain() == 1 && d.plain(0) == 3);
    Use<int> u(9);
    check(__LINE__, u.pick(&u) == 9 && u.pick("") == 3);
    Box<int>::pointer p = &i;
    check(__LINE__, p == &i && b.bytes[0] == 6);
    return failed;
}
