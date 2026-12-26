/* diag-flags: -std=c++20 -fno-check-uninstantiated-templates */
/* [temp.res]/8: "no diagnostic required": the body of a function template no
   specialization of is needed is not analysed, nor that of a class template's
   member function; one that is needed is */
template <class T> T never(T x)
{
    return undeclared(1);
}
template <class T> int used(T x)
{
    return also_undeclared(2);
}
template <class T> struct S {
    int unused() { return member_undeclared(3); }
    int needed() { return member_also_undeclared(4); }
};
int main()
{
    return used(0) + S<int>().needed();
}
