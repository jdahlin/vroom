/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [basic.def]/5, [class.mem]/15, [stmt.return]/2, [temp.param]/6: what
   void may not do (the parser refuses the combinations [dcl.type]/2
   forbids: sema2-fundamental-combination) */
void f;                 /* [basic.def]/5 */
struct S {
    void m;             /* [class.mem]/15 */
};
void g()
{
    return 1;           /* [stmt.return]/2 */
}
int h()
{
    return;             /* [stmt.return]/2 */
}
template <void P> int t; /* [temp.param]/6 */
