/* [temp.res]/10, [temp.dep.candidate]/1: f is declared after the template,
   so the substitution into g's return type does not find it and the second
   overload is chosen.  The first declaration of the translation unit is
   the template: its first token is token 0, which must not read as "no
   lookup horizon" (static_assert, constant and run time agree). */
template <class T> constexpr auto g(T t, int) -> decltype(f(t), 0)
{
    return 1;
}
template <class T> constexpr int g(T t, long)
{
    return 2;
}
constexpr int f(int)
{
    return 0;
}
static_assert(g(0, 0) == 2, "");
int main()
{
    if (g(0, 0) != 2)
        return 1;
    return 0;
}
