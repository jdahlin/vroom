/* cxx-run-flags: -std=c++20 */
/* [dcl.fct]/18 with [dcl.decl]/4: an abbreviated function template's trailing
   requires-clause, which names its parameters and packs (WebKit's
   JSNativeStdFunction::create) */
struct Function {
    int captures;
    static Function make(int, int = 0) { return {0}; }
    static Function make(int, auto... captures)
        requires(sizeof...(captures) > 1)
    {
        return {static_cast<int>(sizeof...(captures))};
    }
    int call(auto x)
        requires(sizeof(x) == 1)
    {
        return 1;
    }
    int call(auto x)
        requires(sizeof(x) > 1)
    {
        return static_cast<int>(sizeof x);
    }
};

int size(auto x)
    requires(sizeof(x) == 4)
{
    return 4;
}
int size(auto x)
    requires(sizeof(x) == 8)
{
    return 8;
}

int main()
{
    if (Function::make(1).captures != 0 || Function::make(1, 2).captures != 0)
        return 1;
    if (Function::make(1, 2, 3L).captures != 2)
        return 2;
    Function f{0};
    if (f.call('a') != 1 || f.call(1.0) != 8)
        return 3;
    if (size(1) != 4 || size(1LL) != 8)
        return 4;
    return 0;
}
