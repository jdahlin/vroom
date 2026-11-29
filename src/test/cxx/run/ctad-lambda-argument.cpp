/* [over.match.class.deduct]/1, [expr.prim.lambda.closure]/1: a
   lambda-expression that is the argument of a declaration whose type is a
   deduced class (libc++'s `__scope_guard guard([&] { va_end(ap); })`) is
   one closure type, for the deduction and for the initialization */
template <class F> struct guard {
    F f;
    int &count;
    guard(F x, int &c) : f(x), count(c) {}
    ~guard() { count += f(); }
};
template <class F> guard(F, int &) -> guard<F>;
template <class F> struct holder {
    F f;
    holder(F x) : f(x) {}
    int call() { return f(); }
};
int main() {
    int total = 0;
    int base = 7;
    {
        guard g([&] { return base; }, total);
    }
    holder h([base] { return base + 1; });
    if (h.call() != 8)
        return 1;
    if (total != 7)
        return 2;
    return 0;
}
