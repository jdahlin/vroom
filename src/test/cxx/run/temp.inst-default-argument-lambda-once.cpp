/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.inst]: a default argument is instantiated once for a function: each call has the same closure type (two of one name did not assemble), so the same specialization and its static variable */
template <class T> int count(T) { static int n = 0; return ++n; }
template <class T> int free_one(int a = count([] { return 1; })) { return a; }
template <class T> inline int inline_one(int a = count([] { return 5; })) { return a; }
struct S {
    template <class T> int member(int a = count([] { return 2; })) { return a; }
    int plain(int a = count([] { return 3; })) { return a; }
};
template <class T> struct C {
    int of_class(int a = count([] { return 4; })) { return a; }
};
int main()
{
    S s;
    C<int> c;
    decltype(free_one<int>()) unevaluated = 0;
    if (free_one<int>() != 1 || free_one<int>() != 2)
        return 1;
    if (inline_one<int>() != 1 || inline_one<int>() != 2 || inline_one<char>() != 1)
        return 2;
    if (s.member<int>() != 1 || s.member<int>() != 2 || s.member<char>() != 1)
        return 3;
    if (s.plain() != 1 || s.plain() != 2)
        return 4;
    if (c.of_class() != 1 || c.of_class() != 2)
        return 5;
    return unevaluated;
}
