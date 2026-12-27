// [abi:mangling]: an unresolved name qualified by a typedef-name of a dependent
// type, whose members the class's instantiation makes known while the member
// template's own parameters still depend (Boost.Log; an internal error before)
template <bool, class T> struct Enable {
    typedef T type;
};
template <class T> struct Enable<false, T> {
};
struct Known {
    template <class U> struct Inner {
        static const bool value = true;
        template <class W> struct Deeper {
            static const bool value = true;
        };
    };
    struct Plain {
        template <class U> struct Inner {
            static const bool value = true;
        };
    };
};
template <class T> struct Traits {
    typedef Known type;
};
template <class T> struct Holder {
    typedef typename Traits<T>::type X;
    template <class U>
    Holder(U, typename Enable<X::template Inner<U>::value, int>::type = 0)
    {
    }
    template <class U>
    typename Enable<X::template Inner<U>::template Deeper<U>::value, int>::type
    both(U)
    {
        return 1;
    }
    template <class U>
    typename Enable<X::template Inner<U>::template Deeper<T>::value, int>::type
    outer(U)
    {
        return 2;
    }
    template <class U>
    typename Enable<X::Plain::template Inner<U>::value, int>::type plain(U)
    {
        return 3;
    }
};

int main()
{
    Holder<char> h(1);
    return h.both(2) + h.outer(3) + h.plain(4) - 6;
}
