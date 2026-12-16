// delete-loops: a loop that ends, has no effect and computes nothing read after it goes, as
// clang's loop-deletion.  What stays: an effect (a volatile load, asm, a store), a value read
// after the loop, and a loop not proven to end.
// ROW: delete-loops
// STAGE: delete-loops
// CHECK-NOT: empty_constant: brif
// CHECK-NOT: empty_parameter: brif
// CHECK-NOT: empty_down: brif
// CHECK-NOT: empty_do_while: brif
// CHECK-NOT: dead_sum: brif
// CHECK-NOT: dead_load: brif
// CHECK-NOT: dead_nest: brif
// (not proven to end; C11 lets a loop with a condition that is not constant be taken to)
// CHECK-NOT: assumed_unsigned_wrap: brif
// CHECK-NOT: assumed_stride: brif
// CHECK-NOT: assumed_inclusive: brif
// CHECK-NOT: assumed_string: brif
// CHECK-NOT: assumed_list: brif
// CHECK-NOT: assumed_do: brif
// CHECK-NOT: assumed_empty_body: brif
// (the loop that does not end is not the one whose test is marked)
// CHECK: keep_inner_return: brif
// CHECK: keep_inlined_goto: brif
// CHECK-NOT: final_count: br b\d+\(v
// CHECK-NOT: final_sum: br b\d+\(v
// CHECK: final_sum: mul
// CHECK: keep_gauss: brif
// CHECK: keep_volatile: brif
// CHECK: keep_atomic: brif
// CHECK: keep_atomic: aload
// (a packed _Atomic is at an odd address: no atomic load, which faults on arm64)
// CHECK-NOT: read_packed: aload
// CHECK: keep_timed_wait: brif
// (a read of an _Atomic is an atomic load: as an ordinary one it left the loop that waits)
// CHECK: keep_spin: aload\.4
// CHECK: keep_spin: brif
// CHECK: keep_call: brif
// CHECK: keep_fence: brif
// CHECK: keep_pointer_store: brif
// CHECK: keep_found: brif
// CHECK: keep_two_exits: brif
// CHECK: keep_collatz: brif
// CHECK: keep_constant_condition: brif
// CHECK: keep_asm: brif
// CHECK: keep_store: brif
extern volatile int vg;
extern int g;
void empty_constant(void)
{
    for (int i = 0; i < 1000000; ++i)
        ;
}
void empty_parameter(int n)
{
    for (int i = 0; i < n; ++i)
        ;
}
void empty_down(long n)
{
    while (n > 0)
        --n;
}
void empty_do_while(int n)
{
    int i = 0;
    do
        ++i;
    while (i < n);
}
void dead_sum(int n)
{
    int s = 0;
    for (int i = 0; i < n; ++i)
        s += i * i;
}
void dead_load(const int *p, int n)
{
    for (int i = 0; i < n; ++i)
        (void)p[i];
}
void dead_nest(int n)
{
    for (int i = 0; i < n; ++i)
        for (int j = 0; j < i; ++j)
            ;
}
void keep_volatile(int n)
{
    for (int i = 0; i < n; ++i)
        (void)vg;
}
extern _Atomic int ag;
extern int flag;
extern void external(void);
void keep_atomic(int n)
{
    for (int i = 0; i < n; ++i)
        (void)ag;
}
void keep_spin(void)
{
    while (!ag)
        ;
}
void keep_timed_wait(void)
{
    for (int i = 0; i < 1000; ++i)
        if (__atomic_load_n(&flag, __ATOMIC_ACQUIRE))
            break;
}
void keep_call(int n)
{
    for (int i = 0; i < n; ++i)
        external();
}
void keep_fence(int n)
{
    for (int i = 0; i < n; ++i)
        __atomic_thread_fence(__ATOMIC_SEQ_CST);
}
void keep_pointer_store(int *p, int n)
{
    for (int i = 0; i < n; ++i)
        p[i] = 0;
}
int keep_found(const int *p, int n, int x)
{
    int i;
    for (i = 0; i < n; i++)
        if (p[i] == x)
            break;
    return i;
}
int keep_two_exits(const char *s, int n)
{
    for (int i = 0; i < n; i++)
        if (!s[i])
            return 1;
    return 0;
}
unsigned keep_collatz(unsigned x)
{
    unsigned c = 0;
    while (x != 1) {
        x = x & 1 ? 3 * x + 1 : x / 2;
        c++;
    }
    return c;
}
/* may run for ever, and C does not let a compiler assume it ends */
void keep_constant_condition(unsigned x)
{
    while (1) {
        if (x == 10)
            return;
        x += 2;
    }
}
void keep_asm(int n)
{
    for (int i = 0; i < n; ++i)
        __asm__ volatile("");
}
void keep_store(int n)
{
    for (int i = 0; i < n; ++i)
        g = i;
}
int final_count(int n)
{
    int i;
    for (i = 0; i < n; ++i)
        ;
    return i;
}
int final_sum(int n)
{
    int s = 0;
    for (int i = 0; i < n; ++i)
        s += 3;
    return s;
}
/* what a round adds changes with the round */
int keep_gauss(int n)
{
    int s = 0;
    for (int i = 0; i < n; ++i)
        s += i;
    return s;
}
struct node {
    struct node *next;
};
void assumed_string(const char *s)
{
    int i = 0;
    while (s[i])
        ++i;
}
void assumed_list(struct node *p)
{
    while (p)
        p = p->next;
}
void assumed_do(const char *s)
{
    int i = 0;
    do {
    } while (s[i++]);
}
void assumed_empty_body(const char *s, int i)
{
    while (s[i++])
        ;
}
int keep_inner_return(int x)
{
    for (;;) {
        while (x) {
            return 7;
        }
    }
}
static __attribute__((always_inline)) inline int spin(unsigned x)
{
again:
    if (x)
        goto again;
    return 0;
}
int keep_inlined_goto(unsigned x, volatile unsigned *v)
{
    while (spin(x) || *v) {
    }
    return 7;
}
/* i != n in steps of 2 may never hold */
void assumed_unsigned_wrap(unsigned n)
{
    for (unsigned i = 0; i != n; i += 2)
        ;
}
void assumed_stride(unsigned i, unsigned n)
{
    while (i != n)
        i += 4;
}
/* n may be UINT_MAX */
void assumed_inclusive(unsigned n)
{
    for (unsigned i = 0; i <= n; ++i)
        ;
}
struct __attribute__((packed)) packed {
    char c;
    _Atomic int x;
};
int read_packed(struct packed *p)
{
    return p->x;
}
