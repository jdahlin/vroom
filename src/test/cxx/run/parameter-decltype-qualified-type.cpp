/* [dcl.ambig.res]/3: decltype(s)::type in parentheses names a type: a
   function parameter of type pointer to function, not a pointer to member
   ([dcl.mptr]: that needs a '*' after the nested-name-specifier) */
struct S {
    using type = int;
    int m = 4;
};
S s;
int g(int(decltype(s)::type));
int g(int (*p)(int)) { return p(2); }
int twice(int x) { return x * 2; }
int S::*pm = &S::m;
int h(int(decltype(s)::*q)) { return s.*q; }
int main()
{
    if (g(twice) != 4)
        return 1;
    if (h(pm) != 4)
        return 2;
    return 0;
}
