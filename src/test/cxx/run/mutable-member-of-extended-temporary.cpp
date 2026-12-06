/* [dcl.stc]/8, [class.temporary]/6: a temporary bound to a const
   reference of static storage whose class has a mutable member is writable
   through that member: not read-only data */
struct S {
    mutable int n;
};
const S &r = S{1};
struct T {
    S s[2];
};
const T &t = T{{{1}, {2}}};
int main()
{
    r.n = 2;
    t.s[1].n = 5;
    if (r.n != 2 || t.s[1].n != 5)
        return 1;
    return 0;
}
