/* cxx-run-flags: -std=c++20 */
/* Reductions on lanes other than a plain sum (vir/pass/vectorize.cpp): smallest and largest, bits
   joined, sums wider than their elements, bytes and how far bytes are apart.  At every length around
   the elements of a round, from every alignment, forward and backward, with the extreme values in each
   position, against the same one element at a time. */
extern "C" int printf(const char *, ...);

using u8 = unsigned char;
using u32 = unsigned;
using u64 = unsigned long long;
using i64 = long long;

constexpr int COUNT = 90;
static int numbers[COUNT];
static u32 naturals[COUNT];
static i64 longs[COUNT];
static u8 bytes[COUNT], others[COUNT];
static int wrong;

struct Range {
    const int *a;
    const u32 *b;
    const i64 *w;
    const u8 *p, *q;
    int n;
};

/* KEEP makes a loop scalar: the empty asm is an effect */
#define KEEP asm volatile("")
#define NOTHING (void)0
#define REDUCTION(name, type, start, body)                                     \
    [[gnu::noinline]] static type name##_lanes(const Range &r)                 \
    {                                                                          \
        type s = start;                                                        \
        for (int i = 0; i < r.n; i++) {                                        \
            NOTHING;                                                           \
            body;                                                              \
        }                                                                      \
        return s;                                                              \
    }                                                                          \
    [[gnu::noinline]] static type name##_each(const Range &r)                  \
    {                                                                          \
        type s = start;                                                        \
        for (int i = 0; i < r.n; i++) {                                        \
            KEEP;                                                              \
            body;                                                              \
        }                                                                      \
        return s;                                                              \
    }

REDUCTION(largest, int, -7, s = s < r.a[i] ? r.a[i] : s)
REDUCTION(largest_if, int, -2147483647 - 1, if (r.a[i] > s) s = r.a[i])
REDUCTION(largest_equal, int, 0, s = r.a[i] >= s ? r.a[i] : s)
REDUCTION(smallest, int, 7, s = r.a[i] < s ? r.a[i] : s)
REDUCTION(smallest_equal, int, 2147483647, s = s <= r.a[i] ? s : r.a[i])
REDUCTION(largest_natural, u32, 5, s = s < r.b[i] ? r.b[i] : s)
REDUCTION(smallest_natural, u32, 4000000000u, s = r.b[i] < s ? r.b[i] : s)
REDUCTION(largest_long, i64, -7, s = s < r.w[i] ? r.w[i] : s)
REDUCTION(largest_sum, int, 0, {
    int t = static_cast<int>(static_cast<u32>(r.a[i]) + r.b[i]);
    s = s < t ? t : s;
})
REDUCTION(joined_or, u32, 256, s |= r.b[i])
REDUCTION(joined_and, u32, 0xfffffff0u, s &= r.b[i] | 0x10)
REDUCTION(joined_xor, u32, 99, s ^= r.b[i])
REDUCTION(joined_or_long, i64, 0, s |= r.w[i])
REDUCTION(joined_and_long, i64, -2, s &= r.w[i] | 0x700)
REDUCTION(sum_long, u64, 3, s += static_cast<u64>(r.w[i]))
REDUCTION(wide_signed, i64, 11, s += r.a[i])
REDUCTION(wide_unsigned, u64, 11, s += r.b[i])
REDUCTION(wide_subtracted, i64, 11, s -= r.a[i])
REDUCTION(wide_subtracted_unsigned, u64, 11, s -= r.b[i])
REDUCTION(wide_of_sum, i64, 0,
          s += static_cast<int>(static_cast<u32>(r.a[i]) + r.b[i]))
REDUCTION(byte_sum, u32, 1000, s += r.p[i])
REDUCTION(byte_sum_long, u64, 1ull << 40, s += r.p[i])
REDUCTION(byte_sum_backward, u32, 0, s += r.p[r.n - 1 - i])
REDUCTION(byte_apart, int, 5, {
    int d = r.p[i] - r.q[i];
    s += d < 0 ? -d : d;
})
REDUCTION(byte_apart_abs, int, 5, s += __builtin_abs(r.p[i] - r.q[i]))
REDUCTION(byte_apart_compared, int, 0,
          s += r.p[i] > r.q[i] ? r.p[i] - r.q[i] : r.q[i] - r.p[i])
/* ... from a byte that is the same each round, on either side, and from two */
REDUCTION(byte_from_first, int, 5, s += __builtin_abs(r.p[i] - *r.q))
REDUCTION(byte_first_from, int, 5, s += __builtin_abs(*r.q - r.p[i]))
REDUCTION(byte_from_first_compared, int, 0,
          s += r.p[i] > *r.q ? r.p[i] - *r.q : *r.q - r.p[i])
REDUCTION(byte_first_from_compared, int, 0,
          s += *r.q > r.p[i] ? *r.q - r.p[i] : r.p[i] - *r.q)
