/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.variadic]/5: a pack named only by the template arguments of a
   function template's template-id, `&` before it or not */
template <class T, class C> int measure(int)
{
    return sizeof(T) + sizeof(C);
}
namespace other
{
template <class T> int size(int)
{
    return sizeof(T);
}
} // namespace other
struct Holder {
    template <class T> static int size(int) { return sizeof(T); }
};
template <class T> int either(int)
{
    return sizeof(T);
}
template <class T> int either(long)
{
    return 100;
}
template <class T> int of = sizeof(T);

using Measure = int (*)(int);

template <class Char> struct Checker {
    Measure parse[2];
    template <class... T>
    constexpr Checker(T *...) : parse{&measure<T, Char>...}
    {
    }
};

template <class Char, class... T> int run()
{
    Measure addressed[]{&measure<T, Char>...};
    Measure named[]{measure<T, Char>...};
    Measure qualified[]{&other::size<T>...};
    Measure member[]{&Holder::size<T>...};
    Measure overloaded[]{&either<T>...};
    int *variable[]{&of<T>...};
    int called[]{measure<T, Char>(0)...};
    int sum = 0;
    for (int i = 0; i < 2; i++)
        sum = sum * 3 + addressed[i](0) + named[i](0) + qualified[i](0) +
              member[i](0) + overloaded[i](0) + *variable[i] + called[i];
    return sum;
}

int main()
{
    char c;
    long long l;
    Checker<char> checker(&c, &l);
    if (checker.parse[0](0) != 2 || checker.parse[1](0) != 9)
        return 1;
    /* char: 2+2+1+1+1+1+2 = 10; long long: 9+9+8+8+8+8+9 = 59 */
    if (run<char, char, long long>() != 10 * 3 + 59)
        return 2;
    return 0;
}
