/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: [temp.names]/7: a constrained alias template with dependent
   arguments in the members of a class template and in a template's body */
template <class T> concept Small = sizeof(T) <= 4;
template <Small T> using S = T;
template <class T> struct W {
    using type = S<T>;
    T held;
    friend S<T> read(const W &w) { return w.held; }
    void set(S<T> v) { held = v; }
    S<T> get() const { return held; }
};
template <class T> int twice(T v)
{
    using Local = S<T>;
    Local copy = v;
    return copy + copy;
}
int main()
{
    W<int> w{1};
    w.set(2);
    W<int>::type value = read(w);
    return !(value == 2 && w.get() == 2 && twice(3) == 6);
}
