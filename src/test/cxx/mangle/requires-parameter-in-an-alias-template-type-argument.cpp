// MANGLE: _Z4callI7has_getQrQT__Xcl7declvalIDTcldtcl7declvalIDtfL0p_EEE3getEEEEEEvS1_
// A type argument written in a requires-expression that is an alias template
// of a decltype naming the requires-expression's own parameters is analysed
// with those parameters in scope ([expr.prim.req]/3, [abi:mangle.decltype]).
template <class T> T declval();
template <class T> struct holder { using type = T; };
template <class T>
using result_t = decltype(declval<T>().get());
struct has_get { int get(); };
template <class F>
    requires requires(F f) { declval<result_t<decltype(f)>>(); }
void call(F);
void use()
{
    call(has_get());
}
