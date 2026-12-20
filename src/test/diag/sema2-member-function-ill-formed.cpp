/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [class.mem]/5, [stmt.return]/2: what a member function may not do */
struct A {
    int f();
    int f();          /* [class.mem]/5 */
    int x;
    void x();         /* [class.mem]/5 */
    void g()
    {
        return 1;     /* [stmt.return]/2 */
    }
    int h()
    {
        return;       /* [stmt.return]/2 */
    }
};
