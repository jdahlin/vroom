/* [temp.friend]/2: a friend template defined in a class template is in the
   class's lexical scope, which its constraints' names are looked up in
   (partition_alloc's span: requires(... const element_type ...)). */
/* cxx-run-symbols-differ: vcc mangles such a constraint with the class's
   arguments in place, clang with its parameters (hidden friends, inline) */
template <class A, class B> concept same = __is_same(A, B);
template <class T> struct span {
    using element_type = T;
    template <class U>
        requires(same<const element_type, const U>)
    friend constexpr bool operator==(span, span<U>)
    {
        return true;
    }
    template <class U>
        requires(same<T, U>)
    friend int size_of(span, span<U>)
    {
        return sizeof(T);
    }
};
int main()
{
    span<int> a, b;
    return (a == b) + size_of(a, b) - 5;
}
