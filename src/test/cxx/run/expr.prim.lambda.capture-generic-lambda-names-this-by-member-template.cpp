/* cxx-run-flags: -std=c++20 */
/* [expr.prim.lambda.capture]/7: a generic lambda with a capture-default, passed as an argument in a member function template, whose body names a non-static member function template with explicit template arguments (GetArg<Ops, ops.value>()...) uses this, so it captures it (V8 CodeGenerator::GetArgumentValuesAsTuple, BaselineCompiler). */
template <int V> struct C { static constexpr int value = V; };
template <class... A> int total(A... a) { return (a + ... + 0); }
static int use2(auto f) { return f(C<1>{}, C<2>{}); }
struct Gen {
  int base = 10;
  template <class Ops, int V> int GetArg() { return V + base; }
  template <class Ops> int Run() { return use2([&](auto... ops) { return total(GetArg<Ops, ops.value>()...); }); }
};
int main() { Gen g; return g.Run<int>() == 23 ? 0 : 1; }
