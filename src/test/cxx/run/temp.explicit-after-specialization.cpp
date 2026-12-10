// [temp.spec]/5: an explicit instantiation after an explicit
// specialization has no effect; [temp.explicit]/12: a definition may follow
// a declaration
template <class T>
int f(T)
{
    return 1;
}
template <>
int f(int)
{
    return 2;
}
extern template int f(int);

struct S {
    template <class T>
    int g(T)
    {
        return 3;
    }
    template <class T>
    static int v;
};
template <>
int S::g(int)
{
    return 4;
}
extern template int S::g(int);

template <class T>
int S::v = 5;
extern template int S::v<int>;
template int S::v<int>;

int main()
{
    if (f(1) != 2 || S().g(1) != 4 || S::v<int> != 5)
        return 1;
    return 0;
}
