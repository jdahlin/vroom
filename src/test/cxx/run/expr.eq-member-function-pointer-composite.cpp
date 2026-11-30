/* [expr.eq]/4, [expr.type]/3: pointers to member functions of a base and a
   derived class compare after conversion to the derived one's (as clang:
   the bullet for pointers to members names non-function types only).
   [expr.eq]/4 Example 2: pdl and pdr name B::f in different B subobjects
   of D, so they compare unequal; pb and pl equal. */
struct B {
    int v = 1;
    int f() { return v; }
    int g() { return v + 1; }
};
struct L : B {};
struct R : B {
    int r = 2;
};
struct D : L, R {};
int main()
{
    int (B::*pb)() = &B::f;
    int (L::*pl)() = pb;
    int (R::*pr)() = pb;
    int (D::*pdl)() = pl;
    int (D::*pdr)() = pr;
    if (pdl == pdr)
        return 1;
    if (!(pb == pl))
        return 2;
    if (pb != pr)
        return 3;
    int (B::*pg)() = &B::g;
    if (pg == pl || !(pg != pr))
        return 4;
    int (L::*null)() = nullptr;
    if (pb == null)
        return 5;
    return 0;
}