REDUCTION(byte_from_own_first, int, 0, s += __builtin_abs(r.p[i] - r.p[0]))
REDUCTION(byte_firsts, int, 0, s += __builtin_abs(*r.p - *r.q))
REDUCTION(byte_same, u32, 0, s += *r.q)
REDUCTION(byte_from_first_twice, int, 0, {
    s += __builtin_abs(r.p[i] - *r.q);
    s += *r.q;
})
/* the other reductions of a value that is the same each round */
REDUCTION(largest_same, int, 0, s = s < *r.a ? *r.a : s)
REDUCTION(largest_sum_first, int, 0, {
    int t = static_cast<int>(static_cast<u32>(r.a[i]) + *r.b);
    s = s < t ? t : s;
})
REDUCTION(joined_xor_same, u32, 1, s ^= *r.b)
REDUCTION(joined_or_first, u32, 1, s |= r.b[i] & *r.b)
REDUCTION(wide_same, i64, 1, s += *r.a)
REDUCTION(wide_of_sum_first, i64, 0,
          s += static_cast<int>(static_cast<u32>(r.a[i]) - *r.b))
REDUCTION(byte_signed, int, 0, s += static_cast<signed char>(r.p[i]))
REDUCTION(byte_squares, int, 0, s += r.p[i] * r.p[i])

/* a largest that something else in the loop reads, and one with its position */
REDUCTION(largest_running, int, 0, {
    static int most;
    if (!i)
        most = 0;
    most = most < r.a[i] ? r.a[i] : most;
    s ^= most;
})
REDUCTION(largest_at, int, 0, if (r.a[i] > r.a[s]) s = i)

/* the bound is as wide as an int, the elements are not (the lanes are the elements') */
struct Longs {
    const i64 *w;
    int n;
    [[gnu::noinline]] u64 sum() const
    {
        u64 s = 0;
        for (int i = 0; i < n; i++)
            s += static_cast<u64>(w[i]);
        return s;
    }
};

#define CHECK(name)                                                            \
    if (name##_lanes(r) != name##_each(r)) {                                   \
        printf(#name ": %d from %d\n", r.n, from);                            \
        wrong++;                                                               \
    }

static void check_all(const Range &r, int from)
{
    CHECK(largest)
    CHECK(largest_if)
    CHECK(largest_equal)
    CHECK(smallest)
    CHECK(smallest_equal)
    CHECK(largest_natural)
    CHECK(smallest_natural)
    CHECK(largest_long)
    CHECK(largest_sum)
    CHECK(joined_or)
    CHECK(joined_and)
    CHECK(joined_xor)
    CHECK(joined_or_long)
    CHECK(joined_and_long)
    CHECK(sum_long)
    CHECK(wide_signed)
    CHECK(wide_unsigned)
    CHECK(wide_subtracted)
    CHECK(wide_subtracted_unsigned)
    CHECK(wide_of_sum)
    CHECK(byte_sum)
    CHECK(byte_sum_long)
    CHECK(byte_sum_backward)
    CHECK(byte_apart)
    CHECK(byte_apart_abs)
    CHECK(byte_apart_compared)
    CHECK(byte_from_first)
    CHECK(byte_first_from)
    CHECK(byte_from_first_compared)
    CHECK(byte_first_from_compared)
    CHECK(byte_from_own_first)
    CHECK(byte_firsts)
    CHECK(byte_same)
    CHECK(byte_from_first_twice)
    CHECK(largest_same)
    CHECK(largest_sum_first)
    CHECK(joined_xor_same)
    CHECK(joined_or_first)
    CHECK(wide_same)
    CHECK(wide_of_sum_first)
    CHECK(byte_signed)
    CHECK(byte_squares)
    CHECK(largest_running)
    CHECK(largest_at)
    if (Longs{r.w, r.n}.sum() != sum_long_each(r) - 3) {
        printf("member: %d from %d\n", r.n, from);
        wrong++;
    }
}

static void check_lengths()
{
    for (int from = 0; from < 5; from++)
        for (int n = 0; n + from <= COUNT; n++)
            check_all({numbers + from, naturals + from, longs + from,
                       bytes + from, others + from, n},
                      from);
}

int main()
{
    u32 state = 12345;
    auto next = [&state] {
        state = state * 1664525u + 1013904223u;
        return state >> 3 ^ state << 13;
    };

    for (int i = 0; i < COUNT; i++) {
        numbers[i] = static_cast<int>(next());
        naturals[i] = next();
        longs[i] = static_cast<i64>(u64{next()} << 32 | next());
        bytes[i] = static_cast<u8>(next() >> 8);
        others[i] = static_cast<u8>(next() >> 8);
    }
    check_lengths();
    /* all as far from 0 as they go, one way and the other */
    for (int i = 0; i < COUNT; i++) {
        numbers[i] = -2147483647 - 1;
        naturals[i] = 0xffffffffu;
        longs[i] = -1;
        bytes[i] = 255, others[i] = 0;
    }
    check_lengths();
    for (int i = 0; i < COUNT; i++) {
        numbers[i] = 2147483647;
        bytes[i] = 0, others[i] = 255;
    }
    check_lengths();
    /* the one that decides, in each place */
    for (int at = 0; at < 70; at++) {
        for (int i = 0; i < COUNT; i++) {
            numbers[i] = 10, naturals[i] = 6, longs[i] = 0;
            bytes[i] = 0, others[i] = 0;
        }
        numbers[at] = 1000 - 2000 * (at & 1);
        naturals[at] = 0x80000000u + static_cast<u32>(at);
        longs[at] = i64{1} << (at % 63);
        bytes[at] = 200, others[69 - at] = 100;
        check_all({numbers, naturals, longs, bytes, others, 70}, 0);
    }
    printf("wrong: %d\n", wrong);
    return wrong != 0;
}
