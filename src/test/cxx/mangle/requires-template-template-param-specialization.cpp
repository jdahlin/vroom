// RUN: -std=c++20
// A member template's own template template-parameter, specialized in its
// requires-clause: TL0__ (its level), a candidate apart from the T_ that
// names it after the clause (V8's OrderedHashTable<..>::Shrink<HandleType>).
template <class T, class U> constexpr bool convertible_v = true;
template <class T> struct Handle {};
template <class T> struct DirectHandle {};
struct Set {};
template <class Derived> struct Table {
    template <template <typename> typename HandleType>
        requires(convertible_v<HandleType<Derived>, DirectHandle<Derived>>)
    static HandleType<Derived> Shrink(int *, HandleType<Derived> t)
    {
        return t;
    }
    template <template <typename> typename HandleType>
        requires(convertible_v<HandleType<Derived>, HandleType<Derived>>)
    static HandleType<Derived> Twice(HandleType<Derived> t)
    {
        return t;
    }
};
Handle<Set> use(Handle<Set> h)
{
    Table<Set>::Twice<Handle>(h);
    return Table<Set>::Shrink<Handle>(nullptr, h);
}
// MANGLE: _ZN5TableI3SetE6ShrinkI6HandleQ13convertible_vITL0__IT_E12DirectHandleIS5_EEEET_IS0_EPiSA_
// MANGLE: _ZN5TableI3SetE5TwiceI6HandleQ13convertible_vITL0__IT_ES6_EEET_IS0_ES8_
