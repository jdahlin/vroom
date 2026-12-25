/* diag-vxx-flags: -std=c++20 */
/* [over.call.func]/3: without this, a non-static member overload resolution
   chooses makes the call ill-formed: the static ones are not all there is */
struct S {
    int n;
    int f(int);
    static int f(char);
    static int named() { return f(1); }
    static int qualified() { return S::f(1); }
    static int in_lambda()
    {
        return [] { return f(1); }();
    }
    static int chosen() { return f('a') + [] { return f('a'); }(); }
};
