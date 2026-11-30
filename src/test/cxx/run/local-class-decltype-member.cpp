// [expr.prim.id]/3: a non-static data member of the enclosing class in an
// unevaluated operand inside a local class (Stockfish nnue_architecture.h).
struct In { struct OutputBuffer { int v[4]; }; int f() const { return 7; } };
struct A {
  In fc_0;
  int propagate() {
    struct Buffer { typename decltype(fc_0)::OutputBuffer out; int n = sizeof(fc_0); };
    Buffer b{}; b.out.v[1] = fc_0.f();
    return b.out.v[1] + b.n;
  }
};
int main() { A a; return a.propagate() == 7 + (int)sizeof(In) ? 0 : 1; }
