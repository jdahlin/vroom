/* Itanium 5.1.6.1 <unresolved-name>, [impl.clang]: a member of a dependent
   specialization that a typedef-name of a known class qualifies is mangled by
   the typedef-name and the names after it (see the .symbols file).
   Boost.Log's value_ref */
template <bool, class T = void> struct EnableIf {};
template <class T> struct EnableIf<true, T> {
    typedef T type;
};
template <class T> struct Traits {
    template <class A, class B> struct Compatible {
        static const bool value = true;
        struct Inner {
            static const bool value = true;
        };
    };
    struct Plain {
        template <class B> struct Of {
            static const bool value = true;
        };
    };
};
template <class T> struct Ref {
    typedef Traits<T> traits;
    typedef T type;
    template <class U>
    int one(U, typename EnableIf<
                   traits::template Compatible<type, U>::value>::type * = 0)
    {
        return 1;
    }
    template <class U>
    int two(U, typename EnableIf<traits::template Compatible<type, U>::Inner::
                                     value>::type * = 0)
    {
        return 2;
    }
    template <class U>
    int three(U, typename EnableIf<traits::Plain::template Of<U>::value>::type
                     * = 0)
    {
        return 3;
    }
};
typedef Traits<char> Named;
template <class U>
int four(U,
         typename EnableIf<Named::template Compatible<int, U>::value>::type * =
             0)
{
    return 4;
}
template <class U>
int five(U,
         typename EnableIf<Named::Plain::template Of<U>::value>::type * = 0)
{
    return 5;
}

int main()
{
    Ref<int> r;
    return r.one('a') + r.two('a') + r.three('a') + four('a') + five('a') - 15;
}
