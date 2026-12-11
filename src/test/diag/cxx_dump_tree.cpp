/* diag-flags: -x c++ -std=c++20 */
/* diag-vpp-flags: -fcxx-dump=tree */
/* the tree's dump reaches every kind of node here without an internal error */
int f(int x)
{
    int y = x;
    return y;
}
int h(int a = f(1), int line = __builtin_LINE());
int k()
{
    return h();
}
