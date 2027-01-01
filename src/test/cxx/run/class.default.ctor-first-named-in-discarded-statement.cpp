// [basic.def.odr], [stmt.if]: a discarded statement uses nothing, so the
// defaulted constructors it names are defined by the first use after it, with
// the constructors they call (Boost.OpenMethod's test_dispatch: a
// std::vector's, which did not link).

int made;

template <class T> struct Counted {
    T value;
    Counted() : value() { made++; }
};

struct Implicit {
    Counted<int> counted;
};
struct Defaulted {
    Counted<long> counted;
    Defaulted() = default;
};
struct Derived : Counted<char> {
};
struct Initialized {
    Counted<short> counted{};
};
template <class T> struct Vector {
    Counted<T> held;
    Vector() = default;
};
template <class T> inline Vector<unsigned> of_template;

struct Constant {
    int a = 3;
    constexpr Constant() = default;
};

int main()
{
    if constexpr (sizeof(int) == 1) {
        Implicit a;
        Defaulted b;
        Derived c;
        Initialized d;
        constexpr Constant e;
        static_assert(e.a == 3);
        return of_template<int>.held.value;
    }
    if (made != 1)
        return 1;
    Implicit a;
    Defaulted b;
    Derived c;
    Initialized d;
    constexpr Constant e;
    static_assert(e.a == 3);
    return made == 5 && of_template<char>.held.value == 0 ? 0 : 2;
}
