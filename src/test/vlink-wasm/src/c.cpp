inline int shared_inline(int x) { static int calls; return x + ++calls; }
struct V { virtual int f() { return 3; } virtual ~V() {} };
int from_c(int x) { V v; return shared_inline(x) + v.f(); }
