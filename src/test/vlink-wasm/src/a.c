extern int add(int, int);
extern int counter;
extern const char *msg(void);
int table[4] = {1, 2, 3, 4};
static int zeros[100];
__attribute__((weak)) int weak_default(void) { return 7; }
int weak_undefined(void) __attribute__((weak));
typedef int (*Fn)(int, int);
static int sub(int a, int b) { return a - b; }
Fn pick(int w) { return w ? add : sub; }
__attribute__((constructor)) static void init(void) { counter += 100; }
__attribute__((constructor(101))) static void init_early(void) { counter = 5; }
__attribute__((export_name("run"))) int run(int x)
{
    zeros[3] = x;
    const char *m = msg();
    int r = pick(1)(x, table[2]) + pick(0)(x, 1) + zeros[3] + counter + m[0] + weak_default();
    if (weak_undefined)
        r += weak_undefined();
    return r;
}
void _start(void) { run(1); }
