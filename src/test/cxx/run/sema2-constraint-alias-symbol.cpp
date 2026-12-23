/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.names]/7, [temp.constr.decl]: a type-constraint whose argument is a
   constrained alias template's: the alias's constraint is part of the
   associated constraints, the symbol names the type-constraint alone */
template <class T, class U> concept Same = __is_same(T, U);
template <class T> concept Small = sizeof(T) <= 4;
template <Small T> using Alias = T;

template <class T> struct S {
    template <Same<Alias<T>> U> int f(U u)
    {
        return u;
    }
};

template <class T, Same<Alias<T>> U> int g(T, U u)
{
    return u;
}

int main()
{
    S<int> s;
    return s.f(1) + g(1, 2) - 3;
}
