/* [expr.prim.lambda.capture], [dcl.spec.auto]/10: in a generic lambda that
   initializes auto merge, a local int *merge of its body hides that
   variable: no capture of it (V8's maglev-regalloc.cc) */
void load(int *&p, int *q) { p = q; }
int f(int k) {
  int x = k;
  auto merge = [&](auto &regs, int reg) {
    int *merge;
    load(merge, &x);
    return *merge + regs + reg;
  };
  int r = 1;
  return merge(r, 2);
}
int main() { return f(3) == 6 ? 0 : 1; }
