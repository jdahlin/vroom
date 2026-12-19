// [basic.scope.pdecl]: g(s, s + 1) in h() finds the two templates above it, not the one
// declared after h (boost algorithm is_palindrome(const char *)); a header's inline
// function is analysed when it is used, after the declarations that follow it.
template <class I> int g(I a, I b)
{
    return 1;
}
template <class R, class P> int g(const R &a, P b)
{
    return 2;
}
inline int h(const char *s)
{
    return g(s, s + 1);
}
template <class P> int g(const char *s, P p)
{
    return 3;
}
