// [basic.scope.param]: the trailing-return-type names the parameters of its
// own declarator after a noexcept-specifier whose operand's overload
// resolution analyses a function type (a cast to a function pointer in a
// candidate's default template argument).
template <class T>
struct Wrap {
    T v;
};

template <class T, class U,
          class = decltype(static_cast<void (*)(int, int)>(nullptr),
                           static_cast<T *>(nullptr))>
bool operator==(const Wrap<T> &x, const Wrap<U> &y)
{
    return x.v == y.v;
}

struct Equal {
    template <class A, class B>
    auto operator()(A &&a, B &&b) const noexcept(noexcept(a == b))
        -> decltype(a == b)
    {
        return a == b;
    }
};

int main()
{
    Wrap<int> x{3};
    Wrap<int> y{3};
    Wrap<int> z{4};
    if (!Equal()(x, y))
        return 1;
    if (Equal()(x, z))
        return 2;
    return 0;
}
