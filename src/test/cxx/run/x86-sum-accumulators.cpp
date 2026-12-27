/* cxx-run-requires: cpu=x86_64 */
/* cxx-run-flags: -std=c++20 -mtune=znver5 */
/* Integer sums spread over four registers (arch/x64/tuning.h), at every length around the four
   vectors of a round and from every alignment: the elements the vector loop leaves, sums that start
   from a value, wrap, subtract, count, share the loop with a second sum, a float sum (which stays in
   order) or a store. */
extern "C" int printf(const char *, ...);

constexpr long COUNT = 80;
static int left[COUNT], right[COUNT], stored[COUNT];
static float reals[COUNT];

struct Sums {
    unsigned plain, from_start, difference, product, first, second, mixed,
        beside_store;
    int counted;
    float ordered;

    bool operator==(const Sums &) const = default;
};

[[gnu::noinline]] static Sums on_lanes(const int *a, const int *b,
                                       const float *f, int *__restrict out,
                                       long n, unsigned start)
{
    unsigned plain = 0, from_start = start, difference = 0, product = 0,
             first = 0, second = 0, mixed = 0, beside_store = 0;
    int counted = 0;
    float ordered = 0;

    for (long i = 0; i < n; i++)
        plain += static_cast<unsigned>(a[i]);
    for (long i = 0; i < n; i++)
        from_start += static_cast<unsigned>(a[i]);
    for (long i = 0; i < n; i++)
        difference -= static_cast<unsigned>(a[i]);
    for (long i = 0; i < n; i++)
        product += static_cast<unsigned>(a[i]) * static_cast<unsigned>(b[i]);
    for (long i = 0; i < n; i++) {
        first += static_cast<unsigned>(a[i]);
        second += static_cast<unsigned>(b[i]);
    }
    for (long i = 0; i < n; i++)
        counted += a[i] < b[i];
    for (long i = 0; i < n; i++) {
        mixed += static_cast<unsigned>(a[i]);
        ordered += f[i];
    }
    for (long i = 0; i < n; i++) {
        beside_store += static_cast<unsigned>(a[i]);
        out[i] = b[i];
    }
    return {.plain = plain,
            .from_start = from_start,
            .difference = difference,
            .product = product,
            .first = first,
            .second = second,
            .mixed = mixed,
            .beside_store = beside_store,
            .counted = counted,
            .ordered = ordered};
}

/* the same, one element at a time: the empty asm keeps the loop off lanes */
[[gnu::noinline]] static Sums one_by_one(const int *a, const int *b,
                                         const float *f, long n, unsigned start)
{
    Sums s = {.from_start = start};

    for (long i = 0; i < n; i++) {
        const auto x = static_cast<unsigned>(a[i]);
        const auto y = static_cast<unsigned>(b[i]);

        asm volatile("");
        s.plain += x;
        s.from_start += x;
        s.difference -= x;
        s.product += x * y;
        s.first += x;
        s.second += y;
        s.mixed += x;
        s.beside_store += x;
        s.counted += a[i] < b[i];
        s.ordered += f[i];
    }
    return s;
}

int main()
{
    unsigned state = 12345;
    int wrong = 0;

    for (long i = 0; i < COUNT; i++) {
        state = state * 1664525u + 1013904223u;
        left[i] = static_cast<int>(state);
        state = state * 1664525u + 1013904223u;
        right[i] = static_cast<int>(state);
        reals[i] = static_cast<float>(state >> 8) * 0.37f;
    }
    for (long from = 0; from < 5; from++)
        for (long n = 0; n + from <= COUNT; n++) {
            const Sums got = on_lanes(left + from, right + from, reals + from,
                                      stored, n, 77u);
            const Sums want =
                one_by_one(left + from, right + from, reals + from, n, 77u);

            if (got != want) {
                printf("%ld ints from %ld\n", n, from);
                wrong++;
            }
        }
    printf("wrong: %d\n", wrong);
    return wrong != 0;
}
