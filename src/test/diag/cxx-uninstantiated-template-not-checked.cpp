/* diag-flags: -std=c++20 -fno-check-uninstantiated-templates */
/* [temp.res]/8: "no diagnostic required": the body of a function template no
   specialization of is needed is not analysed; one that is needed is */
template <class T> T never(T x)
{
    return undeclared(1);
}
template <class T> int used(T x)
{
    return also_undeclared(2);
}
int main()
{
    return used(0);
}
