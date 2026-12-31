/* A const record or union whose one member says all of it is its value where it is copied or compared.
 *
 * Why: each operation of CPython's interpreter stores PyStackRef_NULL, a union of one integer, and loaded it.
 *
 * TARGET: x86_64-linux-gnu aarch64-linux-gnu
 * LEVEL: -O1 -O2 -O3
 * NO-TEXT: store: null_reference
 * NO-TEXT: nested: wrapped
 * NO-TEXT: is_null: null_reference
 * TEXT: two: pair
 */
typedef union {
    unsigned long bits;
} reference;
struct wrapper {
    struct {
        reference r;
    } inner;
};
static const reference null_reference = {.bits = 1};
static const struct wrapper wrapped = {{{7}}};
static const struct {
    int a, b;
} pair = {3, 4};
void store(reference *p) { p[-1] = null_reference; }
void nested(struct wrapper *p) { *p = wrapped; }
int is_null(reference r) { return r.bits == null_reference.bits; }
void two(void *p) { __builtin_memcpy(p, &pair, sizeof pair); }
