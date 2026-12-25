/* cxx-run-flags: -std=c++17 -fsema2 */
// [temp.class.spec.mfunc]/1, [temp.local]: a member of a partial specialization
// defined outside it with template parameters of other names
template <class T> struct Result {
    Result(T &&v) : value(v)
    {
    }
    T value;
};
template <class T> struct Result<T &> {
    using Kept = T;
    Result(T &v);
    T *get(T &other) const;
    static int size;
    T *value;
};
template <class Referred>
inline Result<Referred &>::Result(Referred &v) : value(&v)
{
    Referred copy = v;
    copy = {};
}
template <class R> R *Result<R &>::get(R &other) const
{
    R *chosen = value;
    if (!chosen)
        chosen = &other;
    return chosen;
}
template <class R> int Result<R &>::size = sizeof(R) + sizeof(Kept);

// (the partial specialization is found by its parameters' positions)
template <class A, class B> struct Pair {
};
template <class A, class B> struct Pair<A *, B &> {
    using Kept = A;
    int f(A *);
};
template <class A, class B> struct Pair<A &, B *> {
    static constexpr int Kept = 6;
    int f(int);
};
template <class B, class A> int Pair<B *, A &>::f(B *p)
{
    Kept *b = p;
    return *b;
}
template <class B, class A> int Pair<B &, A *>::f(int b)
{
    return Kept * b;
}

int main()
{
    int k = 3, l = 4;
    Result<int &> r(k);
    if (*r.get(l) != 3 || Result<int &>::size != 8)
        return 1;
    if (Pair<int *, char &>().f(&k) != 3 || Pair<int &, char *>().f(2) != 12)
        return 2;
    r.value = nullptr;
    return *r.get(l) - 4;
}
