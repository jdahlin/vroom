// Dependent member templates as template template arguments, deduction from
// the most derived base, inherited constructors ranked, builtins that
// __has_builtin answers for, and enumerators clang folds.
/* cxx-run-flags: -std=c++20 */
template <template <typename> class T> struct Inst {
    static constexpr int size = sizeof(T<char>);
};
template <typename T> struct Holder {
    template <typename A> struct Bind {
        A a;
        T t;
    };
    template <typename A> using Pointer = A *;
};
template <typename T> int sizes()
{
    return Inst<Holder<T>::template Bind>::size +
           Inst<Holder<T>::template Pointer>::size;
}

template <typename... T> struct List;
template <> struct List<> {};
template <typename T, typename... Rest> struct List<T, Rest...> : List<Rest...> {
    int own = sizeof(T);
};
struct Pair : List<int, char> {};
template <typename... T> int count(const List<T...> &)
{
    return sizeof...(T);
}

struct Record {
    int x, y;
};
enum Offsets { OffsetOfY = (int)(long)&((Record *)0)->y };

int bound(double d)
{
    int *p = new int[static_cast<int>(d)]();
    int sum = p[0] + p[1];
    delete[] p;
    return sum;
}

int main()
{
    if (sizes<int>() != 8 + sizeof(char *))
        return 1;
    if (count(Pair()) != 2)
        return 2;
    if (OffsetOfY != 4)
        return 3;
    if (bound(2.5) != 0)
        return 4;
#if __has_cpp_attribute(clang::musttail) >= 0 && !__has_cpp_attribute(likely)
    return 5;
#endif
    return 0;
}
