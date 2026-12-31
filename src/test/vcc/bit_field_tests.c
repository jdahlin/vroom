// Bit-fields tested and compared: against 0, against each number they hold, of a word in memory and one read twice,
// signed ones, ones above bit 11 and ones that end at bit 31.
#include <stdio.h>
struct state { unsigned interned : 2, kind : 3, compact : 1, ascii : 1, rest : 9, high : 15, top : 1; };
struct wide { unsigned long long low : 30, middle : 5, upper : 29; };
struct with_sign { int a : 3, b : 5, c : 24; };
#define NOINLINE __attribute__((noinline))
NOINLINE int compact(const struct state *s) { return s->compact ? 3 : 4; }
NOINLINE int top(const struct state *s) { if (s->top) return 5; return s->high ? 6 : 7; }
NOINLINE int kind_is(const struct state *s) { return (s->kind == 1) | (s->kind == 4) << 1 | (s->kind != 7) << 2; }
NOINLINE int kind_one(const struct state *s) { return s->kind == 1; }
NOINLINE int kind_never(const struct state *s) { return s->kind == 9; }
NOINLINE int same_kind(const struct state *s, const struct state *t) { return s->kind == t->kind; }
NOINLINE int rest_is(const struct state *s) { return s->rest == 300; }
NOINLINE int middle(const struct wide *w) { return w->middle ? 1 : 0; }
NOINLINE int middle_is(const struct wide *w) { return w->middle == 17; }
NOINLINE int upper(const struct wide *w) { return w->upper != 0; }
NOINLINE int negative(const struct with_sign *s) { return (s->a < 0) | (s->b == -3) << 1 | (s->c == -1) << 2; }
NOINLINE int long_field(unsigned long long x) { return (int)((x >> 3) & 7) == 5; }
NOINLINE int long_high(unsigned long long x) { return (int)((x >> 33) & 1); }
NOINLINE int long_across(unsigned long long x) { return (int)((x >> 28) & 0xff) == 0x81; }
int main(void)
{
    for (unsigned i = 0; i < 8; i++) {
        struct state s = {i & 3, i, i & 1, i >> 1 & 1, 293 + i, i & 2, i >> 2};
        struct state t = {0, 3, 0, 1, 1, 1, 1};
        struct wide w = {~0u >> 2, i + 14, i & 4};
        struct with_sign n = {(int)i - 4, (int)i - 6, (int)i - 3};
        printf("%d %d %d %d %d %d %d  %d %d %d  %d\n", compact(&s), top(&s), kind_is(&s), kind_one(&s),
               kind_never(&s), same_kind(&s, &t), rest_is(&s), middle(&w), middle_is(&w), upper(&w), negative(&n));
        printf("%d %d %d\n", long_field(~0x38ull | (unsigned long long)i << 3), long_high((unsigned long long)i << 32),
               long_across((0x7eull + i) << 28 | 0xfffffff));
    }
    struct wide none = {5, 0, 9};
    printf("%d\n", middle(&none));
    return 0;
}
