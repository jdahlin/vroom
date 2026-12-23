/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.names]/7: a constrained alias template with dependent arguments in a
   default member initializer, a mem-initializer, a default argument and a
   noexcept-specifier is checked where that is instantiated, and not before */
template <class T>
concept Small = sizeof(T) <= 4;
template <Small T> using Of = T;

template <class T> struct A {
    T v = Of<T>(3);
    int w = 1;
    A() = default;
    A(int) : v(Of<T>(4)), w(2)
    {
    }
    int f(int x = sizeof(Of<T>))
    {
        return x;
    }
    void g() noexcept(sizeof(Of<T>) == 4)
    {
    }
};

template <class T> int h(T, int x = sizeof(Of<T>))
{
    return x;
}

int main()
{
    A<int> a, b(1);
    if (a.v != 3 || a.w != 1 || b.v != 4 || b.w != 2)
        return 1;
    if (a.f() != 4 || h(1) != 4 || !noexcept(a.g()))
        return 2;
    /* (none of A<long long>'s is instantiated) */
    if (sizeof(A<long long>) != 16 || h(1LL, 2) != 2)
        return 3;
    A<long long> *none = nullptr;
    if (none)
        return none->f(1);
    return 0;
}
