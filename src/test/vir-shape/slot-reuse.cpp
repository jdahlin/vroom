// Large locals share their bytes: sibling blocks in turn, and the inlined
// copies of a callee at the sites of one round (clang's stack colouring).
// ROW: none
// FLAGS: -fvir-cxx=only
// COUNT: _Z8siblingsi: slot \$\d+ size 4096: 1
// COUNT: _Z6copiesi: slot \$\d+ size 65536: 1
// COUNT: _Z7nothingv: slot \$\d+ size 4096: 1
extern void keep(void *);
int big(int v)
{
    char buf[65536];
    keep(buf);
    return buf[v];
}
void siblings(int n)
{
    {
        char a[4096];
        keep(a);
    }
    {
        char b[4096];
        keep(b);
    }
    {
        char c[4096];
        keep(c);
    }
}
int copies(int n)
{
    return big(1) + big(2) + big(3) + big(4);
}
void nothing()
{
    char a[4096];
    keep(a);
}
