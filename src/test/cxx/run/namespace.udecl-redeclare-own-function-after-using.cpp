// [namespace.udecl]/14, [basic.scope.declarative]/4: a function declared in a
// namespace before a using-declaration brings function templates of the same
// name in is still redeclared (and defined) after it; its parameters match
// the namespace's own function, not one the using-declaration introduced
// (llvm's raw_ostream operator<< beside BitmaskEnumDetail's).
namespace lib {
struct Out {
    int total = 0;
    Out &operator<<(int v)
    {
        total += v;
        return *this;
    }
};
namespace detail {
template <typename E> E operator<<(E a, long) { return a; }
} // namespace detail
namespace sys {
template <class D> struct Stamp {
    D d;
};
} // namespace sys
Out &operator<<(Out &o, sys::Stamp<int> s);
Out &operator<<(Out &o, sys::Stamp<long> s);
using ::lib::detail::operator<<;
} // namespace lib

namespace lib {
using namespace sys;
Out &operator<<(Out &o, Stamp<int> s)
{
    return o << s.d;
}
Out &operator<<(Out &o, Stamp<long> s)
{
    return o << static_cast<int>(s.d) * 10;
}
} // namespace lib

int main()
{
    lib::Out o;
    o << lib::sys::Stamp<int>{1};
    o << lib::sys::Stamp<long>{2};
    if (o.total != 21)
        return 1;
    return 0;
}
