/* [temp.expl.spec]/12 and [dcl.fct.def.delete]/2: an explicit specialization
   of a function template whose primary is "= delete" is a function of its
   own, defined and callable (libc's expects_bool_condition). */
namespace d {
template <typename T> constexpr bool expects(T value) = delete;
template <> constexpr bool expects<bool>(bool value) { return value; }
} // namespace d
template <typename T> constexpr bool overflows(T a, T b, T &res)
{
    return __builtin_add_overflow(a, b, &res);
}
int main()
{
    int e = 2147483647, s = 1;
    if (__builtin_expect(d::expects(overflows(e, s, e)), false))
        return d::expects(true) ? 0 : 1;
    return 2;
}
