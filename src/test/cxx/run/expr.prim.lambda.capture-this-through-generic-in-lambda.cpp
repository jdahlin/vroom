/* [expr.prim.lambda.capture]/7, [expr.prim.lambda.closure]/12: a generic
   [&] lambda inside a [&] lambda inside a member function names a member:
   the inner lambda captures this, and so does the outer one, though its
   own body names no member; the inner body, instantiated later, accesses
   the member through it (V8's MaglevReducer Select([&](auto& branch)
   ...) in maglev-reducer-inl.h) */
template <class C> int Sel(C cond) { int b = 2; return cond(b); }
struct R {
  int base = 7;
  int cmp(int &b, int k) { return b + k + base; }
  int one() { return Sel([&](auto &branch) { return cmp(branch, 1); }); }
  int two() { auto f = [&]() { return Sel([&](auto &branch) { return cmp(branch, 1); }); }; return f(); }
  int three() { auto f = [&]() { int q = base; return Sel([&](auto &branch) { return cmp(branch, q); }); }; return f(); }
};
int main() { R r; return r.one() + r.two() + r.three() == 36 ? 0 : 1; }
