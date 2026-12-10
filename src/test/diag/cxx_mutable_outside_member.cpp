/* diag-differs: vcc points at the keyword, clang at the name */
/* [dcl.stc]/8: mutable is for non-static data members. */
mutable int g;
void f()
{
    mutable int l;
}
