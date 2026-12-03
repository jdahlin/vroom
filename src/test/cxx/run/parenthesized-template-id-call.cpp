/* [expr.prim.paren]/1, [over.call.func]: (f<T>)(a) calls the function
   template f with its remaining arguments deduced from the call
   (googletest's (PrintSmartPointer<T>)(ptr, os, 0)); the parentheses keep
   argument-dependent lookup away ([basic.lookup.argdep]/1) */
namespace n {
struct s {};
template <class T> int choose(s, int) { return 20; }
} // namespace n
template <class T, class U> int pick(const U &u, int k)
{
    return static_cast<int>(sizeof(T)) + u + k;
}
template <class T> int choose(n::s, long) { return 1; }
int f(int v) { return (pick<char>)(v, 1); }
int g(int v) { return ((::pick<char>))(v, 2); }
int main()
{
    n::s v;
    return f(1) + g(0) + (choose<int>)(v, 0) == 7 ? 0 : 1;
}
