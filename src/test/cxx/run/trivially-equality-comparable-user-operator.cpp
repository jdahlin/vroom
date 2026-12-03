/* [ext:clang_type_traits] __is_trivially_equality_comparable is false for a
   class with no defaulted operator==, whatever else compares it: an
   operator== at namespace scope (LLVM's iterators beside libc++'s
   std::equal), a closure type */
namespace n {
struct It {
    int *p;
};
inline bool operator==(It a, It b) { return a.p == b.p; }
}
struct Plain {
    int v;
};
int main()
{
    auto l = [] { return 1; };
    if (__is_trivially_equality_comparable(n::It))
        return 1;
    if (__is_trivially_equality_comparable(Plain))
        return 2;
    if (__is_trivially_equality_comparable(decltype(l)))
        return 3;
    if (!__is_trivially_equality_comparable(int))
        return 4;
    return 0;
}
