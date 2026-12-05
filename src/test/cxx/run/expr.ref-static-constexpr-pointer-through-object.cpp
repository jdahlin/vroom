/* [expr.ref]/6.1: a static data member named by a class member access is
   the variable; its operand is evaluated (a comma in the tree).  A static
   constexpr const char *const read so is its address constant, not a value
   the fold keeps (LLVM's DILineInfo::ApproxString, Info.ApproxString:
   "(approximate)" printed empty) */
struct Info {
    static constexpr const char *const Approx = "(approximate)";
    static constexpr const int *const None = nullptr;
    int line = 1;
};
int evaluated;
__attribute__((noinline)) const Info &get(const Info &i)
{
    evaluated++;
    return i;
}
__attribute__((noinline)) int length(const char *s)
{
    int n = 0;
    while (s && s[n])
        n++;
    return n;
}
int main()
{
    Info i;
    if (length(i.Approx) != 13 || length(Info::Approx) != 13)
        return 1;
    if (length(get(i).Approx) != 13 || evaluated != 1)
        return 2;
    if (i.None || get(i).None || evaluated != 2)
        return 3;
    return 0;
}
