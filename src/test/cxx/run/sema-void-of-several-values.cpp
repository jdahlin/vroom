/* [expr.type.conv]/2, [temp.deduct]/8: void(a, b) is ill-formed, so a
   dependent one in an expression SFINAE looks at takes the candidate away
   and is no error of the template.  Boost.ICL's to_string */
template <class T> T &&declval();
int begin(const int (&)[2]);
int end(const int (&)[2]);

template <class T, class = void> struct Prints {
    static const int value = 1;
};
template <class T>
struct Prints<T, decltype(void(begin(declval<T>()), end(declval<T>())))> {
    static const int value = 2;
};
template <class T, class = void> struct Comma {
    static const int value = 1;
};
template <class T>
struct Comma<T, decltype(void((begin(declval<T>()), end(declval<T>()))))> {
    static const int value = 2;
};

int main()
{
    if (Prints<int>::value != 1)
        return 1;
    if (Prints<const int (&)[2]>::value != 1)
        return 2;
    if (Comma<int>::value != 1)
        return 3;
    return Comma<const int (&)[2]>::value - 2;
}
