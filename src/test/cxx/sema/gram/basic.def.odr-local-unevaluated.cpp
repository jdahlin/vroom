// [basic.def.odr]/3, [class.local]/1: an enclosing function's local variable
// used in an unevaluated operand inside a local class is not odr-used and is
// well-formed.
void f() {
    int x = 1;
    struct Local {
        int g() {
            decltype(x) y = sizeof(x);
            return y;
        }
    };
    Local().g();
}
