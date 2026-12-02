// [temp.mem] a non-template member of a member class template's
// specialization with a requires-clause naming a member alias whose type-id
// uses both levels' parameters (libc++'s transform_view::__iterator<_Const>
// and requires bidirectional_range<_Base>): [impl.clang] the clause is
// mangled with the alias's type-id, the inner class's parameter TL0__, the
// outer's T_.
template <class T> concept Bidi = sizeof(T) > 1;
template <bool B, class T, class F> struct cond { using type = T; };
template <class T, class F> struct cond<false, T, F> { using type = F; };
template <bool B, class T>
using maybe_const = typename cond<B, const T, T>::type;
template <bool B, class T> using plain = T;

template <class V> struct view {
    template <bool C> struct iter {
        using Base = maybe_const<C, V>;
        using Same = plain<C, V>;
        int x;
        iter &operator--()
            requires Bidi<Base>
        {
            --x;
            return *this;
        }
        iter &operator++()
            requires Bidi<Same>
        {
            ++x;
            return *this;
        }
        int get() const
            requires Bidi<maybe_const<C, V>>
        {
            return x;
        }
    };
};

int main()
{
    view<long>::iter<true> i{3};
    --i;
    ++i;
    view<long>::iter<false> j{3};
    --j;
    return i.get() + j.get() - 5;
}
