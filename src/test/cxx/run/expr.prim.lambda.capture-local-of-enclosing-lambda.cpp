/* [expr.prim.lambda.capture]/7: a [&] lambda inside a [=] lambda that
   names a local of the outer lambda's body refers to that local: not a
   const copy by the outer [=] (V8's builtins-internal-gen.cc:
   BranchIfSameValue(key, property, &skip, ...)) */
struct L { int v = 0; };
void hit(L *l) { l->v++; }
template <class F> void each(F f) { f(1); }
int run(int c) {
  int r = 0;
  auto outer = [=, &r](int k) {
    L skip;
    each([&](int i) { hit(&skip); (void)i; });
    r = skip.v + k + c;
  };
  outer(2);
  return r;
}
int main() { return run(3) - 6; }
