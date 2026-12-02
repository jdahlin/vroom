/* [temp.variadic]/5, [expr.prim.lambda]: a generic lambda's auto... args
   inside a function template whose own pack is args declares a new pack:
   its declarator-id is no use of the outer one (V8's turboshaft
   ExplicitTruncationReducer, operation->Explode([this](auto... args) ...)) */
struct C {
  int base = 1;
  template <class... A> int reduce(A... a) { return (base + ... + a); }
  template <class F> int explode(F f) { return f(10, 20); }
  template <class... Args> int go(bool t, Args... args) {
    if (!t) return reduce(args...);
    return explode([this](auto... args) -> int { return reduce(args...); });
  }
};
int main() {
  C c;
  if (c.go(false, 2, 3) != 6) return 1;
  if (c.go(true, 2, 3) != 31) return 2;
  return 0;
}
