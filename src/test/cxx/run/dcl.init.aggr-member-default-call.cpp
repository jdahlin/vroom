// [dcl.init.aggr]/5.1, [dcl.init]/17.6.1: an aggregate's member whose
// default member initializer is a call returning the member's own class
// (with a destructor) is that result, built in place and destroyed once
// (clang's CodeGenAction.cpp struct RAII { ... PrevHandler =
// Ctx.getDiagnosticHandler(); } _{Ctx};).
int made, destroyed;
struct Owner {
  int *p;
  explicit Owner(int *p) : p(p) { made++; }
  Owner(Owner &&o) : p(o.p) { o.p = nullptr; made++; }
  ~Owner() {
    if (p)
      destroyed += *p;
  }
};
struct Ctx {
  int value;
  Owner take() { return Owner(&value); }
};
int run() {
  Ctx ctx{5};
  struct RAII {
    Ctx &c;
    Owner prev = c.take();
    ~RAII() { destroyed += 100; }
  } _{ctx};
  return _.prev.p == &ctx.value ? 0 : 1;
}
int main() {
  int r = run();
  return r || made != 1 || destroyed != 105 ? 1 : 0;
}
