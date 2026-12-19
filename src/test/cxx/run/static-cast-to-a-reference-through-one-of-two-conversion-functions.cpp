/* cxx-run-flags: -std=c++20 */
// [over.match.ref]/1.1: static_cast<int &>(w) takes the conversion function yielding int &,
// not the one yielding const int & (boost utility value_init_test).
template<class T> struct W {
    T v;
    operator T &() { return v; }
    operator const T &() const { return v; }
};
int main()
{
    W<int> w{3};
    static_cast<int &>(w) = 9;
    const W<int> c{4};
    const int &r = static_cast<const int &>(c);
    int &q = static_cast<int &>(w);
    q += 1;
    if (w.v == 10 && r == 4)
        return 0;
    return 1;
}
