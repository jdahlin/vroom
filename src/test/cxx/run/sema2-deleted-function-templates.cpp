/* cxx-run-flags: -std=c++20 -fsema2 */
/* Deleted function templates ([dcl.fct.def.delete]), their explicit
   specializations defined ([temp.expl.spec]/10), braced default arguments
   and constrained template template-arguments ([temp.arg.template]/3). */
extern "C" int printf(const char *, ...);

template <class T> int any(T) = delete;
template <> int any(int x)
{
    return x + 1;
}

int only_long(long x)
{
    return static_cast<int>(x);
}
template <class T> int only_long(T) = delete;

template <class T>
concept calls_only_long = requires(T t) { only_long(t); };

struct Handle {
    Handle() = default;
    template <class T> Handle(T *) = delete;
    template <class T> int of(T) = delete;
    int of(char)
    {
        return 7;
    }
    friend int looked(Handle, int) = delete;
    template <class T> friend int looked(Handle, T)
    {
        return 9;
    }
};
template <class T>
concept handle_of = requires(Handle h, T t) { h.of(t); };

template <class U> struct Box {
    template <class T> int put(T) = delete;
    int put(U u)
    {
        return u * 2;
    }
};
template <class B, class T>
concept puts = requires(B b, T t) { b.put(t); };

struct Options {
    int width = 3, height = 4;
};
int area(Options o = {}, int scale = {}, const Options &p = {.width = 5})
{
    return o.width * o.height + scale + p.width * p.height;
}
template <class T> int with_default(int n, T t = {}, Options o = {2, 2})
{
    return n + t + o.width * o.height;
}

template <class T>
concept Small = sizeof(T) <= 4;
template <class T>
concept Tiny = Small<T> && sizeof(T) == 1;
template <Small T> struct Kept {
    T value;
};
template <template <class> class Of, class T> int plain(Of<T> of)
{
    return of.value;
}
template <template <Small> class Of> int constrained(Of<int> of)
{
    return of.value * 2;
}
template <template <Tiny> class Of> int tighter(Of<char> of)
{
    return of.value * 3;
}

int main()
{
    printf("%d %d\n", any(1), only_long(5L));
    printf("%d %d\n", calls_only_long<long>, calls_only_long<int>);
    printf("%d %d %d\n", Handle().of('a'), handle_of<char>, handle_of<int>);
    printf("%d\n", looked(Handle(), 'c'));
    printf("%d\n", __is_constructible(Handle, int *));
    printf("%d %d %d\n", Box<int>().put(4), puts<Box<int>, int>,
           puts<Box<int>, char>);
    printf("%d %d\n", area(), area({1, 1}, 2));
    printf("%d %d\n", with_default<int>(1), with_default(1, 'a', {}));
    printf("%d %d %d\n", plain(Kept<int>{6}), constrained(Kept<int>{7}),
           tighter(Kept<char>{8}));
}
