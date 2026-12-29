/* what a template names or destroys for another entity: libc++'s join_view
   and std::invoke */

/* [class.friend]/2: the constraints of a partial specialization of a template
   the class befriends name the class's private members */
namespace traits
{
template <class T> struct Segments;
}
template <class V> struct Joined {
    template <bool> struct Iterator;
};
template <class V>
template <bool>
struct Joined<V>::Iterator {
    template <class> friend struct traits::Segments;

  private:
    static constexpr bool joined = true;
    using Outer = V;
};
namespace traits
{
template <class T>
    requires(T::joined && sizeof(typename T::Outer) == 4)
struct Segments<T> {
    static constexpr int value = 5;
};
} // namespace traits
template <class T>
concept Segmented = requires { sizeof(traits::Segments<T>); };
static_assert(Segmented<Joined<int>::Iterator<true>>);
static_assert(!Segmented<Joined<char>::Iterator<true>>);

/* ... or the class befriends that one specialization */
template <class V> class Zipped
{
    static constexpr bool zipped = true;
    friend struct traits::Segments<Zipped>;
};
namespace traits
{
template <class T>
    requires T::zipped
struct Segments<T> {
    static constexpr int value = 6;
};
} // namespace traits
constexpr int zipped()
{
    return traits::Segments<Zipped<int>>::value;
}

/* [temp.point]/1: a parameter's destructor is defined where the call is
   evaluated, though the call is written before the class */
template <class F, class A> constexpr int invoked(F &&f, A &&a)
{
    return f(static_cast<A &&>(a));
}
template <class T> struct Text {
    T length;
    constexpr Text(T l) : length(l) {}
    constexpr Text(Text &&t) : length(t.length) {}
    constexpr ~Text() { length = 0; }
};
constexpr bool destroyed()
{
    Text<int> text(3);
    auto length = [](const Text<int> t) { return t.length; };
    return invoked(length, static_cast<Text<int> &&>(text)) == 3;
}
static_assert(destroyed());

/* [impl.clang]: __builtin_common_type's operands are prvalues */
struct Fixed {
    Fixed(int);
    Fixed(Fixed &&) = delete;
};
template <class T> struct Identity {
    using type = T;
};
struct None {};
template <class... T>
struct Common : __builtin_common_type<Common, Identity, None, T...> {};
template <class... T> using CommonOf = typename Common<T...>::type;
static_assert(__is_same(CommonOf<Fixed, int>, Fixed));

int main()
{
    return traits::Segments<Joined<int>::Iterator<false>>::value - 5 +
           !destroyed() + zipped() - 6;
}
