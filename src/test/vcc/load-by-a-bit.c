/* One of two fields by a condition (one load at a selected offset): a Huffman decoder's walk, fields at offset 0 and
 * below the pointer, floats, and a search down a tree, which stays a branch. */
#define NOINLINE __attribute__((noinline))
struct node { struct node *zero; double weight[2]; struct node *one; char is_leaf, value; };

NOINLINE static int decode(const unsigned char *in, int bits, const struct node *root, char *out)
{
    const struct node *at = root;
    int made = 0;
    for (int done = 0; done < bits; done++) {
        at = in[done >> 3] >> (7 - (done & 7)) & 1 ? at->one : at->zero;
        if (at->is_leaf)
            out[made++] = at->value, at = root;
    }
    return made;
}
NOINLINE static double weight(const struct node *n, unsigned k) { return k & 4 ? n->weight[1] : n->weight[0]; }
NOINLINE static long around(const long *p, int x) { return x > 3 ? p[-2] : p[1]; }
NOINLINE static long or_nothing(const long *p, int x) { return x > 3 ? p[1] : 0; }

struct tree { int key; struct tree *less, *more; };
NOINLINE static int depth(const struct tree *t, int key)
{
    int steps = 1;
    while (t && t->key != key)
        t = key < t->key ? t->less : t->more, steps++;
    return t ? steps : -steps;
}

int main(void)
{
    /* a: 0, b: 10, c: 11 */
    struct node a = {.is_leaf = 1, .value = 'a'}, b = {.is_leaf = 1, .value = 'b'}, c = {.is_leaf = 1, .value = 'c'};
    struct node inner = {.zero = &b, .one = &c, .weight = {1.5, 2.5}}, root = {.zero = &a, .one = &inner};
    static const unsigned char coded[] = {0x5b, 0x40}; /* 0 10 11 0 11 | 0 10 */
    static const char want[] = "abcacab";
    char out[16];

    if (decode(coded, 11, &root, out) != 7)
        return 1;
    for (int i = 0; i < 7; i++)
        if (out[i] != want[i])
            return 2;
    if (weight(&inner, 4) != 2.5 || weight(&inner, 3) != 1.5)
        return 3;
    long numbers[] = {10, 20, 30, 40};
    if (around(numbers + 2, 4) != 10 || around(numbers + 2, 3) != 40)
        return 4;
    if (or_nothing(0, 3) || or_nothing(numbers, 4) != 20)
        return 5;
    struct tree one = {1, 0, 0}, three = {3, 0, 0}, two = {2, &one, &three};
    return depth(&two, 1) != 2 || depth(&two, 3) != 2 || depth(&two, 2) != 1 || depth(&two, 9) != -3;
}
