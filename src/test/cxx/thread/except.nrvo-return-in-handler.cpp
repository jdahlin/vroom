// [class.copy.elision]/1.1: a variable is constructed in the result object
// only if every return statement returns it; a return statement in a
// handler of a try-block counts (clang's NRVO).  The other return
// constructs a different object in the result object, which the variable's
// destructor must not destroy.
static int live;
/* owns a heap int: a destroyed copy of the bytes is a dangling pointer */
struct S {
    int *p;
    S() : p(new int(0)) { live++; }
    S(int x) : p(new int(x)) { live++; }
    S(const S &o) : p(new int(*o.p)) { live++; }
    ~S() { delete p; live--; }
};
static bool first(S &s)
{
    try {
        throw;
    } catch (const char &) {
        *s.p = 1;
        return true;
    } catch (...) {
    }
    return false;
}
static S translate()
{
    S res;
    if (first(res))
        return res;
    try {
        throw;
    } catch (...) {
        return S(7);
    }
}
int main()
{
    try {
        throw 1;
    } catch (int) {
        S a = translate();
        if (*a.p != 7)
            return 1;
        if (live != 1)
            return 2;
    }
    return live;
}
