/* An interpreter of ten operations that jump to each other through a table of labels (arm64 holds the table's address in
 * a register), with calls in some, counts in memory that are taken down, and an array in a record. */
#define NOINLINE __attribute__((noinline))

struct frame { long head[6]; long locals[16]; long *top; unsigned references; };
enum { PUSH, LOAD, STORE, ADD, MUL, CALL, JUMP_IF, DROP, SWAP, STOP };

static int dropped;
NOINLINE static void drop(struct frame *f) { dropped++; f->references = 5; }
NOINLINE static long half(long x) { return x / 2; }

NOINLINE static long run(const unsigned short *code, struct frame *f, long (*function)(long))
{
    static const void *const table[] = {&&push, &&load, &&store, &&add, &&mul, &&call, &&jump_if, &&drop, &&swap, &&stop};
    const unsigned short *next = code;
    long *sp = f->top, kept;
    unsigned oparg;
#define NEXT                                                                                                           \
    do {                                                                                                               \
        unsigned word = *next++;                                                                                       \
        oparg = word >> 8;                                                                                             \
        goto *table[word & 255];                                                                                       \
    } while (0)
    NEXT;
push: *sp++ = oparg; NEXT;
load: *sp++ = f->locals[oparg & 15]; NEXT;
store:
    kept = f->locals[oparg & 15];
    f->locals[oparg & 15] = *--sp;
    f->top = sp;
    if (!(kept & 1) && --f->references == 0)
        drop(f);
    sp = f->top;
    NEXT;
add: sp[-2] += sp[-1]; sp--; NEXT;
mul: sp[-2] *= sp[-1]; sp--; NEXT;
call: sp[-1] = function(sp[-1]); NEXT;
jump_if: if (*--sp) next = code + oparg; NEXT;
drop: sp--; if (--f->references == 0) drop(f); NEXT;
swap: kept = sp[-1]; sp[-1] = sp[-2]; sp[-2] = kept; NEXT;
stop: f->top = sp; return sp[-1];
}

#define OP(name, arg) (name | (arg) << 8)
int main(void)
{
    /* total = 0; i = 100; do { total = total + i * 3; i = i / 2; } while (i); total */
    static const unsigned short code[] = {
        OP(PUSH, 0), OP(STORE, 1), OP(PUSH, 100), OP(STORE, 2),
        OP(LOAD, 1), OP(PUSH, 3), OP(LOAD, 2), OP(MUL, 0), OP(ADD, 0), OP(STORE, 1),
        OP(LOAD, 2), OP(CALL, 0), OP(PUSH, 9), OP(SWAP, 0), OP(STORE, 2), OP(DROP, 0),
        OP(LOAD, 2), OP(JUMP_IF, 4), OP(LOAD, 1), OP(STOP, 0)};
    long stack[16], want = 0;
    struct frame f = {.top = stack, .references = 5};
    for (long i = 100; i; i /= 2)
        want += i * 3;
    if (run(code, &f, half) != want || f.locals[2] != 0 || f.top != stack + 1)
        return 1;
    return dropped != 3;
}
