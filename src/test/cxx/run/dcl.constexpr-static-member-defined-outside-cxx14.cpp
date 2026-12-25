/* [class.static.data]/3, before C++17: the definition outside the class of a
   constexpr static data member is this unit's alone, its symbol strong, as
   clang's */
/* cxx-run-flags: -std=c++14 */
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
