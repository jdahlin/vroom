/* cxx-run-flags: -std=c++20 -fsema2 */
// [class.pre]/2: a specialization of a final class template, of its partial
// specializations and of a final member class template is final
template <class T> class P final {};
template <class T> class Q {};
template <class T> class Q<T *> final {};
template <class T> struct Outer {
    template <class U> struct Inner final {};
    struct Member final {};
};
static_assert(__is_final(P<int>));
static_assert(!__is_final(Q<int>));
static_assert(__is_final(Q<int *>));
static_assert(__is_final(Outer<int>::Inner<char>));
static_assert(__is_final(Outer<int>::Member));
int main()
{
    return __is_final(P<long>) ? 0 : 1;
}
