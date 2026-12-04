// [temp.deduct]/8: T::EmptyTrait::value for a class T that has no member
// EmptyTrait is a substitution failure, not an error (llvm/Frontend/
// OpenMP/ClauseT.h's operator== templates, one per trait)
template <bool B, class T = void> struct enable_if {};
template <class T> struct enable_if<true, T> {
    using type = T;
};
template <bool B, class T = void>
using enable_if_t = typename enable_if<B, T>::type;
struct true_type {
    static constexpr bool value = true;
};

namespace type {
struct Empty {
    using EmptyTrait = true_type;
};
struct Wrapper {
    using WrapperTrait = true_type;
    int v;
};
template <typename T>
enable_if_t<T::EmptyTrait::value, int> kind(const T &)
{
    return 1;
}
template <typename T>
enable_if_t<T::WrapperTrait::value, int> kind(const T &w)
{
    return 10 + w.v;
}
template <typename T>
enable_if_t<T::EmptyTrait::value, bool> operator==(const T &, const T &)
{
    return true;
}
template <typename T>
enable_if_t<T::WrapperTrait::value, bool> operator==(const T &a, const T &b)
{
    return a.v == b.v;
}
} // namespace type

int main()
{
    type::Wrapper a{3}, b{3}, c{4};
    if (type::kind(type::Empty{}) != 1 || type::kind(c) != 14)
        return 1;
    if (!(a == b) || a == c || !(type::Empty{} == type::Empty{}))
        return 2;
    return 0;
}
