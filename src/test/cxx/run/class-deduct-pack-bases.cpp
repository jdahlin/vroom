// [over.match.class.deduct]: deduction from a pack expansion in a braced
// list, through a guide or as an aggregate whose bases are the pack; an
// empty base initialized by std::forward ([forward]) has no effect
namespace std
{
template <class T> struct remove_reference {
    using type = T;
};
template <class T> struct remove_reference<T &> {
    using type = T;
};
template <class T>
constexpr T &&forward(typename remove_reference<T>::type &t) noexcept
{
    return static_cast<T &&>(t);
}
} // namespace std

template <class... Ts> struct Guided : Ts... {
    using Ts::operator()...;
};
template <class... Ts> Guided(Ts...) -> Guided<Ts...>;

template <class... Ts> struct Aggregate : Ts... {
    using Ts::operator()...;
};

template <class... Handlers> int guided(int x, Handlers &&...handlers)
{
    Guided set{std::forward<Handlers>(handlers)...};
    return set(x);
}

template <class... Handlers> int aggregate(int x, Handlers &&...handlers)
{
    Aggregate set{std::forward<Handlers>(handlers)...};
    return set(x);
}

int main()
{
    auto add = [](int v) { return v + 1; };
    auto zero = [](char) { return 0; };
    Aggregate both{add, zero};
    int a = guided(1, add, [](char) { return 0; });
    int b = aggregate(2, add, [](char) { return 0; });
    return a + b + both(3) - 9;
}
