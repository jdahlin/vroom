//% flags -fvir-cxx=only
// [impl.clang] trivial_abi (and [abi:calls]'s register classes with a
// non-trivial constructor): what a program sees of them in one translation
// unit; the calls against clang are src/test/cxx/abi/trivial_abi.

static int log_[256];
static int count;
static void note(int v) { log_[count++] = v; }

#define TA __attribute__((trivial_abi))

struct TA S {
    S(int v) : v(v) {}
    S(const S &o) : v(o.v + 1) { note(1000 + v); }
    S(S &&o) : v(o.v) { o.v = 0; note(2000 + v); }
    S &operator=(const S &) = default;
    ~S() { note(v); }
    int v;
};

// an attribute on the declaration alone is the class's
class __attribute__((__trivial_abi__)) Forward;
class Forward {
public:
    ~Forward() { note(3); }
    Forward(const Forward &) {}
    Forward() {}
};

template <class T> struct TA Box {
    T *p;
    Box(T *p) : p(p) {}
    Box(Box &&o) : p(o.p) { o.p = nullptr; }
    ~Box()
    {
        if (p)
            note(*p);
    }
};

struct Plain {
    Plain() {}
    Plain(const Plain &) {}
};
template <class T> struct TA Maybe {
    T t;
    Maybe() {}
    Maybe(const Maybe &) {}
};

struct NA {
    int x;
};
struct TA Polymorphic {
    virtual void f() {}
    ~Polymorphic() {}
};
struct Holds {
    S s;
};

static_assert(__is_trivially_relocatable(S));
static_assert(__is_trivially_relocatable(Holds));
static_assert(__is_trivially_relocatable(Forward));
#ifdef _WIN32
// ([impl.clang]: with Microsoft's ABI a deleted copy constructor counts)
static_assert(!__is_trivially_relocatable(Box<int>));
#else
static_assert(__is_trivially_relocatable(Box<int>));
#endif
static_assert(__is_trivially_relocatable(Maybe<NA>));
static_assert(!__is_trivially_relocatable(Maybe<Plain>));
static_assert(!__is_trivially_relocatable(Polymorphic));
static_assert(!__is_trivially_copyable(S));

static int take(S a, S b) { return a.v * 10 + b.v; }
static void through(S a, bool early)
{
    S local(9);
    if (early)
        return;
}
static S make(int v) { return S(v); }
static S same(S s) { return s; }

struct Base {
    int kept;
    Base(S s) : kept(s.v) { note(100 + kept); }
};
struct Inherits : Base {
    using Base::Base;
};

struct Interface {
    virtual int run(S s) = 0;
};
struct Other {
    virtual int other() { return 0; }
};
struct Implementation : Other, Interface {
    int run(S s) override { return s.v; }
};

struct Member {
    S held;
    Member(S s) : held(static_cast<S &&>(s)) {}
};

static bool expect(const int *want, int n)
{
    bool ok = count == n;
    for (int i = 0; ok && i < n; i++)
        ok = log_[i] == want[i];
    count = 0;
    return ok;
}

#define EXPECT(...)                                                            \
    do {                                                                       \
        const int want[] = {__VA_ARGS__};                                      \
        if (!expect(want, sizeof want / sizeof *want))                         \
            return __LINE__;                                                   \
    } while (0)

// (Microsoft's ABI: the function destroys its parameters, the first one first)
#ifdef _WIN32
#define TWO_ARGUMENTS 1, 2
#else
#define TWO_ARGUMENTS 2, 1
#endif

int main()
{
    if (take(S(1), S(2)) + (note(50), 0) != 12)
        return 1;
    EXPECT(TWO_ARGUMENTS, 50);
    through(S(5), false);
    // the local, then the parameter
    EXPECT(9, 5);
    {
        S a = make(7);
        S b = same(S(8));
        note(a.v + b.v);
    }
    // same's parameter after its result's move
    EXPECT(2008, 0, 15, 8, 7);
    {
        Inherits i(S(4));
        note(i.kept);
    }
    EXPECT(104, 4, 4);
    {
        Implementation object;
        Interface &i = object;
        note(i.run(S(6)) + 20);
    }
    EXPECT(6, 26);
    {
        int (*f)(S, S) = take;
        auto lambda = [](S s) { return s.v; };
        note(f(S(1), S(2)));
        note(lambda(S(3)));
    }
    EXPECT(TWO_ARGUMENTS, 12, 3, 3);
    {
        Member m(S(11));
        note(m.held.v);
    }
    EXPECT(2011, 0, 11, 11);
    {
        int n = 77;
        Box<int> box(&n);
        auto consume = [](Box<int> b) { return *b.p; };
        note(consume(static_cast<Box<int> &&>(box)) + 1);
    }
    EXPECT(77, 78);
    return 0;
}
