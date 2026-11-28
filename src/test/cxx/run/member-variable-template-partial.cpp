// [temp.class.spec]/1: a partial specialization of a member variable
// template, defined in the class.
template <class...> struct tuple {};
struct S {
    template <class T>
    static constexpr int v = 1;
    template <class... U>
    static constexpr int v<tuple<U...>> = 2;
    template <class T>
    static constexpr int p = 3;
    template <class T>
    static constexpr int p<T *> = 4;
};

int main()
{
    if (S::v<int> != 1)
        return 1;
    if (S::v<tuple<int, char>> != 2)
        return 2;
    if (S::p<int> != 3)
        return 3;
    if (S::p<int *> != 4)
        return 4;
    return 0;
}
