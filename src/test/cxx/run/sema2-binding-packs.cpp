/* cxx-run-flags: -fsema2 */
/* [dcl.struct.bind] with a pack among the names (P1061R10), of arrays,
   tuple-like classes and classes, captured and expanded */
extern "C" int printf(const char *, ...);

struct Three {
    int x, y, z;
};
struct Bits {
    int a : 4, b : 4, c : 4;
};
struct Tuple {
    int held[3];
    template <unsigned I> int &get()
    {
        return held[I];
    }
};
namespace std
{
template <class T> struct tuple_size;
template <decltype(sizeof(0)) I, class T> struct tuple_element;
template <> struct tuple_size<Tuple> {
    static constexpr unsigned value = 3;
};
template <decltype(sizeof(0)) I> struct tuple_element<I, Tuple> {
    using type = int;
};
} // namespace std

template <class... T> int digits(T... t)
{
    int n = 0;
    ((n = n * 10 + t), ...);
    return n;
}

template <class T> int all(T &&t)
{
    auto &[...e] = t;
    return digits(e...) * 10 + sizeof...(e);
}
template <class T> int middle(T t)
{
    auto [first, ...rest, last] = t;
    auto by_copy = [=] { return digits(rest..., last); };
    auto by_name = [&rest..., &first] {
        ((rest += 1), ...);
        return digits(first, rest...);
    };
    int copied = by_copy();
    return copied * 1000 + by_name() * 10 + rest...[0];
}
template <class T> int none(T t)
{
    auto [a, b, c, ...e] = t;
    return digits(a, b, c) + sizeof...(e);
}
template <class T> int each(T (&t)[2])
{
    int n = 0;
    for (auto &[a, ...e] : t) {
        ((e += a), ...);
        n = n * 100 + digits(e...);
    }
    return n;
}
template <class T> int assigned(T t)
{
    auto &[... e] = t;
    ((e = e * 2), ...);
    return digits(t.x, t.y, t.z);
}

int main()
{
    int array[3] = {1, 2, 3};
    Three three{4, 5, 6};
    Tuple tuple{{7, 8, 9}};
    Bits bits{1, 3, 5};
    printf("%d %d %d\n", all(array), all(three), all(tuple));
    printf("%d %d\n", middle(three), middle(tuple));
    printf("%d %d\n", none(three), none(bits));
    Three threes[2] = {{1, 2, 3}, {1, 4, 5}};
    printf("%d %d\n", each(threes), threes[1].z);
    printf("%d\n", assigned(Three{1, 2, 3}));
    printf("%zu %zu %zu\n", __builtin_structured_binding_size(Three),
           __builtin_structured_binding_size(Tuple),
           __builtin_structured_binding_size(int[7]));
    return 0;
}
