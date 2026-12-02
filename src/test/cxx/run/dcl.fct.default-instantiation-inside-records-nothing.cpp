/* [basic.def.odr]/4, [temp.inst]: a default argument whose overload
   resolution instantiates a variable template that names a declval-like
   function in noexcept: the instantiation's unevaluated use is not the
   default argument's, so a call using the argument does not need that
   function's (ill-formed) definition (libc++'s std::declval behind
   std::optional<T> m = std::nullopt in V8's json-parser.cc) */
template <class T> struct never { static constexpr bool value = false; };
template <class T> T &&dv() noexcept { static_assert(never<T>::value, "dv only unevaluated"); }
template <class T> constexpr bool nothrow_from = noexcept(T(dv<T>()));
struct Null {};
template <class T> struct Opt {
  bool has = false;
  Opt(Null) {}
  template <class U, bool B = nothrow_from<U>> Opt(U) : has(true) {}
};
struct Tok { Tok(int) noexcept {} };
template <class C> struct Parser {
  int r = 0;
  void report(int t, Opt<Tok> m = Null{});
  void unexpected(int c) { report(c); }
};
template <class C> void Parser<C>::report(int t, Opt<Tok> m) { r = t + m.has; }
int main() { Parser<char> p; p.unexpected(3); return p.r == 3 ? 0 : 1; }
