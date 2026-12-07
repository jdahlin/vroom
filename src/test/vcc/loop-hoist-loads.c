/* Loop-invariant loads (-fhoist-loop-loads, at -O2; vir/pass/hoist-loop-loads.cpp): the ones moved in front of a loop must
   not hide a write that the loop makes to their bytes, a load that the loop's condition
   guards, a call, or a volatile.  Each loop below is one that an unsound hoist breaks. */
#include <stdio.h>

struct st {
    int limit;
    int step;
    int count;
    unsigned short us;
    int *data;
    volatile int vol;
};

/* the field read each round is invariant: hoisted, the sum is the same */
__attribute__((noinline)) static int invariant(struct st *s, int n)
{
    int sum = 0;
    do {
        sum += s->step + s->limit;
        s->count++;
    } while (--n);
    return sum;
}

/* a store through another pointer of the same type changes the field: it must be loaded again */
__attribute__((noinline)) static int same_type_alias(struct st *s, struct st *t, int n)
{
    int sum = 0;
    do {
        sum += s->step;
        t->step += 1;
    } while (--n);
    return sum;
}

/* a store through an int pointer into the field */
__attribute__((noinline)) static int int_store(struct st *s, int *p, int n)
{
    int sum = 0;
    do {
        sum += s->limit;
        *p = sum;
    } while (--n);
    return sum;
}

/* a char store into the int field (a char access aliases everything) */
__attribute__((noinline)) static int char_store(struct st *s, int n)
{
    int sum = 0;
    unsigned char *b = (unsigned char *)&s->limit;
    do {
        sum += s->limit;
        b[1] += 1;
    } while (--n);
    return sum;
}

/* a loop that runs zero times through a pointer its condition guards */
__attribute__((noinline)) static int guarded(struct st *s, int n)
{
    int sum = 0;
    while (n-- > 0 && s)
        sum += s->step;
    return sum;
}

__attribute__((noinline)) static int guarded_dowhile(struct st *s, int n)
{
    int sum = 0;
    for (int i = 0; i < n; i++) {
        if (!s)
            break;
        sum += s->limit;
    }
    return sum;
}

/* a load after an early exit does not run on every way round */
__attribute__((noinline)) static int late(struct st *s, int n, int stop)
{
    int sum = 0;
    for (int i = 0; i < n; i++) {
        if (i == stop)
            break;
        sum += s->step;
    }
    return sum;
}

int bump(struct st *s)
{
    return s->step += 3;
}
int (*volatile bump_ptr)(struct st *) = bump;

/* a call changes the field */
__attribute__((noinline)) static int with_call(struct st *s, int n)
{
    int sum = 0;
    do {
        sum += s->step;
        bump_ptr(s);
    } while (--n);
    return sum;
}

/* a volatile field is read each round */
__attribute__((noinline)) static int volatile_field(struct st *s, int n)
{
    int sum = 0;
    do {
        sum += s->vol;
        s->vol = s->vol + 1;
    } while (--n);
    return sum;
}

/* a store to an array element that is the loaded field's neighbour does not stop the hoist,
   and one that is the field does (the element is loaded through the field's pointer) */
__attribute__((noinline)) static int through_pointer(struct st *s, int n)
{
    int sum = 0;
    do {
        sum += s->data[0];
        s->data[1] += 1;
    } while (--n);
    return sum;
}

__attribute__((noinline)) static int through_pointer_same(struct st *s, int n)
{
    int sum = 0;
    do {
        sum += s->data[0];
        s->data[0] += 1;
    } while (--n);
    return sum;
}

/* a short store next to the int field (strict aliasing and offsets agree) */
__attribute__((noinline)) static int short_store(struct st *s, int n)
{
    int sum = 0;
    do {
        sum += s->limit;
        s->us++;
    } while (--n);
    return sum + s->us;
}

/* an inner loop's load moves out of it, not out of an outer loop that writes it */
__attribute__((noinline)) static int nest(struct st *s, int n, int m)
{
    int sum = 0;
    for (int i = 0; i < n; i++) {
        for (int j = 0; j < m; j++)
            sum += s->step;
        s->step += 1;
    }
    return sum;
}

int main(void)
{
    int arr[2] = {5, 6};
    struct st s = {.limit = 3, .step = 2, .count = 0, .us = 0, .data = arr, .vol = 0};
    struct st t = {0};

    int r, r2;

    r = invariant(&s, 5);
    printf("invariant %d %d\n", r, s.count);
    r = same_type_alias(&s, &t, 4);
    printf("same_type_alias(other) %d %d\n", r, t.step);
    r = same_type_alias(&s, &s, 4);
    printf("same_type_alias(self) %d %d\n", r, s.step);
    printf("int_store(self) %d\n", int_store(&s, &s.limit, 4));
    printf("int_store(other) %d\n", int_store(&s, &t.limit, 4));
    s.limit = 3;
    r = char_store(&s, 4);
    printf("char_store %d %d\n", r, s.limit);
    r = guarded(0, 0);
    r2 = guarded(&s, 3);
    printf("guarded %d %d\n", r, r2);
    r = guarded_dowhile(0, 0);
    r2 = guarded_dowhile(&s, 2);
    printf("guarded_dowhile %d %d\n", r, r2);
    r = late(0, 5, 0);
    r2 = late(&s, 5, 2);
    printf("late %d %d\n", r, r2);
    r = with_call(&s, 4);
    printf("with_call %d %d\n", r, s.step);
    r = volatile_field(&s, 4);
    printf("volatile %d %d\n", r, s.vol);
    r = through_pointer(&s, 4);
    printf("through_pointer %d %d\n", r, arr[1]);
    r = through_pointer_same(&s, 4);
    printf("through_pointer_same %d %d\n", r, arr[0]);
    printf("short_store %d\n", short_store(&s, 4));
    r = nest(&s, 3, 4);
    printf("nest %d %d\n", r, s.step);
    return 0;
}
