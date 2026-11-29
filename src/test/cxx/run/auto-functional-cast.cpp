/* cxx-run-flags: -std=c++23 */
// [expr.type.conv]/1 (C++23): auto(x) is a prvalue copy of x, decayed.
struct S { int v; S(int x) : v(x) {} S(const S &o) : v(o.v + 100) {} };
template <class T>
int through(T &&t) { return auto(t).v; }
int take(int *p) { return *p; }
int main()
{
    int bad = 0;
    int a[3] = {4, 5, 6};
    const int c = 7;
    if (take(auto(a)) != 4) bad |= 1;
    if (auto(c) != 7) bad |= 2;
    if (auto(1.5) != 1.5) bad |= 4;
    S s(3);
    if (through(s) != 103) bad |= 8;
    if (auto{s}.v != 103) bad |= 16;
    return bad;
}
