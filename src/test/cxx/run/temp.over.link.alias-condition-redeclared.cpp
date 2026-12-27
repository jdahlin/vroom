/* [temp.over.link]/5, [temp.alias]/2: a function template declared with an
   alias template's enable_if and defined with the enable_if itself is one
   (libstdc++'s std::swap) */
struct True {
    static constexpr bool value = true;
    typedef void type;
};
struct False {
    static constexpr bool value = false;
};
template <class T> struct Is : True {
};
template <> struct Is<char> : False {
};
template <bool, class T = void> struct enable_if;
template <class T> struct enable_if<true, T> {
    typedef T type;
};
template <bool Condition, class T = void>
using enable_if_t = typename enable_if<Condition, T>::type;
template <class T> using Require = enable_if_t<Is<T>::value>;

template <class T> Require<T> exchange(T &, T &);
template <class T>
typename enable_if<Is<T>::value>::type exchange(T &a, T &b)
{
    T c = a;
    a = b;
    b = c;
}

int main()
{
    int a = 1, b = 2;
    exchange(a, b);
    return a != 2 || b != 1;
}
