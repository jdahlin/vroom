// [expr.prim.lambda]: a lambda in the initializer of a variable template at
// namespace scope (fuzztest's has_size_v: a lambda whose trailing return type
// detects a member)
template <typename T, typename F>
constexpr bool Requires(F)
{
    return requires(F f, T t) { f(t); };
}

template <typename T>
inline constexpr bool has_size_v =
    Requires<T>([](auto v) -> decltype(v.size()) { return v.size(); });

template <typename T>
inline constexpr int doubled_v = [](int v) { return v * 2; }(sizeof(T));

struct WithSize {
    int size() const
    {
        return 3;
    }
};

struct WithoutSize {};

int main()
{
    static_assert(has_size_v<WithSize>);
    static_assert(!has_size_v<WithoutSize>);
    if (doubled_v<char> != 2)
        return 1;
    if (doubled_v<int> != 8)
        return 2;
    return 0;
}
