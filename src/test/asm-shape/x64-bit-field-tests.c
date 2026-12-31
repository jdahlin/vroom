/* A bit-field tested is one test of the word that holds it, and one compared with a number is compared where it lies.
 *
 * Why: the C front end reads a field as a 64-bit number, (word >> 5) & 1, and a branch asks for its low half: a load, a
 * shift, an `andq` and a `testl` for each.  CPython asks for `kind`, `compact` and `ascii` in all it does with strings.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2 -O3
 * COUNT: compact: ^\ttest[bl]\t\$32, 8\(%rdi\)$: 1
 * COUNT: compact: ^\t(shr|and)[lq]\t: 0
 * COUNT: data: ^\ttestb\t\$(32|64), : 2
 * COUNT: data: ^\t(shr|and)[lq]\t: 0
 * COUNT: kind: ^\tandl\t\$28, : 1
 * COUNT: kind: ^\tcmpl\t\$4, : 1
 * COUNT: kind: ^\tshr[lq]\t: 0
 */
struct string {
    long references;
    struct {
        unsigned interned : 2, kind : 3, compact : 1, ascii : 1;
    } state;
    void *data;
};
void use(int);
void compact(struct string *s)
{
    if (s->state.compact)
        use(1);
}
void *data(struct string *s)
{
    if (s->state.compact)
        return s->state.ascii ? (char *)(s + 1) : (char *)(s + 1) + 16;
    return s->data;
}
int kind(struct string *s)
{
    return s->state.kind == 1;
}
