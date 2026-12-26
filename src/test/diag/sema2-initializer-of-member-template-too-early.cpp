/* [class.mem]/6: a default member initializer of a member template, needed before the enclosing class is complete */
struct A {
    template <int k> struct Part {
        int value = later;
    };
    static_assert(noexcept(Part<1>()));
    static constexpr int later = 3;
};
struct B {
    template <int k> struct Part {
        int value = missing;
    };
    Part<1> part;
};
B b;
