// std: c++20
// [temp.alias]/2, [temp.arg.template]: an alias template with a template
// template parameter named with a dependent type's member template
// (T::template Apply): substituted when the class is instantiated
template <class I> struct Checks {
    static constexpr int value = 7;
};
struct Trait {
    template <class I> using Apply = Checks<I>;
};
struct Other {
    template <class I> struct Apply {
        static constexpr int value = 9;
    };
};
template <template <class...> class T, class... A> T<A...> found(int);
template <template <class...> class T, class... A>
using Valid = decltype(found<T, A...>(0));
template <class I, class T> struct Test : Valid<T::template Apply, I> {
};

int main()
{
    if (Test<int, Trait>::value != 7)
        return 1;
    if (Test<int, Other>::value != 9)
        return 2;
    return 0;
}
