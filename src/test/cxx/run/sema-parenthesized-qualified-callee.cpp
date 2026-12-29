/* cxx-run-flags: -std=c++20 */
/* [dcl.ambig.res]/2: (N::M::max)() is a call of what the parentheses name:
   () is no cast-expression, so the tokens before it are no cast notation,
   whatever a later step finds the qualified name to be (Boost.Asio's
   tests, against the max macro) */
template <class C> struct TP { static TP max() { return TP(); } int v = 7; };
struct Clock { typedef TP<Clock> time_point; };
template <class C> struct Timer { typedef typename C::time_point time_point; int at(time_point p) { return p.v; } };
typedef Timer<Clock> system_timer;
int main()
{
    system_timer t;
    int b = t.at((system_timer::time_point::max)());
    return b != 7;
}
