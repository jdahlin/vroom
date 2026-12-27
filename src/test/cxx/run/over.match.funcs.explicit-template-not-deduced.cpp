/* cxx-run-flags: -std=c++23 */
/* [over.match.funcs.general]/8, [over.match.copy]/1.1: an explicit
   constructor template is no candidate of a copy-initialization, so it is not
   deduced and its constraints are not asked, which may instantiate what is not
   complete yet (C++23's string_view has such a constructor of a range, which
   asked a Boost.PropertyTree for its iterators) */
extern "C" int printf(const char *, ...);

template <class T> struct hard {
    static_assert(sizeof(T) == 1000, "instantiated");
    static const bool value = true;
};
template <class T>
concept Hard = hard<T>::value;

struct view {
    view(const char *);
    template <class R>
        requires Hard<R>
    explicit view(R &&);
};
struct substituted {
    substituted(int);
    template <class R, class = decltype(hard<R>::value)>
    explicit substituted(R &&);
};
struct heir : view {
    using view::view;
};
template <class T> struct guided {
    guided(int, T);
};
template <class T>
    requires Hard<T>
explicit guided(T) -> guided<T>;
guided(...) -> guided<char>;

struct other {
};

int called(view)
{
    return 1;
}
int called(heir)
{
    return 2;
}
int called(substituted)
{
    return 3;
}
int called(...)
{
    return 4;
}
template <class T, bool = __is_convertible(T, view)> struct lazy {
    static const int size = 5;
};
struct incomplete_here {
    static const int size = lazy<incomplete_here>::size;
};

#if __cplusplus > 202002L
/* P2448R2: a constexpr function need not return */
constexpr int never(bool b)
{
    while (b)
        ;
}
consteval int neither()
{
}
#endif

int main()
{
    other o;
    printf("%d %d %d %d\n", called(o), __is_convertible(other, heir),
           __is_convertible(other, substituted), incomplete_here::size);
    return 0;
}
