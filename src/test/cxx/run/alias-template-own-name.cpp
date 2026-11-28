/* [basic.scope.pdecl]: an alias-declaration's locus is after it, so a name
   its defining-type-id shares with the alias template (abseil's
   IsDecomposable) means the earlier declaration, not the alias: also when
   the type-id is analysed again with a use's arguments. */
extern "C" int printf(const char *, ...);

template <class A, class... Ts> struct Count {
    static constexpr int value = 100 + sizeof...(Ts);
};

struct in_class {
    template <class... Ts> using Count = Count<void, Ts...>;
    template <class... Ts> static int use()
    {
        return Count<Ts...>::value;
    }
};

template <class T> struct in_template {
    template <class... Ts> using Count = Count<T, Ts...>;
    int count() const
    {
        return Count<T, T, T>::value;
    }
};

namespace inner
{
template <class T> using Count = Count<T, T>;
int count()
{
    return Count<char>::value;
}
} // namespace inner

/* a base's member of the name, and a member declared after the alias */
template <class T> struct Pick {
    static constexpr int value = 1;
};
struct base {
    template <class T> struct Pick {
        static constexpr int value = 2;
    };
};
struct derived : base {
    template <class T> using Pick = Pick<T>;
};
template <class T> struct Later {
    static constexpr int value = 3;
};
struct later {
    template <class T> using Alias = Later<T>;
    template <class T> using Later = Alias<T>;
};

int main()
{
    printf("%d %d\n", in_class::Count<int, int>::value,
           in_class::use<int, char, long>());
    printf("%d %d\n", in_template<long>().count(),
           in_template<int>::Count<>::value);
    printf("%d\n", inner::count());
    printf("%d %d\n", derived::Pick<int>::value, later::Later<int>::value);
}
