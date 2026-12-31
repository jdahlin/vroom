#include "shared.h"
NONE L ten(L a, L b, L c, L d, L e, L f, L g, L h, L i, L j)
{
    return a + 2 * b + 3 * c + 4 * d + 5 * e + 6 * f + 7 * g + 8 * h + 9 * i + 10 * j;
}
NONE double mixed(int a, double x, L b, double y, float z) { return a + x * 2 + b * 3 + y * 4 + z; }
NONE struct pair pair(struct pair s, L k)
{
    struct pair r = {s.b + k, s.a};
    return r;
}
NONE struct big big(struct big s, L k)
{
    s.a += k;
    return s;
}
NONE struct point point(struct point s, signed char k)
{
    struct point r = {s.y * k, s.x};
    return r;
}
/* values live across calls of the C convention, which keeps the registers they came in */
NONE L calls_back(L a, L b, L (*back)(L))
{
    L first = back(a);
    L second = back(b);
    return first * 1000 + second * 10 + a + b;
}

#define NEXT __attribute__((musttail)) return operations[*code](frame, stack, code + 1, count + 1, table)
static NONE L push(L *frame, L *stack, const unsigned char *code, L count, const void *table)
{
    *stack++ = *code++;
    NEXT;
}
static NONE L add(L *frame, L *stack, const unsigned char *code, L count, const void *table)
{
    stack[-2] += stack[-1];
    stack--;
    NEXT;
}
__attribute__((noinline)) static void rare(L *at, L with) { *at = *at * 2 + with; }
/* a slow path with a frame, in front of the same jump */
static NONE L twice(L *frame, L *stack, const unsigned char *code, L count, const void *table)
{
    if (__builtin_expect(stack[-1] > 100, 0))
        rare(&stack[-1], count);
    else
        stack[-1] *= 2;
    NEXT;
}
static NONE L store(L *frame, L *stack, const unsigned char *code, L count, const void *table)
{
    frame[*code++] = *--stack;
    NEXT;
}
static NONE L load(L *frame, L *stack, const unsigned char *code, L count, const void *table)
{
    *stack++ = frame[*code++];
    NEXT;
}
static NONE L stop(L *frame, L *stack, const unsigned char *code, L count, const void *table)
{
    return stack[-1] * 100 + count + (table == operations);
}
operation const operations[6] = {stop, push, add, twice, store, load};
NONE L start(L *frame, L *stack, const unsigned char *code, L count, const void *table)
{
    NEXT;
}

/* its caller expects every register of the C convention back: the callees here keep none, and a call in
   tail position is no jump */
L ordinary(L a, L b, L c, L d, L e, L f, L g)
{
    L sum = ten(a, b, c, d, e, f, g, a, b, c);
    return sum + a + b * 3 + c + d + e + f + g;
}
double ordinary_floating(double a, double b, double c, double d)
{
    return mixed(1, a, 2, b, 3) + a + b + c + d;
}
