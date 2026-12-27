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

/* (long has 4 bytes on Windows) */
constexpr int long_width = sizeof(long);
constexpr int expected = long_width * 1000 + 71;

int main()
{
    if (from_int<3>() != expected)
        return 1;
    if (from_type<int, 3>() != expected || from_type<short, 3>() != expected)
        return 2;
    return named<5>().value != long_width;
}
