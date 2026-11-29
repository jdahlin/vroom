/* [stmt.if]/2, [dcl.spec.auto]: a discarded return statement deduces
   nothing, outside a template too */
auto f()
{
    if constexpr (false) {
        return 0;
    }
    return 0.5;
}
auto g()
{
    if constexpr (true) {
        return 'a';
    } else {
        return 2L;
    }
}
int main()
{
    if (f() != 0.5 || sizeof(g()) != 1 || g() != 'a')
        return 1;
    return 0;
}
