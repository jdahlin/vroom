/* cxx-run-flags: -std=c++20 -fsema2 */
// [class.copy.ctor]/10, [impl.clang]: the base's constructor that a defaulted move constructor calls is found without
// user-defined conversions of the base, here one whose constraint would ask for itself
template <class T, class... A> constexpr bool constructible = __is_constructible(T, A...);
template <class T> struct Bare { using type = T; };
template <class T> struct Bare<T &> { using type = T; };
template <class T> struct Bare<const T &> { using type = T; };
struct Size {
    template <class U> Size(U) {}
};
struct R { Size values; };
template <class T> struct Opt {
    int made = 0;
    Opt() {}
    Opt(const Opt &) : made(1) {}
    Opt(Opt &&) : made(2) {}
    template <class U = T>
        requires (!__is_same(Opt, typename Bare<U>::type)) && constructible<T, U>
    Opt(U &&) : made(3) {}
};
template <class T> struct Head {
    T value;
    Head() {}
    Head(const T &v) : value(v) {}
    Head(const Head &) = default;
    Head(Head &&) = default;
    template <class U> Head(U &&u) : value(static_cast<U &&>(u)) {}
};
struct Tuple : Head<Opt<R>> {
    Tuple() {}
    Tuple(const Tuple &) = default;
    Tuple(Tuple &&) = default;
};
Tuple make() { return Tuple(); }
Tuple pass() { return make(); }
int main() { return pass().value.made; }
