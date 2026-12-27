extern "C" { extern int ext_data; int ext_fn(int); extern int weak_data __attribute__((weak)); int weak_fn(int) __attribute__((weak));
__attribute__((visibility("hidden"))) extern int hid; int own_fn(int); extern char __heap_base; extern int own_data; }
__attribute__((weak)) int wdef(int a) { return a + 1; }
struct S { virtual int f(); int x; S(int); virtual ~S(); }; S::S(int a) : x(a) {} int S::f() { return x; } S::~S() {}
S global(ext_data); int (*table[])(int) = {ext_fn, own_fn, wdef, weak_fn}; int *data[] = {&ext_data, &hid, &weak_data, &own_data}; const char *s[] = {"one", "two", "hello"};
static int st(int a){ return a*3; } static int zero[100]; int (*pick(int a))(int) { zero[a]=1; return a ? st : wdef; }
int use(int a) { if (&weak_data) a += weak_data; if (weak_fn) a += weak_fn(a); return a + wdef(a) + hid + (int)(long)&__heap_base + own_fn(a) + table[a&3](a) + pick(a)(zero[3]); }
