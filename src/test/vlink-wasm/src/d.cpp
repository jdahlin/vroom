inline int shared_inline(int x) { static int calls; return x + ++calls; }
struct V { virtual int f() { return 3; } virtual ~V() {} };
int from_c(int);
extern "C" void operator_delete_stub() {}
void operator delete(void *) noexcept {}
void operator delete(void *, unsigned long) noexcept {}
extern "C" int cxx_run(int x) { V v; return shared_inline(x) + from_c(x) + v.f(); }
extern "C" void _start() { cxx_run(1); }
