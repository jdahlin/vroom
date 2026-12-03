// [over.match.class.deduct]/1.1, [temp.deduct.call]/3: the implicit guide of
// `explicit Wrap(T &&)` has no forwarding reference (T is a parameter of the
// class template), so for an lvalue argument it is not viable, and Wrap<Moved>
// is never instantiated: only the user-defined guide's Wrap<Moved &> is
// (llvm's FormatFunctor<llvm::Error> and its static_assert).
struct Moved {
    Moved() = default;
    Moved(Moved &&) = default;
    int v = 3;
};

template <typename T> struct is_ref {
    static constexpr bool value = false;
};
template <typename T> struct is_ref<T &> {
    static constexpr bool value = true;
};

template <typename T> class Wrap {
    static_assert(is_ref<T>::value, "an lvalue is wrapped by reference");
    T item;

public:
    explicit Wrap(T &&item) : item(static_cast<T &&>(item)) {}
    int get() const { return item.v; }
};

template <typename T> Wrap(T &&) -> Wrap<T>;

template <typename... Ts> int sum(Ts &&...values)
{
    int total = 0;
    int parts[] = {Wrap(static_cast<Ts &&>(values)).get()...};
    for (int p : parts)
        total += p;
    return total;
}

int main()
{
    Moved m;
    Wrap w(m);
    if (w.get() != 3)
        return 1;
    if (sum(m, m) != 6)
        return 2;
    return 0;
}
