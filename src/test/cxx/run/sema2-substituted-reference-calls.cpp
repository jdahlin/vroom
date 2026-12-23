/* cxx-run-flags: -std=c++20 -fsema2 */
// [expr.call]/13: a call in a template of a member function whose dependent
// return type becomes a reference is an lvalue in the specialization
template <class T> struct Traits {
    using reference = T &;
};
template <class T> struct V {
    typedef typename Traits<T>::reference reference;
    T d[2] = {};
    reference back() { return d[0]; }
    static reference first(V &v) { return v.d[0]; }
    void set(T value) { back() = value; }
    int &as_int() { return back(); }
    T copy() { return back(); }
    reference again() { return back(); }
    int twice()
    {
        int &r = back();
        r += 1;
        first(*this) += 1;
        return r + back();
    }
};

int main()
{
    V<int> v;
    v.set(3);
    if (&v.as_int() != &v.d[0] || v.copy() != 3 || &v.again() != &v.d[0])
        return 1;
    return v.twice() == 10 ? 0 : 2;
}
