/* cxx-run-flags: -std=c++20 */
/* cxx-run-xfail: TODO.md R24-86, the old analysis has no static local of a template as a template argument */
/* [temp.arg.nontype]: the static local of a function template's specialization, named by a template
   argument or a local class's member while the function is called nowhere: it is defined all the
   same */
template <typename = void> auto member()
{
    static int s = 3;
    struct Local {
        static int *address() { return &s; }
    };
    return Local{};
}
template <int *P> struct Holds {
    static int *address() { return P; }
};
template <typename = void> auto argument()
{
    static int s = 4;
    return Holds<&s>{};
}
template <int &R> struct Refers {
    static constexpr int &value = R;
};
template <typename = void> auto called()
{
    static int s = 5;
    s++;
    return Refers<s>{};
}
auto &named = decltype(called())::value;

int main()
{
    if (*decltype(member())::address() != 3)
        return 1;
    if (*decltype(argument())::address() != 4)
        return 2;
    if (named != 5)
        return 3;
    called();
    if (named != 6)
        return 4;
    return 0;
}
