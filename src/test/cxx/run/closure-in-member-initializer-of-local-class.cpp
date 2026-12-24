//% flags -std=c++20
/* [abi:mangling-scope], [abi:closure-types]: a closure type of a data member's
   initializer in a local class is in that class, so two local classes of one
   name in a function give their closure types two names (OpenTTD's
   company_gui.cpp defined one symbol twice) */
template <class F> int call(F f) { return f(); }

int chosen(int which)
{
    if (which) {
        struct Local {
            int a = call([] { return 1; });
            int b = call([] { return 2; });
        } l;
        return l.a * 10 + l.b;
    }
    struct Local {
        int a = call([] { return 3; });
        int b = call([] { return 4; });
    } l;
    return l.a * 10 + l.b;
}

int main()
{
    if (chosen(1) != 12)
        return 1;
    if (chosen(0) != 34)
        return 2;
    return 0;
}
