/* cxx-run-flags: -std=c++20 */
// [dcl.type.class.deduct]/1: a variable of a deduced class type with no
// initializer is deduced from no arguments.
template <class T = int> struct Sum {
    T total = T();
    void add(T x) { total += x; }
};
template <class T = short> struct Made {
    Made() : size(sizeof(T)) {}
    unsigned size;
};
int main()
{
    Sum s;
    s.add(3);
    static Made a, b;
    const Made c;
    if (s.total != 3 || a.size != 2 || b.size != 2 || c.size != 2)
        return 1;
    return 0;
}
