/* cxx-run-flags: -finstrument-functions */
/* cxx-run-vflags: -fvir-cxx=only */
/* every function not marked no_instrument_function calls the hooks, an
   inlined one too, once at entry and once at each return */
extern "C" int printf(const char *, ...);

static int entered, left;
static void *current[16];
static int depth, unbalanced;

extern "C" __attribute__((no_instrument_function)) void
__cyg_profile_func_enter(void *f, void *)
{
    entered++;
    current[depth++] = f;
}

extern "C" __attribute__((no_instrument_function)) void
__cyg_profile_func_exit(void *f, void *)
{
    left++;
    if (current[--depth] != f)
        unbalanced++;
}

static int twice(int a)
{
    return a * 2;
}

static void branches(int a, int &out)
{
    if (a > 1) {
        out += twice(a);
        return;
    }
    out += a;
}

__attribute__((no_instrument_function)) static void report(int sum)
{
    printf("%d %d %d %d\n", sum, entered, left, unbalanced);
}

int main()
{
    int sum = 0;
    for (int i = 0; i < 4; i++)
        branches(i, sum);
    report(sum);
    return 0;
}
