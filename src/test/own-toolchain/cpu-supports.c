//% requires arch=x86_64
/* The processor's features are read before the program's own constructors. */
static int early;

__attribute__((constructor)) static void start(void)
{
    early = __builtin_cpu_supports("sse2") != 0;
}

int main(void)
{
    __builtin_cpu_init();
    return early && __builtin_cpu_supports("sse2") ? 0 : 1;
}
