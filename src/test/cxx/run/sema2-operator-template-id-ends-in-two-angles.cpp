/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.names]/3: the first of >> ends the template-argument-list of an operator-function-id too */
template <class T> struct A {
    T v;
};
template <class T, class U> int operator+(const U *, A<T> a)
{
    return a.v;
}
template int operator+ <int, A<char>>(const A<char> *, A<int>);
template <class T> int operator-(A<T> a, int b)
{
    return a.v.v - b;
}
int main()
{
    A<char> c{1};
    A<A<int>> n{{5}};
    return operator+ <int, A<char>>(&c, A<int>{4}) - operator- <A<int>>(n, 1);
}
