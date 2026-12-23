/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.deduct.call]/10: an argument that does not convert to a parameter of a non-dependent type ends deduction before the constraints, which here ask for the candidate itself with its operands reversed */
template <class T> struct Value {
    T v;
    template <class U>
    static constexpr bool comparable = requires(T t, U u) { t == u; };
    template <class U>
        requires comparable<U>
    friend constexpr bool operator==(const Value &a, const U &b)
    {
        return a.v == b;
    }
};
struct Text {
    const char *p;
};
template <class U> constexpr bool compares = requires(Value<int> v, U u) { v == u; };
static_assert(compares<int> && compares<long>);
static_assert(!compares<Text>);
int main()
{
    Value<int> a{3};
    return !(a == 3 && 3 == a && a != 4 && !(4L == a));
}
