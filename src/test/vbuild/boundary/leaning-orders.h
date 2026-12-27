#ifndef LEANING_ORDERS_H
#define LEANING_ORDERS_H
namespace orders
{
// what the unit declares operators for, or not
struct Nothing {
};
template <typename T> struct Position;
template <bool> struct If {
};
template <> struct If<true> {
    using type = int;
};
template <typename T> struct IsCode {
    static constexpr bool value = false;
};

template <typename T> struct Span {
    T count;
};
template <typename T> bool operator<(const Span<T> &a, const Span<T> &b)
{
    return a.count < b.count;
}
struct View {
    int size;
};
struct Text {
    int size;
    operator View() const
    {
        return {size};
    }
};
inline bool operator<(const Text &a, const Text &b)
{
    return a.size < b.size;
}
struct Order {
    int value;
};
inline bool operator<(Order a, int b)
{
    return a.value < b;
}
template <typename T> struct Base {
    T value;
};
struct Derived : Base<int> {
};
inline bool operator<(const Derived &a, const Derived &b)
{
    return a.value < b.value;
}
struct Key {
    int value;
};
template <typename T> bool operator==(const Span<T> &a, const Key &b)
{
    return a.count == b.value;
}

template <typename T> bool less(const T &a, const T &b)
{
    return a < b;
}
template <typename T> bool negative(const T &a)
{
    return a < 0;
}
template <typename T, typename U> bool same(const T &a, const U &b)
{
    return a == b;
}
inline bool spans(Span<int> a, Span<int> b)
{
    return less(a, b);
}
inline bool texts(Text a, Text b)
{
    return less(a, b);
}
inline bool before(Order a)
{
    return negative(a);
}
inline bool derived(Derived a, Derived b)
{
    return less(a, b);
}
inline bool keyed(Span<int> a, Key b)
{
    return same(a, b);
}
} // namespace orders
#endif
