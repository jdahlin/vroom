/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [dcl.init.list]/7: narrowing that a template argument decides is an error
   in the specialization; one it does not decide, in the template */
template <int N> int big()
{
    char c{N};
    return c;
}

template <class T> void fixed()
{
    char c{1000};
}

int use()
{
    return big<1>() + big<1000>();
}
