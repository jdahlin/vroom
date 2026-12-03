// [basic.lookup.classref]/4, [expr.ref]: in E1.A::m the first name of the
// nested-name-specifier is also looked up in the class of E1 (LLVM's
// TLI.ReciprocalEstimate::Disabled, an enumeration that is a member of the
// class); E1 is evaluated.
struct TL {
    enum Estimate : int { Unspecified = -1, Disabled = 0, Enabled = 1 };
    int get() const { return 0; }
};
int evaluated;
TL global;
const TL &object()
{
    evaluated++;
    return global;
}
int check(const TL &tl)
{
    int e = tl.get();
    if (e == tl.Estimate::Disabled)
        return 0;
    return 1;
}
int main()
{
    TL t;
    if (check(t) != 0)
        return 1;
    if (object().Estimate::Enabled != 1)
        return 2;
    if (evaluated != 1)
        return 3;
    const TL *p = &t;
    if (p->Estimate::Unspecified != -1)
        return 4;
    return 0;
}
