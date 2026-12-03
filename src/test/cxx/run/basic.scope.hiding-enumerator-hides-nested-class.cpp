struct Expr {
  struct Register { int n; };
  Register r;
  enum { Unknown = 0, Register, Memory, Implicit };
  int get() const { return r.n + Register; }
  int k() const { struct Expr::Register q = {5}; return q.n; }
};
int main() {
  Expr x; x.r.n = 3;
  if (x.get() != 4) return 1;
  if (x.k() != 5) return 2;
  if (Expr::Memory != 2) return 3;
  return 0;
}
