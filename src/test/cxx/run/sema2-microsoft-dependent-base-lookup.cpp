/* cxx-run-flags: -std=c++20 -fsema2 -fms-compatibility */
/* [temp.dep]/3, [impl.clang]: with -fms-compatibility an unqualified name is
   looked up in dependent bases too: types, variables, functions, qualifiers */
extern "C" int printf(const char *, ...);

int called(int, int)
{
    return -1;
}

template <typename T> struct Storage {
    typedef T Value;
    enum Kind { Small, Large };
    struct Pair {
        T first, second;
    };
    T value = 40;
    static inline T count = 7;
    int called(T a)
    {
        return static_cast<int>(a) + 1;
    }
    template <typename U> static int size_of(U)
    {
        return sizeof(U);
    }
    static int zero()
    {
        return 0;
    }
};

template <typename T> struct Derived : Storage<T> {
    Value member = 3; /* a known type of the base's template */
    int copied = value;
    int call(T a)
    {
        return called(a) + called(1); /* not ::called(int, int) */
    }
    static int of_class()
    {
        return count + zero() + size_of('c');
    }
    auto twice() -> decltype(value * 2)
    {
        return [&] { return value * 2; }();
    }
    int defaulted(int a = zero())
    {
        return a;
    }
    int typed()
    {
        Pair p{1, 2};
        auto *made = new Pair{3, 4};
        int sum = p.first + p.second + made->first + made->second;
        delete made;
        return sum + static_cast<int>(sizeof(Value)) + Value(5);
    }
};

struct Plain {
    struct Inner {
        int a, b;
        static int answer()
        {
            return 42;
        }
    };
};
template <typename T> struct OfAny : T {
    int through()
    {
        Inner *p = new Inner{6, 7};
        int sum = p->a * p->b;
        delete p;
        return sum + Inner::answer() +
               static_cast<int>(__builtin_offsetof(Inner, b));
    }
};

int main()
{
    Derived<int> d;
    d.value = 10;
    printf("%d %d %d\n", d.member, d.copied, d.call(5));
    printf("%d %d %d\n", Derived<int>::of_class(), d.twice(), d.defaulted());
    printf("%d %d\n", d.typed(), OfAny<Plain>().through());
    printf("%d\n", Derived<long>().typed());
}
