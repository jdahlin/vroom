/* [temp.arg.nontype]/2: a dependent argument of an alias template is
   converted to the parameter's type, which what the parameter names has too
   (Boost.SafeNumerics' stored types) */
template <class T> constexpr int width(const T &)
{
    return sizeof(T);
}
constexpr int is_negative(const long &value)
{
    return value < 0;
}
template <int N> struct Number {
    static constexpr int value = N;
};
template <long N> using Width = Number<width(N)>;
template <long N> using Negative = Number<is_negative(N)>;
template <unsigned char N> using Shifted = Number<(N << 1) + sizeof(N)>;
template <unsigned N> using Wraps = Number<(N - 4 > 0)>;

template <int N> constexpr int from_int()
{
    return Width<N>::value * 1000 + Shifted<N>::value * 10 + Wraps<N>::value +
           Negative<N>::value;
}
template <class T, T N> constexpr int from_type()
{
    return Width<N>::value * 1000 + Shifted<N>::value * 10 + Wraps<N>::value +
           Negative<N>::value;
}
template <int N> Width<N> named()
{
    return {};
}

int main()
{
    if (from_int<3>() != 8071)
        return 1;
    if (from_type<int, 3>() != 8071 || from_type<short, 3>() != 8071)
        return 2;
    return named<5>().value != 8;
}
