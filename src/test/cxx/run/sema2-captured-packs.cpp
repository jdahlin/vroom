/* cxx-run-flags: -std=c++20 -fsema2 */
/* cxx-run-requires: os!=windows */
// [expr.prim.lambda.capture]/17: packs captured by copy, by reference and
// implicitly, init-capture packs, and sizeof... of one; a constant's
// destruction and a narrowing as substitution failures; a template template
// parameter's own default; a return past which a case label is
template <typename... A> int sum(A... a) { return (0 + ... + a); }
template <typename... A> int by_copy(A... a)
{
    return [a...] { return sum(a...); }();
}
template <typename... A> int by_reference(A... a)
{
    [&a...] { ((a += 1), ...); }();
    return sum(a...);
}
template <typename... A> int implicitly(A... a)
{
    return [=] { return [&] { return sum(a...) + (int)sizeof...(a); }(); }();
}
template <typename... A> int init(A... a)
{
    return [... b = a * 2] { return sum(b...) + (int)sizeof...(b); }();
}
template <typename T> auto narrows(T t, int) -> decltype(char{t}, 1)
{
    return 1;
}
template <typename T> int narrows(T, long) { return 2; }
template <typename T, typename S> struct Sized { char t[sizeof(S)]; };
template <template <typename T, typename S = short> class C> struct Uses {
    C<int> c;
};
int destroyed = 0;
struct D {
    int v;
    ~D() { destroyed++; }
};
int value(D d) { return d.v; }
int pick(int i)
{
    switch (i) {
    case 0: return value(D{5});
    case 1: return 7;
    }
    return 9;
}
int main()
{
    if (by_copy(1, 2, 3) != 6 || by_reference(1, 2, 3) != 9)
        return 1;
    if (implicitly(1, 2) != 5 || init(1, 2, 3) != 15 || init() != 0)
        return 2;
    if (narrows(1, 0) != 2 || narrows('a', 0) != 1)
        return 3;
    if (sizeof(Uses<Sized>) != sizeof(short))
        return 4;
    if (pick(1) != 7 || destroyed != 0 || pick(0) != 5 || destroyed != 1)
        return 5;
    return 0;
}
