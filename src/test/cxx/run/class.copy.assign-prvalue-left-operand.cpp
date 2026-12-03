/* [class.copy.assign]/12, [basic.lval]/7: a prvalue class left operand of the implicitly-defined assignment operator is materialized, and the assignment is an lvalue (LLVM's E.setFlags(E.getFlags() = JITSymbolFlags::HasError)) */
struct Flags {
  unsigned char bits;
  enum Kind { None = 0, Err = 4 };
  Flags(Kind k = None) : bits(k) {}
};
struct Sink { int n; };
static int tmps;
struct Heavy {
  int v;
  Heavy(int x = 0) : v(x) {}
  Heavy(const Heavy &o) : v(o.v) { tmps++; }
  Heavy &operator=(const Heavy &) = default;
};
struct Plain { int a, b; };
Flags getFlags() { return Flags(); }
Plain getPlain() { return Plain{1, 2}; }
Heavy getHeavy() { return Heavy(5); }
int use(Flags f) { return f.bits; }
int use2(const Plain &p) { return p.a + p.b; }
int main() {
  int r = use(getFlags() = Flags::Err);
  if (r != 4) return 1;
  Plain q{7, 8};
  if (use2(getPlain() = q) != 15) return 2;
  Heavy h(9);
  if ((getHeavy() = h).v != 9) return 3;
  return 0;
}
