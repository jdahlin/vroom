// A declaration under a case label declares its variables in the
// enclosing block ([stmt.label]/1; only selection and iteration statements
// give a substatement a block scope of its own, [basic.scope.block]/1),
// also a declaration of several declarators: the objects live, and are
// destroyed, with the switch's block.  clang's CStringChecker:
// `case strlcat: ProgramStateRef StateZeroSize, StateNonZeroSize;` was
// destroyed at once and its frame bytes reused while still read.
static int destroyed;
struct handle {
    int *p = nullptr;
    handle() {}
    handle(int *q) : p(q) {}
    handle(const handle &o) : p(o.p) {}
    ~handle() { destroyed++; }
};
static int a = 1;
__attribute__((noinline)) static handle make(int k) {
    if (k)
        return handle(&a);
    return handle();
}
static int f(int kind, int k) {
    int r = 0;
    switch (kind) {
    case 0:
        r = 100;
        break;
    case 1:
    case 2:
        handle z, n;
        z = make(k);
        if (destroyed != 1)
            return -1;
        if (z.p && !n.p)
            r = 1;
        else
            r = 2;
        break;
    }
    return r;
}
int main() {
    if (f(1, 1) != 1 || destroyed != 3)
        return 1;
    destroyed = 0;
    if (f(2, 0) != 2 || destroyed != 3)
        return 2;
    return f(0, 0) == 100 ? 0 : 3;
}
