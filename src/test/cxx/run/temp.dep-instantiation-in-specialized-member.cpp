/* cxx-run-flags: -std=c++20 -fsema2 */
// [temp.dep]/3: an instantiation asked for by the explicit specialization of
// a member of another class template does not look into dependent bases,
// whose injected-class-names (Head's, of each element) would be ambiguous
template <int I, class T> struct Head {
    T value;
};
template <int I, class... T> struct Elements;
template <int I, class T>
struct Elements<I, T> : private Head<I, T> {
    typedef Head<I, T> Base;
    constexpr Elements(T v) : Base{v} {}
    static T &head(Elements &e) { return static_cast<Base &>(e).value; }
};
template <int I, class T, class... R>
struct Elements<I, T, R...> : Elements<I + 1, R...>, private Head<I, T> {
    typedef Elements<I + 1, R...> Inherited;
    typedef Head<I, T> Base;
    constexpr Elements(T v, R... rest) : Inherited(rest...), Base{v} {}
    static T &head(Elements &e) { return static_cast<Base &>(e).value; }
};
template <class T> struct Holder {
    T held;
    int sum();
};
template <> inline int Holder<int>::sum()
{
    Elements<0, int, char, long> e(1, 2, 3);
    return Elements<0, int, char, long>::head(e) +
           Elements<1, char, long>::head(e) + held;
}
int main()
{
    Holder<int> h{4};
    return h.sum() != 7;
}
