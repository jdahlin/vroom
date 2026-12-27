/* [temp.dep]/1: outside every template nothing depends on a template
   parameter: a typedef-name of an alias template's specialization, in a
   function and in a lambda that is not generic, names its members without
   typename or template (Boost.Typeof) */
template <class T> using same = T;
template <class T> struct Wrapper {
    typedef T type;
    template <class U> struct With {
        typedef U other;
    };
};
template <class T> Wrapper<T> wrap(T &);

int main()
{
    int n = 1;
    typedef same<Wrapper<int>> written;
    typedef written::type first;
    typedef written::With<char>::other second;
    auto l = [&n] {
        typedef same<decltype(::wrap(n))> wrapped;
        typedef wrapped::type number;
        wrapped::type two = 2;
        number three = 3;
        return two + three;
    };
    auto generic = [](auto x) {
        typedef same<decltype(::wrap(x))> wrapped;
        typename wrapped::type y = x;
        typedef typename wrapped::template With<char>::other letter;
        return y + static_cast<int>(sizeof(letter));
    };
    first a = 4;
    second c = 5;
    if (l() != 5 || a + c != 9 || generic(6) != 7)
        return 1;
    return 0;
}
