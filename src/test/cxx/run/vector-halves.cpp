/* cxx-run-requires: cpu=x86_64, os!=windows, feature=avx512bw */
/* cxx-run-flags: -mavx512f -mavx512bw -mavx512vl -mavx512dq */
/* Vectors of 64 and 32 bytes that a class of their halves holds: joined, split, exchanged and read
   in parts, in registers (VIR's vjoin and vhalf) as through memory. */
typedef float F16 __attribute__((vector_size(64)));
typedef float F8 __attribute__((vector_size(32)));
typedef float F4 __attribute__((vector_size(16)));
extern "C" int printf(const char *, ...);

struct Halves {
    F8 low, high;
};
struct Quarters {
    F4 part[4];
};

template <class To, class From> static inline void copy(To &to, const From &from)
{
    static_assert(sizeof(To) == sizeof(From));
    __builtin_memcpy(&to, &from, sizeof to);
}
static inline F16 join(F8 low, F8 high)
{
    Halves h;
    h.low = low;
    h.high = high;
    F16 v;
    copy(v, h);
    return v;
}

__attribute__((noinline)) F16 joined(F8 a, F8 b) { return join(a, b) * 2.0f; }
__attribute__((noinline)) F8 joined8(F4 a, F4 b)
{
    struct {
        F4 low, high;
    } both;
    both.low = a;
    both.high = b;
    F8 v;
    copy(v, both);
    return v * 2.0f;
}
__attribute__((noinline)) F8 low(F16 v)
{
    Halves h;
    copy(h, v + 1.0f);
    return h.low;
}
__attribute__((noinline)) F8 high(F16 v)
{
    Halves h;
    copy(h, v + 1.0f);
    return h.high;
}
__attribute__((noinline)) F16 exchanged(F16 v)
{
    Halves h;
    copy(h, v * 3.0f);
    return join(h.high, h.low);
}
__attribute__((noinline)) F16 same(F16 v)
{
    Halves h;
    copy(h, v * 3.0f);
    return join(h.low, h.high);
}
__attribute__((noinline)) F16 turned(F16 v)
{
    Quarters q, r;
    copy(q, v + 0.5f);
    for (int i = 0; i < 4; i++)
        r.part[(i + 1) % 4] = q.part[i];
    F16 to;
    copy(to, r);
    return to;
}
__attribute__((noinline)) F4 quarter(F16 v)
{
    Quarters q;
    copy(q, v - 1.0f);
    return q.part[2];
}
__attribute__((noinline)) float one(F8 v)
{
    v = v * 2.0f;
    float lanes[8];
    __builtin_memcpy(lanes, &v, sizeof v);
    return lanes[6] - lanes[1];
}
/* more values than zmm0-zmm15 hold, so that some live in zmm16 and up */
__attribute__((noinline)) F16 many(const F16 *p)
{
    F16 v[12];
    for (int i = 0; i < 12; i++)
        v[i] = p[i % 2] + (float)i;
    F16 sum = v[0];
    for (int i = 0; i < 11; i++) {
        Halves a, b;
        copy(a, v[i] * v[i + 1]);
        copy(b, v[11 - i]);
        sum = sum + join(b.high, a.low) + join(a.high, b.low);
    }
    return sum;
}
template <class V> static void print(const char *name, const V &v)
{
    float lanes[sizeof(V) / 4];
    __builtin_memcpy(lanes, &v, sizeof v);
    printf("%s", name);
    for (float lane : lanes)
        printf(" %g", lane);
    printf("\n");
}

int main()
{
    F8 a, b;
    F16 all[2];
    float n[32];
    for (int i = 0; i < 32; i++)
        n[i] = (float)(i * i - 7);
    __builtin_memcpy(&a, n, sizeof a);
    __builtin_memcpy(&b, n + 8, sizeof b);
    __builtin_memcpy(all, n, sizeof all);
    Quarters q;
    copy(q, join(a, b));
    print("joined", joined(a, b));
    print("joined8", joined8(q.part[1], q.part[2]));
    print("low", low(all[1]));
    print("high", high(all[1]));
    print("exchanged", exchanged(all[0]));
    print("same", same(all[0]));
    print("turned", turned(all[0]));
    print("quarter", quarter(all[0]));
    print("many", many(all));
    printf("one %g\n", one(a));
}
