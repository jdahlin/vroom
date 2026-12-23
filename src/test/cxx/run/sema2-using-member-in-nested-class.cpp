/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.dep.type]/6, [basic.lookup.unqual]/8: a nested class names what a
   using-declaration of the enclosing template brings from a dependent base */
template <int I> struct Layout {
    static constexpr int length = 5 + I;
    static constexpr int doubled() { return 2 * length; }
};
template <class T> struct Holder {
    constexpr explicit Holder(T v) : value(v) {}
    T value;
};
template <int I> struct Storage : Layout<I> {
    using Up = Layout<I>;
    using Up::doubled;
    using Up::length;
    using Bits = unsigned;
    struct Part : Holder<Bits> {
        using Up = Holder<Bits>;
        using Up::Up;
        static constexpr auto top() { return Part(Bits(1) << (length - 1)); }
        static constexpr int both() { return doubled() + length; }
    };
};

int main()
{
    return static_cast<int>(Storage<0>::Part::top().value) - 16 +
           Storage<1>::Part::both() - 18;
}
