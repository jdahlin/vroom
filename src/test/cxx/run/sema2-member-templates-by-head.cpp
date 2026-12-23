/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.dep]/1: in a member of the current instantiation, a call of member
   function templates of one parameter list, told apart by template heads
   that name the class's parameter, is chosen at instantiation */
template <bool B> struct Enable {
};
template <> struct Enable<true> {
    using type = void;
};
template <class T> struct IsSigned {
    static constexpr bool value = T(-1) < T(0);
};
template <class T, class U> struct IsSame {
    static constexpr bool value = false;
};
template <class T> struct IsSame<T, T> {
    static constexpr bool value = true;
};
template <bool B> using Only = typename Enable<B>::type;

template <class Char> struct Writer {
    int run(unsigned char u, char c)
    {
        return kind(u) * 10 + kind(c);
    }
    template <class C = Char, Only<IsSigned<C>::value> * = nullptr>
    static int kind(unsigned char)
    {
        return 1;
    }
    template <class C = Char, Only<!IsSigned<C>::value> * = nullptr>
    static int kind(unsigned char)
    {
        return 3;
    }
    template <class In, class C = Char,
              Only<IsSigned<C>::value && IsSame<char, In>::value> * = nullptr>
    static int kind(In)
    {
        return 4;
    }
};

int main()
{
    Writer<signed char> s;
    Writer<unsigned char> u;
    if (s.run(1, 'a') != 14)
        return 1;
    if (u.run(1, 1) != 33)
        return 2;
    return 0;
}
