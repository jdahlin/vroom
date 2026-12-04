/* [temp.variadic]/5: a pack expansion inside another's pattern expands its
   own packs: in pick<I>(fwd<Args>(args)...)... the outer expansion is over
   I alone, the inner one over Args and args, whose pattern is a call
   (googlemock's WithArgsAction: std::get<I>(std::forward_as_tuple(
   std::forward<Args>(args)...))..., LLVM's PassBuilderCallbacksTest.cpp) */
extern "C" int printf(const char *, ...);

template <typename T> T &&fwd(T &a)
{
    return static_cast<T &&>(a);
}

template <unsigned I> struct Pick {
    template <typename... T> static int of(T... a)
    {
        int v[] = {a...};
        return v[I];
    }
};

int digits(int a, int b)
{
    return a * 10 + b;
}

template <typename T, typename U> struct Pair {};
template <typename... P> int count(P...)
{
    return sizeof...(P);
}

template <unsigned... I> struct WithArgs {
    template <typename... Args> static int run(Args... args)
    {
        return digits(Pick<I>::of(fwd<Args>(args)...)...);
    }
    /* an inner pattern with a template-argument-list of two arguments, and
       sizeof... of the inner pack in the outer pattern */
    template <typename... Args> static int width(Args... args)
    {
        return digits((count(Pair<Args, int>()...) + int(I) +
                       int(sizeof...(Args)))...);
    }
};

int main()
{
    printf("%d %d\n", WithArgs<2, 0>::run(1, 2, 3),
           WithArgs<1, 0>::width(5, 6));
    return 0;
}
