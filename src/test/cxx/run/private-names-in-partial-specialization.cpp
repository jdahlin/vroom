/* cxx-run-flags: -std=c++20 */
/* [temp.class.spec]/10: no access checking of the names in a partial specialization's template arguments, nested ones too */
template <bool, class T = void> struct EnableIf {
};
template <class T> struct EnableIf<true, T> {
    using type = T;
};
template <class A, class B> struct IsBase {
    static constexpr bool value = __is_base_of(A, B);
};
class Style
{
    class Data
    {
    };
    class Derived : public Data
    {
    };
    template <class T> class Group
    {
    };
    static constexpr int count = 3;

  public:
    using Public = Derived;
    using IntGroup = Group<int>;
};
template <class T, class = void> struct Trait {
    static constexpr int value = 0;
};
template <class T> struct Trait<T, typename EnableIf<IsBase<Style::Data, T>::value>::type> {
    static constexpr int value = 1;
};
template <class T> struct Trait<Style::Group<T>, void> {
    static constexpr int value = 2;
};
template <class T> struct Trait<T *, char[Style::count]> {
    static constexpr int value = 3;
};
template <class T, int N> struct Counted {
    static constexpr int value = 0;
};
template <class T> struct Counted<T, Style::count> {
    static constexpr int value = 4;
};
int main()
{
    return Trait<Style::Public>::value != 1 || Trait<Style::IntGroup>::value != 2 || Trait<int *, char[3]>::value != 3 ||
           Counted<int, 3>::value != 4 || Trait<int>::value;
}
