/* vcc-noref: vcc's own inlining limit (codegen::inline_frame_max): clang inlines
   big_local at every call and shares its buffer, so its frame would fail the
   check below */
/* A callee whose locals take more than 16 KiB stays a call (V8's
   BuildAdaptor, a 128 KiB buffer, was inlined at 235 call sites): the
   caller's own frame stays small.  Measured at run time as the distance
   between the stack address a probe sees from main and from the caller. */
#include <string.h>

static void *volatile sink;
__attribute__((noinline)) static void keep(void *p) { sink = p; }

__attribute__((noinline)) static unsigned long probe(void)
{
    return (unsigned long)__builtin_frame_address(0);
}

/* external and small: inlined by size alone */
int big_local(int v);
int big_local(int v)
{
    char buf[65536];

    memset(buf, v, sizeof buf);
    keep(buf);
    return buf[v * 1000];
}

static unsigned long caller_depth;

__attribute__((noinline)) static int caller(void)
{
    int r = big_local(1) + big_local(2) + big_local(3);

    caller_depth = probe();
    return r;
}

int main(void)
{
    unsigned long reference = probe();

    if (caller() != 6)
        return 1;
#ifdef __OPTIMIZE__
    return reference - caller_depth > 4096;
#else
    return 0; /* -O0 inlines nothing */
#endif
}
