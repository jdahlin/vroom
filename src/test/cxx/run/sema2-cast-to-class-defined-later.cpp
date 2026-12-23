/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.res]/8: T(e) of a class not yet defined, e type-dependent, waits for the instantiation, when an explicit specialization has defined it */
template <class T> struct Tag; struct Obj {};
template <class T> struct Impl { T v; template <class U> U cast() const { return static_cast<U>(Tag<Obj>(v)); } };
template <> struct Tag<Obj> { long v; explicit Tag(long v) : v(v) {} explicit operator int() const { return v; } };
int main() { Impl<long> t{4}; return t.cast<int>() - 4; }
