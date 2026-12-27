/* [dcl.constexpr]/6: "A constexpr specifier used in an object declaration
   declares the object as const": where an instantiation deduces its type too
   (Boost.PFR asks for decltype of one) */
template <class T> struct Box {
    T held;
};
template <class T> Box(T) -> Box<T>;

template <class T> constexpr auto variable = T(1);
static_assert(__is_same(const int, decltype(variable<int>)));

template <class T> struct Member {
    static constexpr auto value = T(1);
    static_assert(__is_same(const T, decltype(value)));
};

template <class T> constexpr int which(T &) { return 1; }
template <class T> constexpr int which(const T &) { return 2; }

template <class T> int local()
{
    constexpr auto value = T(1);
    static constexpr auto kept = T(1);
    constexpr auto *pointer = static_cast<T *>(nullptr);
    constexpr decltype(auto) same = T(1);
    constexpr auto &reference = kept;
    constexpr Box box{T(3)};
    auto plain = T(1);
    static_assert(__is_same(const T, decltype(value)));
    static_assert(__is_same(const T, decltype(kept)));
    static_assert(__is_same(T *const, decltype(pointer)));
    static_assert(__is_same(const T, decltype(same)));
    static_assert(__is_same(const T &, decltype(reference)));
    static_assert(__is_same(const Box<T>, decltype(box)));
    static_assert(__is_same(T, decltype(plain)));
    if constexpr (constexpr auto in_condition = T(1))
        static_assert(__is_same(const T, decltype(in_condition)));
    auto closure = [] {
        constexpr auto inner = T(1);
        static_assert(__is_same(const T, decltype(inner)));
        return which(inner);
    };
    return which(value) * 1000 + which(box) * 100 + which(plain) * 10 +
           closure();
}

int main()
{
    if (Member<char>::value != 1)
        return 1;
    if (local<int>() != 2212)
        return 2;
    return local<char>() != 2212;
}
