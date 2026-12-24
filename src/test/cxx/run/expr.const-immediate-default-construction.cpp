/* cxx-run-flags: -fsema2 */
/* [expr.const]/13: a subobject made by a consteval default constructor, and
   by one a default member initializer makes an immediate function (P2564R3),
   has the value of the immediate invocation: no such constructor is emitted */
consteval int one()
{
    return 1;
}
template <class F> constexpr int call(F f)
{
    return f();
}
consteval int same(int x)
{
    return x;
}
struct Written {
    int v;
    consteval Written() : v(1)
    {
    }
};
struct Derived : Written {
    char after = 2;
};
struct Holds {
    Written several[3];
    Derived derived;
};
struct Runs {
    Written written;
    Runs()
    {
    }
};
struct Named {
    int p = call(one);
    int q = same(p) + 1;
};
struct HoldsNamed : Named {
    Named several[2];
    int own = 5;
};
struct Defaulted {
    int p = call(one);
    Defaulted() = default;
};
/* (never called) */
int unused(int p = call(one));
struct Unused {
    int p = call(one);
    Unused(int);
};
template <class T> constexpr int in_template(T x)
{
    return call(one) + x;
}
Named global;
int main()
{
    Derived derived;
    Holds holds;
    Runs runs;
    Written *made = new Written[2];
    if (derived.v != 1 || derived.after != 2 || holds.several[2].v != 1)
        return 1;
    if (holds.derived.v != 1 || holds.derived.after != 2)
        return 2;
    if (runs.written.v != 1 || made[1].v != 1)
        return 3;
    Named named;
    HoldsNamed several;
    Named *one_more = new Named;
    if (named.p != 1 || named.q != 2 || global.q != 2 || one_more->q != 2)
        return 4;
    if (several.q != 2 || several.several[1].q != 2 || several.own != 5)
        return 5;
    Defaulted defaulted;
    if (defaulted.p != 1 || in_template(1) != 2)
        return 6;
    delete[] made;
    delete one_more;
    return 0;
}
