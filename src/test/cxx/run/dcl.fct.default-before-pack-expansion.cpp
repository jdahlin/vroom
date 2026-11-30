/* [dcl.fct.default]/4: a default argument may be followed by a parameter
   expanded from a parameter pack.  f<>() uses n's default; in f<int> the
   default is followed by t, which every call gives, so a call passes n
   too ([expr.call]/7 Example 1: f<int>() is ill-formed). */
template <typename... T> int f(int n = 7, T... t)
{
    return n + static_cast<int>(sizeof...(t));
}
int main()
{
    if (f<>() != 7)
        return 1;
    if (f() != 7)
        return 2;
    if (f<int>(1, 2) != 2)
        return 3;
    if (f(3, 4, 5) != 5)
        return 4;
    return 0;
}
