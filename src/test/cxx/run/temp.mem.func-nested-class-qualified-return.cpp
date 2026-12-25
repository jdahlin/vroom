/* cxx-run-flags: -std=c++17 -fsema2 */
// [temp.mem.func]/1: a member function of a member class of a class
// template, defined outside with a qualified return type that names no
// template parameter (lib::size)
namespace lib
{
using size = unsigned long;
}
template <lib::size N, class T> struct Set {
    struct Iterator {
        lib::size at;
        lib::size next();
        T operator*() const;
    };
    Iterator begin() { return {N}; }
};
template <lib::size N, class T> lib::size Set<N, T>::Iterator::next()
{
    return ++at;
}
template <lib::size N, class T> T Set<N, T>::Iterator::operator*() const
{
    return static_cast<T>(at);
}
int main()
{
    auto i = Set<3, char>().begin();
    return i.next() - 4 + *i - 4;
}
