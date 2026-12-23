/* cxx-run-flags: -std=c++20 -fsema2 */
// [over.match.best]/2.4 as clang applies it: beside a function that takes
// the arguments exactly no template is deduced, so that a specialization
// whose declaration is ill-formed outside the immediate context
// ([temp.deduct]/8) is no error; and [over.match.viable]/3: the first
// argument without a conversion sequence decides, a later parameter's class
// is not instantiated for it.
template <class T> struct Bad {
    using type = typename T::nope;
};
template <class T> struct Lazy {
    typename T::nope member;
};

template <class T> typename Bad<T>::type named(T, int);
int named(int, int)
{
    return 1;
}

struct Object {
    template <class T> typename Bad<T>::type member(T);
    int member(int)
    {
        return 2;
    }
    template <class T> typename Bad<T>::type operator()(T);
    int operator()(int)
    {
        return 4;
    }
};

namespace space
{
struct Operand {
};
template <class T> typename Bad<T>::type operator+(T, T);
int operator+(Operand, Operand)
{
    return 8;
}
template <class T> typename Bad<T>::type associated(T);
int associated(Operand)
{
    return 16;
}
} // namespace space

int first_decides(int *, const Lazy<int> &);
int first_decides(int, int)
{
    return 32;
}

/* a template better by its conversions is still chosen */
int converts(long)
{
    return 0;
}
template <class T> int converts(T)
{
    return 64;
}

int main()
{
    Object object;
    int value = 1;
    int sum = named(1, 2) + object.member(value) + object(1) +
              (space::Operand() + space::Operand()) +
              associated(space::Operand()) + first_decides(1, 2) + converts(1);
    return sum - 127;
}
