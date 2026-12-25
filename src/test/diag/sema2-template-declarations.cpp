/* [temp.pre], [temp.param], [dcl.fct.default]: template declarations that
   are ill-formed */
/* diag-vxx-flags: -std=c++20 -fsema2 */
extern "C" {
template <class T> void with_c_linkage(T);
}
template <class T> void added(T, int);
template <class T> void added(T, int = 0);
template <class T> void middle(T = 0, int);
template <class T> const int uninitialized;
template <class T> constexpr void constexpr_first(T);
template <class T> void constexpr_first(T)
{
}
template <class... T, class U> struct PackFirst;
template <static int N> struct Stored;
template <struct A {} a> struct Defines;
struct Befriending {
    template <class T = int> friend void befriended();
};
template <class T> int main()
{
    return 0;
}
