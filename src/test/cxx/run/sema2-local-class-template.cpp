/* cxx-run-flags: -std=c++20 -fsema2 -fno-rtti */
/* [class.local] in templates: each instantiation of the function has a
   class of its own ([temp.inst]) */
extern "C" int printf(const char *, ...);

static int failures;
static void check(int line, int got, int want)
{
    if (got == want)
        return;
    printf("line %d: %d, not %d\n", line, got, want);
    failures++;
}
#define CHECK(got, want) check(__LINE__, got, want)

template <class T> int same(T a) { return a.get(); }
template <class T> T copied(T a) { return a; }

/* members of dependent type, a static variable and constants of the
   function, a call with an object of the class as its argument */
template <class T> int holder(T t)
{
    static int uses = 0;
    const int size = sizeof(T);
    const T offset = 2;
    struct Holder {
        T value;
        int own = size;
        Holder(T v) : value(v) { uses += 10; }
        ~Holder() { uses++; }
        int get() { return value + size + offset; }
        static int count() { return uses; }
    };
    {
        Holder h(t);
        CHECK(h.own, sizeof(T));
        CHECK(h.get(), t + int(sizeof(T)) + 2);
    }
    struct Plain {
        T value;
        int get() { return value; }
    };
    CHECK(same(Plain{t}), t);
    CHECK(copied(Plain{t}).get(), t);
    return Holder::count();
}

/* a class of a member function of a class template, and of its member
   template */
template <class T> struct Outer {
    T base;
    int plain()
    {
        struct Inner {
            T copy;
            int get() { return copy + 1; }
        };
        return Inner{base}.get();
    }
    template <class U> int both(U u)
    {
        struct Inner {
            T first;
            U second;
            int get() { return first * 10 + second; }
        };
        return Inner{base, u}.get();
    }
};

/* a nested class, one named before it is defined, virtual functions, a
   class of a member's block */
template <class T> int shapes(T t)
{
    struct Node;
    Node *last = 0;
    struct Node {
        struct Part {
            T part;
            int get() { return part; }
        };
        Part p;
        Node *next;
    };
    Node a{{t}, last};
    Node b{{T(t + 1)}, &a};
    struct Base {
        virtual int size() { return 0; }
    };
    struct Derived : Base {
        int size() override
        {
            struct Two {
                T x[2];
            };
            return sizeof(Two) / sizeof(T);
        }
    };
    Derived d;
    Base &base = d;
    return b.p.get() * 10 + b.next->p.get() + base.size();
}

/* the class of the statement taken alone, its name in each */
template <class T> int chosen(T t)
{
    if constexpr (sizeof(T) == 1) {
        struct S {
            T a;
            int get() { return a; }
        };
        return S{t}.get();
    } else {
        struct S {
            T a, b;
            int get() { return a + b; }
        };
        return S{t, t}.get();
    }
}

template <class T> auto returned(T t)
{
    struct Result {
        T value;
        int get(int scale = sizeof(T)) { return value * scale; }
    };
    return Result{t};
}
template <class T> constexpr int constant(T t)
{
    struct S {
        T a;
        constexpr int get() const { return a + 1; }
    };
    return S{t}.get();
}
static_assert(constant(3) == 4 && constant('\1') == 2);

/* [temp.inst]/2: a nested class of a class template, complete where a
   variable of it is declared */
template <class T> struct Host {
    struct Member {
        T value = 3;
        virtual int get() { return value; }
    };
    struct Further : Member {
        int more = 4;
    };
    int sum()
    {
        Further f;
        return f.get() + f.more;
    }
};
/* a function without parameters, its classes naming none of its template's */
template <class T> int plain()
{
    struct Counted {
        int n = 2;
        virtual ~Counted() {}
    };
    Counted c;
    return c.n;
}

int main()
{
    CHECK(Host<int>().sum(), 7);
    CHECK(plain<int>(), 2);
    CHECK(holder(5), 11);
    CHECK(holder(5), 22);
    CHECK(holder(char(6)), 11);
    CHECK(Outer<int>{3}.plain(), 4);
    CHECK(Outer<int>{3}.both(short(4)), 34);
    CHECK(Outer<char>{5}.both(6), 56);
    CHECK(shapes(3), 45);
    CHECK(chosen('\7'), 7);
    CHECK(chosen(7), 14);
    CHECK(returned(short(9)).get(), 18);
    CHECK(returned(9).get(1), 9);
    CHECK(same(returned(4)), 4 * int(sizeof(int)));
    if (failures)
        return 1;
    return 0;
}
