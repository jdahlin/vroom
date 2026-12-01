// [temp.deduct.type]/4 note, /5.1, /5.2, [temp.deduct.call]/1: a parameter
// whose template-parameters appear only in non-deduced contexts (type
// transformations such as __remove_const(T), typename Q<T>::type, decltype(...),
// even nested in a template-id like span<const remove_const_t<T>>) takes no
// part in deduction; its argument converts to the substituted type.

template <typename T> using remove_const_t = __remove_const(T);

template <typename T> struct span {
    T *ptr;
    int len;
    template <typename R>
    constexpr span(const R &r) : ptr(r.data()), len(r.size()) {}
};

template <typename T> struct UniqueArray {
    T *p;
    int n;
    constexpr T *data() const { return p; }
    constexpr int size() const { return n; }
};

template <typename T> struct Vector {
    T *p;
    int n;
    constexpr T *data() const { return p; }
    constexpr int size() const { return n; }
};

template <typename T>
constexpr bool operator==(const UniqueArray<T> &lhs,
                          span<const remove_const_t<T>> rhs)
{
    if (lhs.size() != rhs.len)
        return false;
    for (int i = 0; i < lhs.size(); i++)
        if (lhs.data()[i] != rhs.ptr[i])
            return false;
    return true;
}

template <typename T> struct Id {
    using type = T;
};

template <typename T> struct Box {
    T v;
    Box(T x) : v(x) {}
};

template <typename T> int check_ptr(T, remove_const_t<T> *p)
{
    if (p == nullptr)
        return 1;
    return 2;
}

template <typename T> int check_nested(T, Box<Box<remove_const_t<T>>> b)
{
    return b.v.v;
}

template <typename T> int check_decltype(T, decltype(T(0)) *p)
{
    if (p == nullptr)
        return 3;
    return 4;
}

template <typename T> int check_member(T, typename Id<T>::type *p)
{
    if (p == nullptr)
        return 5;
    return 6;
}

template <typename T> int check_fn(T, void (*fp)(remove_const_t<T>))
{
    if (fp == nullptr)
        return 7;
    return 8;
}

int main()
{
    int a[3] = {1, 2, 3};
    int b[3] = {1, 2, 3};
    int c[3] = {1, 2, 4};
    UniqueArray<const int> ua{a, 3};
    Vector<const int> vb{b, 3};
    Vector<const int> vc{c, 3};
    if (!(ua == vb))
        return 1;
    if (ua == vc)
        return 2;
    const int x = 10;
    if (check_ptr(x, nullptr) != 1)
        return 3;
    if (check_nested(x, Box<int>(42)) != 42)
        return 4;
    if (check_decltype(x, nullptr) != 3)
        return 5;
    if (check_member(x, nullptr) != 5)
        return 6;
    if (check_fn(x, nullptr) != 7)
        return 7;
    return 0;
}
