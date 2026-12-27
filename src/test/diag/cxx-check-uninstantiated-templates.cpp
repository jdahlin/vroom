/* diag-flags: -std=c++20 -fcheck-uninstantiated-templates */
/* [temp.res]/8: a function template no specialization of is needed has its
   body analysed where it is defined when the option asks for it */
template <class T> T never(T x)
{
    return undeclared(1);
}
template <class T> int used(T x)
{
    return x;
}
int main()
{
    return used(0);
}
