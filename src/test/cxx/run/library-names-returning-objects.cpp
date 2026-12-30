/* std::move that returns an object is no cast (clang's
   SemaCXX/libcxx_move_hack.cpp, GCC's analyzer/torture/std-string-pr125304.C),
   and member templates that differ in constraints or return type are overloads
   though one is static (GCC's cpp2a/concepts-memfun2.C). */
namespace std
{
template <class T> struct plain {
    using type = T;
};
template <class T> typename plain<T>::type move(T x)
{
    x.n++;
    return x;
}
} // namespace std
struct Number {
    int n;
};

template <bool B> struct Overloads {
    template <class...> int f()
    {
        return 1;
    }
    template <class...>
    static int f()
        requires B
    {
        return 2;
    }
    template <class T> long g(T *)
    {
        return 3;
    }
    template <class T> static int g(T *) = delete;
};

int main()
{
    Number a{4};
    if (std::move(a).n != 5 || a.n != 4)
        return 1;
    if (Overloads<true>().f() != 2 || Overloads<false>().f() != 1)
        return 2;
    return 0;
}
