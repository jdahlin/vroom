// [temp.deduct]/8, [impl.clang]: a non-type template parameter pack whose
// type becomes void is valid without elements (std::enable_if_t<...>...).
template <bool B> struct When {};
template <> struct When<true> {
    using type = void;
};
template <class T> struct Number {
    T value;
    int how;
    Number(const Number &) = default;
    template <class U, typename When<sizeof(U) <= sizeof(T)>::type...>
    Number(U *from) : value(static_cast<T>(*from)), how(1)
    {
    }
    template <class U, typename When<(sizeof(U) > sizeof(T))>::type...>
    explicit Number(U *from) : value(static_cast<T>(*from)), how(2)
    {
    }
};
/* a function type given for F: nothing is deduced from the overloaded name */
using Make = int();
static int make() { return 4; }
static int make(int a) { return a; }
template <class F> int call(int more, F f) { return more + f(); }

int main()
{
    short narrow = 3;
    double wide = 5;
    Number<float> a = &narrow;
    Number<float> b(&wide);
    if (a.how != 1 || a.value != 3 || b.how != 2 || b.value != 5)
        return 1;
    return call<Make>(1, make) != 5 || make(2) != 2;
}
