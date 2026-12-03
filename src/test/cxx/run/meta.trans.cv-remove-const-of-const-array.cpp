// [basic.type.qualifier]/3, [meta.trans.cv]: a const array is an array of
// const elements, so __remove_const, __remove_cv and __remove_cvref give the
// array of unqualified elements (libc++'s remove_const_t<const char[2]> is
// char[2]; gmock's StlContainerView<char[2]> asserts its element is not
// const).

template <class A, class B> struct same {
    static constexpr bool value = false;
};
template <class A> struct same<A, A> {
    static constexpr bool value = true;
};
using CA = const char[2];
static_assert(same<__remove_const(CA), char[2]>::value, "remove_const");
static_assert(same<__remove_cv(const volatile int[2][3]), int[2][3]>::value, "remove_cv");
static_assert(same<__remove_cvref(const char (&)[2]), char[2]>::value, "remove_cvref");
static_assert(same<__remove_volatile(const volatile int[4]), const int[4]>::value, "remove_volatile");
static_assert(same<__remove_const(const int[]), int[]>::value, "unknown bound");

int main()
{
    __remove_const(CA) copy = {'a', 'b'};
    copy[0] = 'x';
    if (copy[0] != 'x' || copy[1] != 'b')
        return 1;
    return 0;
}
