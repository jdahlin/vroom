// [temp.mem]/1: the out-of-class definition of a member of a member class
// template that has partial specializations, a data member of its type and
// unnamed parameters with a pack (libstdc++'s out_ptr_t::_Impl).
template<class Smart, class Pointer, class... Args>
struct Outer {
    template<class, class, class...>
    struct Impl {
        int value() const;
        ~Impl();
        int *destroyed = nullptr;
    };
    template<class T>
    struct Impl<T*, T*> {
        int value() const { return 2; }
    };
    template<class T>
    struct Impl<T, int> {
        int value() const { return 3; }
    };
    Impl<Smart, Pointer, Args...> impl;
};

template<class Smart, class Pointer, class... Args>
template<class Smart2, class Pointer2, class... Args2>
int Outer<Smart, Pointer, Args...>::Impl<Smart2, Pointer2, Args2...>::value() const
{
    return 1;
}

template<class Smart, class Pointer, class... Args>
template<class Smart2, class Pointer2, class... Args2>
Outer<Smart, Pointer, Args...>::Impl<Smart2, Pointer2, Args2...>::~Impl()
{
    if (destroyed)
        ++*destroyed;
}

int main()
{
    int destroyed = 0;
    {
        Outer<char, long, short>::Impl<char, long> primary;
        Outer<char, long>::Impl<int *, int *> pointers;
        Outer<char, long>::Impl<char, int> second;
        primary.destroyed = &destroyed;
        if (primary.value() != 1 || pointers.value() != 2 ||
            second.value() != 3)
            return 1;
    }
    return destroyed != 1;
}
