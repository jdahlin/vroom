/* cxx-run-flags: -std=c++20 -fsema2 */
/* constrained alias templates with dependent arguments in alias templates'
   definitions, their constraints asked where the arguments are known */
template <class T>
concept has_value = requires { typename T::value; };

template <has_value T> using value_of = typename T::value;

template <class T> using twice_of = value_of<T> *;

template <has_value T> using through = twice_of<T>;

template <class T> struct identity {
    using type = T;
};
template <class T> using lazy = typename identity<value_of<T>>::type;

struct Has {
    using value = int;
};
struct Has_not {
};

template <class T> constexpr int probe()
{
    if constexpr (requires { typename twice_of<T>; })
        return 1;
    else
        return 0;
}

template <class T> constexpr int probe_lazy()
{
    if constexpr (requires { typename lazy<T>; })
        return 1;
    else
        return 0;
}

template <class T> int pick(twice_of<T>) { return 2; }
template <class T> int pick(...) { return 3; }

/* in a member's signature, of a class template */
template <class T> struct Member {
    template <class U = T> static int take(twice_of<U>) { return 4; }
    template <class U = T> static int take(...) { return 5; }
    template <class U = T> static through<U> *give(int) { return nullptr; }
    template <class U = T> static int give(...) { return 6; }
};

/* in a body: a local requires-expression, and an alias named there */
template <class T> int body()
{
    constexpr bool direct = requires { typename value_of<T>; };
    constexpr bool second = requires { typename through<T>; };
    if constexpr (requires { typename lazy<T>; }) {
        lazy<T> made = 8;
        twice_of<T> where = &made;
        return *where + direct + second;
    } else {
        return direct * 10 + second;
    }
}

int main()
{
    static_assert(probe<Has>() == 1);
    static_assert(probe<Has_not>() == 0);
    static_assert(probe_lazy<Has>() == 1);
    static_assert(probe_lazy<Has_not>() == 0);
    int n = 0;
    through<Has> p = &n;
    lazy<Has> m = 4;
    if (*p != 0 || m != 4)
        return 1;
    if (pick<Has>(p) != 2)
        return 2;
    if (pick<Has_not>(p) != 3)
        return 3;
    if (Member<Has>::take<>(p) != 4 || Member<Has_not>::take<>(p) != 5)
        return 4;
    if (Member<Has>::give<>(0) != nullptr || Member<Has_not>::give<>(0) != 6)
        return 5;
    if (body<Has>() != 10)
        return 6;
    if (body<Has_not>() != 0)
        return 7;
    return 0;
}
