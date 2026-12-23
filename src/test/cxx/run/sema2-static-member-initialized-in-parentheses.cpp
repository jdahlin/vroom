/* cxx-run-flags: -std=c++20 -fsema2 */
/* [class.static.data]/3, [dcl.ambig.res]/1: Init<S>::value(S::value) defines the
   static data member with its initializer: S::value is no type and value no
   function */
struct Rep { int n; constexpr Rep(int n) : n(n) {} };
struct Str { static constexpr int value = 7; };
template <class S> struct Init { static Rep value; static int k; };
template <class S> constinit Rep Init<S>::value(S::value);
template <class S> int Init<S>::k(S::value);
template <class S> struct Taker { static int size(typename S::type); };
struct Typed { using type = short; };
template <class S> int Taker<S>::size(S::type) { return sizeof(typename S::type); }
int main()
{
    return Init<Str>::value.n + Init<Str>::k - 14 + Taker<Typed>::size(1) - 2;
}
