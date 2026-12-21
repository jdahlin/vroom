/* cxx-run-flags: -std=c++20 -fsema2 */
/* [class.mfct.non-static], [class.this], [over.match.funcs]/4: member
   functions defined in their class (inline, emitted where used), called
   through . and ->, implicitly through this, overloaded by cv-qualifier */
struct S {
    int x;
    int y;
    int get() { return x; }
    int sum() const { return x + this->y; }
    int over(int a) { return a + 1; }
    int over(long a) { return static_cast<int>(a) + 2; }
    int two(int) const { return 10; }
    int two(int) { return 20; }
    void set(int v) { x = v; }
    int twice() { return get() + sum(); }
    S *self() { return this; }
};
int use(const S &r) { return r.two(0) + r.sum(); }
int main()
{
    S s;
    s.set(3);
    s.y = 4;
    S *p = &s;
    int t = s.get() + p->sum() + s.over(1) + s.over(1L) + s.two(0) +
            use(s) + s.self()->twice();
    return t - 62;
}
