// [dcl.spec]/1, [ext:clang_ext_vector_type]: [[clang::ext_vector_type(N)]]
// after a type-specifier is the standard spelling of the GNU attribute; in a
// partial specialization's argument it deduces the element type and the length
// (libc++'s libc is_unsigned, charconv.cpp).
using V4 = int [[clang::ext_vector_type(4)]];
using V4g = int __attribute__((ext_vector_type(4)));
template <class T> struct traits {
    static constexpr int lanes = 0;
};
template <class T, unsigned long N>
struct traits<T [[clang::ext_vector_type(N)]]> {
    static constexpr int lanes = static_cast<int>(N);
};
static_assert(sizeof(V4) == 16);
static_assert(sizeof(V4) == sizeof(V4g));
int main() {
    if (traits<int>::lanes != 0)
        return 1;
    if (traits<V4>::lanes != 4)
        return 2;
    if (traits<V4g>::lanes != 4)
        return 3;
    return 0;
}
