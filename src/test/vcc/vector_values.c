/*% skip when=os:emscripten why=_Float16 and __bf16 are not supported on WebAssembly, in clang and in vcc */
/* Vectors' values where the order, the precision or the bits are easily got wrong: an operand that the other operand's
   call changes, halves computed as floats and rounded once, lanes of one bit, more lanes than a list names, an
   element with less alignment than its type, a volatile one, lanes through the ellipsis. */
#include <stdarg.h>
#include <stdio.h>

typedef int I4 __attribute__((vector_size(16)));
typedef int I8 __attribute__((vector_size(32)));
typedef short S8 __attribute__((vector_size(16)));
typedef _Float16 H8 __attribute__((vector_size(16)));
typedef _Bool B8 __attribute__((ext_vector_type(8)));
typedef _Bool B100 __attribute__((ext_vector_type(100)));

static int failures;
static void same(const char *what, long got, long want)
{
    if (got != want) {
        printf("%s: %ld, not %ld\n", what, got, want);
        failures++;
    }
}

static I4 global = {1, 2, 3, 4};
__attribute__((noinline)) static I4 changes(void)
{
    global += 10;
    return global;
}

__attribute__((noinline)) static int left_first(void)
{
    I4 sum = global + changes();
    return sum[0];
}

/* ([impl.clang], FLT_EVAL_METHOD's excess precision: a * b is not rounded to a half before the sum) */
__attribute__((noinline)) static H8 once_rounded(H8 a, H8 b)
{
    return a * b + b * a - a;
}

__attribute__((noinline)) static B8 bits(B8 a, int i, int *n)
{
    a[i] = 1;
    a[(*n)++] ^= 1;
    a[i + 1] = !a[i];
    a[0] = a[7] = a[i];
    return a;
}

struct __attribute__((packed)) Packed {
    char before;
    I4 v;
};
__attribute__((noinline)) static struct Packed packed(struct Packed s, I4 v)
{
    s.v += v;
    s.v[2] = 9;
    return s;
}

__attribute__((noinline)) static int listed(int n, ...)
{
    va_list list;
    int sum = 0;
    va_start(list, n);
    for (int i = 0; i < n; i++) {
        I4 a = va_arg(list, I4);
        I8 b = va_arg(list, I8);
        sum += a[0] + a[3] + b[7];
    }
    va_end(list);
    return sum;
}

int main(void)
{
    same("the left operand, read before the call", left_first(), 12);

    H8 third = {0.2f, 0.3f, 0.4f};
    H8 seventh = {1.3f, 1.6f, 1.9f};
    H8 rounded = once_rounded(third, seventh);
    for (int i = 0; i < 3; i++) {
        float a = third[i], b = seventh[i];
#if defined(__x86_64__)
        const _Float16 want_half = a * b + b * a - a;
#else
        /* ([impl.clang]: elsewhere each operation is rounded) */
        const _Float16 product = a * b;
        const _Float16 sum = product + product;
        const _Float16 want_half = sum - third[i];
#endif
        same("halves", rounded[i] == want_half, 1);
    }

    int n = 2;
    B8 b = bits((B8){1, 0, 1, 1, 0, 0, 1, 0}, 4, &n);
    const int want[8] = {1, 0, 0, 1, 1, 0, 1, 1};
    for (int i = 0; i < 8; i++)
        same("a bit", b[i], want[i]);
    same("an index evaluated once", n, 3);
    B8 chosen = __builtin_shufflevector(b, (B8){0, 1, 1}, 9, 0, 1, 2, 12, 10, 7, 3);
    const int picked[8] = {1, 1, 0, 0, 0, 1, 1, 1};
    for (int i = 0; i < 8; i++)
        same("a bit shuffled", chosen[i], picked[i]);

    volatile _Bool one = 1;
    B100 many = {1, 0, 1, one, 0, 0, 0, 0, one, 1};
    many[99] = one;
    int count = 0;
    for (int i = 0; i < 100; i++)
        count += many[i];
    same("bits after the list", count, 6);

    S8 whole = __builtin_convertvector(((H8){1.5f, -2.5f, 300, 4, 5, 6, 7, -8.75f}), S8);
    same("a half to an integer", whole[0] * 100000 + whole[1] * 1000 + whole[2] + whole[7], 98292);

    struct Packed s = packed((struct Packed){1, {1, 2, 3, 4}}, (I4){5, 6, 7, 8});
    same("unaligned", s.v[0] + s.v[1] * 10 + s.v[2] * 100 + s.v[3] * 1000, 12986);

    volatile I4 v = {1, 2, 3, 4};
    v += global;
    v[1] = 4;
    v += 1;
    I4 now = v;
    same("volatile", now[0] + now[1] * 100, 513);

    same("through the ellipsis",
         listed(2, (I4){1, 2, 3, 4}, (I8){0, 0, 0, 0, 0, 0, 0, 8}, (I4){5, 6, 7, 8}, (I8){0, 0, 0, 0, 0, 0, 0, 100}), 126);
    return failures;
}
