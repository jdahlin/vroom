/* cxx-run-flags: -std=c++20 */
/* [abi:expressions]: a call of an overloaded static member function of a non-template class in a requirement, Utils::ToMaybeLocal(v): Xcl sr5UtilsE12ToMaybeLocal fL0p_ E (V8 EnterV8InternalScope::EscapeMaybe). */
namespace v8 {
struct H1 {}; struct H2 {};
struct Utils {
  static int ToMaybeLocal(H1) { return 1; }
  static int ToMaybeLocal(H2) { return 2; }
};
struct Scope {
  template <typename From>
    requires requires(From v) { Utils::ToMaybeLocal(v); }
  auto EscapeMaybe(From value) { return Utils::ToMaybeLocal(value); }
};
int f(Scope &s) { return s.EscapeMaybe(H1{}); }
}
int main() { v8::Scope s; return v8::f(s) == 1 ? 0 : 1; }
