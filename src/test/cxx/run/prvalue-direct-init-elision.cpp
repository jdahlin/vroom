/* cxx-run-flags: -std=c++23 */
// [dcl.init]/17.6.1: T(prvalue of T) and auto(prvalue) are that prvalue;
// no move constructor is needed (this one is deleted).
struct U {
    int v;
    explicit U(int x) : v(x) {}
    U(U &&) = delete;
};
U make() { return U(7); }

int main()
{
    int bad = 0;
    U a = U(U(42));
    U b = auto(U(5));
    U c = U(make());
    U d = auto(U(auto(U(9))));
    if (a.v != 42) bad |= 1;
    if (b.v != 5) bad |= 2;
    if (c.v != 7) bad |= 4;
    if (d.v != 9) bad |= 8;
    return bad;
}
