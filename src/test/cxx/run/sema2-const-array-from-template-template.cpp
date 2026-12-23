/* cxx-run-flags: -std=c++20 -fsema2 */
/* [basic.type.qualifier]/3: const of a template template-parameter's
   template-id that names an array type qualifies its elements */
template <class T> struct Wrap {
    using type = T;
};
template <class T> using Same = typename Wrap<T>::type;

template <template <class> class A, class T> int size(const A<T> &x)
{
    return sizeof(x);
}
template <template <class> class A, class T> constexpr int made()
{
    const A<T> a{};
    return sizeof(a);
}
static_assert(made<Same, int[3]>() == 3 * sizeof(int));

int main()
{
    int a[3]{};
    return size<Same, int[3]>(a) != 3 * sizeof(int);
}
