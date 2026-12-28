/* [temp.names]/3: whether the `<` after R<sizeof(x)>::first begins template
   arguments is the specialization's: the same tokens declare `args` in the
   outer block and compare it in the inner one (Boost.ScopeExit) */
namespace lib
{
static int compared;
template <int = 0> struct Declared {
    void *value;
    static const int second = 0;
    friend void operator>(int, const Declared &d)
    {
        compared += d.value != &compared;
    }
};
struct Undeclared {
    Declared<> dummy[2];
};
template <int> struct Resolve;
template <> struct Resolve<sizeof(Declared<>)> {
    static const int first = 0;
};
template <> struct Resolve<sizeof(Undeclared)> {
    template <int> struct first {
        static const int second = 0;
    };
};
} // namespace lib

extern lib::Undeclared args;
#define DECLARE_OR_COMPARE(object)                                             \
    ::lib::Declared<::lib::Resolve<sizeof(args)>::first<0>::second> args;      \
    args.value = &(object)

template <class T> int nested(T t)
{
    DECLARE_OR_COMPARE(t);
    void *outer = args.value;
    {
        T other = t;
        DECLARE_OR_COMPARE(other);
        if (args.value != &other)
            return 10;
    }
    return args.value == outer;
}

int main()
{
    int a = 0, b = 0;
    DECLARE_OR_COMPARE(a);
    {
        DECLARE_OR_COMPARE(b);
    }
    if (args.value != &b || lib::compared != 1)
        return 1;
    if (nested(3) != 0)
        return 2;
    return lib::compared != 2;
}
