/* vtest-expect exit=0
   [basic.lookup.argdep]/1: the arguments' namespaces are searched where the
   callee is an unqualified name; one in parentheses names what was found
   where the template was written */
template <class T> int pick(T) { return 1; }
template <class T> int least(T, long) { return 1; }
namespace n
{
struct S {};
int pick(S) { return 2; }
template <class T> int least(T, int) { return 2; }
} // namespace n
template <class T> int parenthesized(T t) { return (pick)(t); }
template <class T> int parenthesized_id(T t) { return (pick<T>)(t); }
template <class T> int plain(T t) { return pick(t); }
template <class T> int plain_id(T t) { return pick<T>(t); }
template <class T> auto in_the_type(T t) -> decltype((pick<T>)(t)) { return (::pick)(t); }
template <class T> int better_by_argument(T t) { return (least<T>)(t, 1); }
struct Nested {
    template <class T> int operator()(T t)
    {
        return [](auto u) { return (pick)(u) * 10 + (pick<decltype(u)>)(u); }(t);
    }
};
namespace n
{
template <class T> int pick(T) { return 4; }
} // namespace n
int main()
{
    n::S s;
    if (parenthesized(s) != 1)
        return 1;
    if (parenthesized_id(s) != 1)
        return 2;
    if (plain(s) != 2)
        return 3;
    if (in_the_type(s) != 1)
        return 4;
    if (Nested()(s) != 11)
        return 5;
    if (plain_id(1) != 1)
        return 6;
    if (better_by_argument(s) != 1)
        return 7;
    return 0;
}
