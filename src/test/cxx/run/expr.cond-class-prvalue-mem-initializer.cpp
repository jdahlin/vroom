// A conditional expression whose operands are class prvalues initializes a
// member in place ([expr.cond]/7, [dcl.init]/17.6.1): an object that points
// into itself (as LLVM's SmallVector, in IntervalMapOverlaps' posA) keeps
// pointing at its own storage.
struct self {
    int buf[2];
    int *p;
    self(int v) : p(buf) { buf[0] = v; }
    self(const self &o) : p(buf) { buf[0] = o.buf[0]; }
    bool ok() const { return p == buf; }
};
static self make(int v) { return self(v); }
struct holder {
    self a;
    self b;
    holder(bool c) : a(c ? make(1) : make(2)), b(a.ok() ? make(3) : make(4)) {}
};
int main() {
    holder h(true), k(false);
    if (!h.a.ok() || !h.b.ok() || !k.a.ok() || !k.b.ok()) return 1;
    if (h.a.buf[0] != 1 || k.a.buf[0] != 2 || h.b.buf[0] != 3) return 2;
    self s = h.a.ok() ? make(5) : make(6);
    return s.ok() && s.buf[0] == 5 ? 0 : 3;
}
