/* sums and differences of several words, whose carries stay in the flags, against the same done a bit at a time */
typedef unsigned long long word;
typedef unsigned int half;
typedef unsigned __int128 wide;
int printf(const char *, ...);

#define NI __attribute__((noinline))
enum { WORDS = 5 };

/* x + y + c, or x - y - c, bit by bit: its carry */
static NI int slow(word x, word y, int c, int subtracts, int bits, word *r)
{
    word sum = 0;
    for (int i = 0; i < bits; i++) {
        int p = x >> i & 1, q = y >> i & 1, s = p ^ q ^ c;
        if (subtracts)
            c = (!p & (q | c)) | (q & c);
        else
            c = (p & q) | (p & c) | (q & c);
        sum |= (word)s << i;
    }
    *r = sum;
    return c;
}

static NI word add_fixed(word *r, const word *a, const word *b)
{
    word carry = 0;
    for (int i = 0; i < WORDS; i++) {
        word sum = a[i] + b[i], total = sum + carry;
        carry = (sum < a[i]) | (total < sum);
        r[i] = total;
    }
    return carry;
}
static NI word add_any(word *r, const word *a, const word *b, int n)
{
    word carry = 0;
    for (int i = 0; i < n; i++) {
        word sum = a[i] + carry, total = sum + b[i];
        carry = (sum < carry) + (total < b[i]);
        r[i] = total;
    }
    return carry;
}
static NI word sub_fixed(word *r, const word *a, const word *b)
{
    word borrow = 0;
    for (int i = 0; i < WORDS; i++) {
        word difference = a[i] - b[i], total = difference - borrow;
        borrow = (a[i] < b[i]) | (difference < borrow);
        r[i] = total;
    }
    return borrow;
}
static NI word sub_any(word *r, const word *a, const word *b, int n)
{
    word borrow = 0;
    for (int i = 0; i < n; i++) {
        word difference = a[i] - b[i], total = difference - borrow;
        borrow = (a[i] < b[i]) | (difference < borrow);
        r[i] = total;
    }
    return borrow;
}
static NI half add_half(half *r, const half *a, const half *b)
{
    half carry = 0;
    for (int i = 0; i < 3; i++) {
        half sum = a[i] + b[i], total = sum + carry;
        carry = (sum < a[i]) | (total < sum);
        r[i] = total;
    }
    return carry;
}
static NI wide wide_add(wide a, wide b)
{
    return a + b;
}
static NI wide wide_sub(wide a, wide b)
{
    return a - b;
}
static NI wide wide_step(wide a, word b)
{
    return a + b;
}
/* the carry is a number too, and a store and a compare are in between */
static NI word mixed(word *r, word a, word b, word c, word d, word *other)
{
    word low = a + b, carry = low < a;
    r[0] = low;
    if (c > d)
        *other += 1;
    r[1] = c + d + carry;
    return carry * 3 + low;
}
/* a compare of something else right behind the last word */
static NI int wide_is_minus(word a, word b, word c)
{
    __int128 difference = (__int128)a - b;
    return difference == -(__int128)c;
}
static NI int overflows(word a, word b, word *r)
{
    return __builtin_add_overflow(a, b, r) + 2 * __builtin_sub_overflow(a, b, r + 1);
}

/* a borrow is added, and a carry taken away: arm64's flags hold them the other way round */
static NI word borrow_added(word *r, word a, word b, word c, word d)
{
    word low = a - b, borrow = a < b, sum = c + d, total = sum + borrow;
    r[0] = low;
    r[1] = total;
    return (sum < c) | (total < sum);
}
static NI word carry_taken(word *r, word a, word b, word c, word d)
{
    word low = a + b, carry = low < a, difference = c - d, total = difference - carry;
    r[0] = low;
    r[1] = total;
    return (c < d) | (difference < carry);
}

static const word values[] = {0, 1, 2, ~0ul, ~0ul - 1, 1ull << 63, (1ull << 63) - 1, 0xffffffff, 0x100000000, 0x123456789abcdef0};
enum { VALUES = sizeof values / sizeof *values };

int main(void)
{
    int bad = 0;
    word seed = 1;
    for (int round = 0; round < 3000; round++) {
        word a[WORDS], b[WORDS], r[WORDS], want[WORDS];
        for (int i = 0; i < WORDS; i++) {
            seed = seed * 6364136223846793005ul + 1442695040888963407ul;
            a[i] = values[(seed >> 33) % VALUES];
            b[i] = values[(seed >> 45) % VALUES];
        }
        for (int subtracts = 0; subtracts < 2; subtracts++) {
            int c = 0;
            for (int i = 0; i < WORDS; i++)
                c = slow(a[i], b[i], c, subtracts, 64, &want[i]);
            for (int way = 0; way < 2; way++) {
                word got;
                if (subtracts)
                    got = way ? sub_any(r, a, b, WORDS) : sub_fixed(r, a, b);
                else
                    got = way ? add_any(r, a, b, WORDS) : add_fixed(r, a, b);
                bad += got != (word)c;
                for (int i = 0; i < WORDS; i++)
                    bad += r[i] != want[i];
            }
            c = slow(a[0], b[0], 0, subtracts, 64, &want[3]);
            c = slow(a[1], b[1], c, !subtracts, 64, &want[4]);
            word last = subtracts ? borrow_added(r, a[0], b[0], a[1], b[1]) : carry_taken(r, a[0], b[0], a[1], b[1]);
            bad += last != (word)c || r[0] != want[3] || r[1] != want[4];
            wide x = (wide)a[1] << 64 | a[0], y = (wide)b[1] << 64 | b[0];
            wide z = subtracts ? wide_sub(x, y) : wide_add(x, y);
            bad += (word)z != want[0] || (word)(z >> 64) != want[1];
        }
        half ha[3] = {a[0], a[1], a[2]}, hb[3] = {b[0], b[1], b[2]}, hr[3];
        int c = 0;
        half carried = add_half(hr, ha, hb);
        for (int i = 0; i < 3; i++) {
            c = slow(ha[i], hb[i], c, 0, 32, &want[i]);
            bad += hr[i] != want[i];
        }
        bad += carried != (half)c;

        word low, high, less, other = 5, two[2];
        int over = slow(a[0], b[0], 0, 0, 64, &low), under = slow(a[0], b[0], 0, 1, 64, &less);
        wide step = wide_step((wide)a[1] << 64 | a[0], b[0]);
        bad += (word)step != low || (word)(step >> 64) != a[1] + (word)over;
        slow(a[1], b[1], over, 0, 64, &high);
        bad += mixed(two, a[0], b[0], a[1], b[1], &other) != (word)over * 3 + low;
        bad += two[0] != low || two[1] != high || other != 5 + (word)(a[1] > b[1]);
        bad += wide_is_minus(a[0], b[0], b[0]) != (a[0] == 0);
        bad += wide_is_minus(a[0], b[0], less) !=
               (a[0] < b[0] ? less == 1ull << 63 : !less);
        bad += overflows(a[0], b[0], two) != over + 2 * under;
        bad += two[0] != low || two[1] != less;
    }
    printf("%d\n", bad);
    return bad != 0;
}
