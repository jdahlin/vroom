/* [dcl.constexpr]/1: since C++17 a constexpr static data member is inline, and
   its redeclaration outside the class ([depr.static.constexpr]) leaves it so:
   its symbol is weak, as clang's */
/* cxx-run-flags: -std=c++17 */
struct Limits {
    static constexpr int most = 7;
    static constexpr int unused = 9;
};
constexpr int Limits::most;
constexpr int Limits::unused;
template <class T> struct Sized {
    static constexpr int size = sizeof(T);
};
template <class T> constexpr int Sized<T>::size;
const int *most()
{
    return &Limits::most;
}
int main()
{
    const int *size = &Sized<int>::size;
    return *most() != 7 || *size != 4;
}
