// [expr.static.cast], [over.over]/1: static_cast<F &>(f) of an overloaded
// f chooses one function, which a template's R (*)(A) parameter then
// deduces from (clang's Registry.cpp SPECIFIC_MATCHER_OVERLOAD).
namespace c { namespace am {
template <class T> struct M { T v; };
typedef M<int> (&callee_Type0)(const M<char> &);
M<int> callee(const M<char> &) { return {1}; }
typedef M<int> (&callee_Type1)(const M<long> &);
M<int> callee(const M<long> &) { return {2}; }
}}
namespace c { namespace am { namespace d {
template <class R, class A> int mk(R (*f)(A), const char *) { return f({}).v; }
template <class R> int mk(R (*f)(), const char *) { return 0; }
int run() {
  int r[] = {mk(static_cast<::c::am::callee_Type0>(::c::am::callee), "x"),
             mk(static_cast<::c::am::callee_Type1>(::c::am::callee), "y")};
  return r[0] == 1 && r[1] == 2 ? 0 : 1;
}
}}}
int main() { return c::am::d::run(); }
