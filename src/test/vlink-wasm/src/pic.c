extern int ext_data; int ext_fn(int); int own_data = 5; static int own_static[4] = {1,2,3,4};
__attribute__((visibility("hidden"))) int hid = 9; int *ptr = &own_data; int *eptr = &ext_data; int (*fp)(int) = ext_fn;
static int sfn(int a) { return a + own_static[a & 3]; }
int own_fn(int a) { own_data += a; hid++; return ext_fn(a) + ext_data + sfn(a); }
int (*get(int k))(int) { if (k) return ext_fn; return k == 0 ? own_fn : sfn; }
const char *str(void) { return "hello"; }
