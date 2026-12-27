/* [basic.def.odr]/4: the name of a variable usable in constant expressions is
   no odr-use where the lvalue-to-rvalue conversion is applied to an expression
   of "non-class type": a constexpr object that is copied as a whole is
   captured, one whose scalar member is read is not */
extern "C" int printf(const char *, ...);

struct Delta {
    long n;
    explicit constexpr Delta(long n) : n(n) {}
};
struct Aggregate {
    long a, b;
};
struct Empty {};
struct Holds {
    Delta d;
};

long sum(int, Delta d)
{
    return d.n;
}
long sum(Aggregate a)
{
    return a.a * a.b;
}
long nothing(Empty)
{
    return 5;
}

template <class F> long run(F f)
{
    return f();
}

struct Test {
    long at = 1000;
    long set(Delta d)
    {
        return at -= d.n;
    }
    void body()
    {
        constexpr Delta timeout(20);
        auto call = [&, more = 2] { return set(timeout) + more; };
        static_assert(sizeof(call) > sizeof(void *) * 2);
        printf("%ld\n", run(call));
        printf("%ld\n", run([=, this] { return set(timeout); }));
    }
};

int main()
{
    constexpr Delta d(7);
    constexpr Aggregate a{6, 7};
    constexpr Empty e{};
    constexpr Holds h{Delta(9)};
    auto by_value = [&] { return sum(1, d); };
    auto aggregate = [&] { return sum(a); };
    auto empty = [&] { return nothing(e); };
    auto member = [&] { return sum(1, h.d); };
    auto variable = [&] {
        Delta copy = d;
        return copy.n;
    };
    auto returned = [&] { return a; };
    auto scalar = [&] { return a.a + h.d.n; };
    auto nested = [&] { return run([&] { return sum(2, d); }); };
    auto copied = [=] { return sum(a); };
    static_assert(sizeof(by_value) == sizeof(void *));
    static_assert(sizeof(aggregate) == sizeof(void *));
    static_assert(sizeof(empty) == sizeof(void *));
    static_assert(sizeof(member) == sizeof(void *));
    static_assert(sizeof(variable) == sizeof(void *));
    static_assert(sizeof(returned) == sizeof(void *));
    static_assert(sizeof(scalar) == 1);
    static_assert(sizeof(nested) == sizeof(void *));
    static_assert(sizeof(copied) == sizeof(Aggregate));
    printf("%ld %ld %ld %ld %ld %ld %ld %ld %ld\n", run(by_value),
           run(aggregate), run(empty), run(member), run(variable),
           returned().b, run(scalar), run(nested), run(copied));
    Test().body();
}
