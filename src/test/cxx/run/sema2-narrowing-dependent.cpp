/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.res]/8: whether a braced initializer's value narrows waits for the
   template arguments that decide it */
template <class T> int local()
{
    int t{sizeof(T)};
    return t;
}
template <class T> struct Member {
    static constexpr unsigned char c{sizeof(T)};
    int m[2]{sizeof(T), 1};
};
template <int N> int value()
{
    char c{N};
    short s{N + 1};
    return c + s;
}

int main()
{
    return local<int>() != 4 || Member<int>::c != 4 || value<3>() != 7 ||
           Member<short>().m[0] != 2;
}
