/* Objects of which some fields share bytes, are volatile or are cleared in part, while the others
   are ordinary values: optionals, variants, unions in structs, through branches and loops. */
extern "C" int printf(const char *, ...);
#define N [[gnu::noinline]]
struct Payload { double d; float f[2]; int i; bool b; };
struct Optional { union { char none; Payload value; }; bool has; Optional() : none(0), has(false) {} Optional(const Payload &p) : value(p), has(true) {} };
static inline Optional make(int k) { if (k < 0) return {}; if (k % 3 == 1) return {}; return Payload{k * 0.5, {k + 1.f, k + 2.f}, k * 7, k % 2 == 0}; }
N double use(int k) { if (auto o = make(k); o.has) return o.value.d + o.value.f[0] * o.value.f[1] + o.value.i + o.value.b; return -k; }
N Optional chain(int k) { if (auto o = make(k); o.has) return o; if (auto o = make(k + 1); o.has) return o; return {}; }
struct Variant { int tag; union { int i; float f; double d; signed char c[8]; }; long long after; };
N long long variant(int k, int x) { Variant v; v.after = x; v.tag = k & 3; switch (k & 3) { case 0: v.i = x; break; case 1: v.f = x * 1.5f; break; case 2: v.d = x * 2.25; break; default: v.d = 0; v.c[3] = (signed char)x; } if (x > 5) v.after += v.tag; return v.tag == 0 ? v.i + v.after : v.tag == 1 ? (long long)v.f - v.after : v.tag == 2 ? (long long)v.d * v.after : v.c[3] + v.after; }
N int beside_volatile(int n) { struct { volatile int seen; int sum; int last; } s; s.seen = 0; s.sum = 0; s.last = -1; for (int i = 0; i < n; i++) { s.seen = s.seen + i; s.sum += i * i; s.last = i; } return s.sum * 10 + s.last + s.seen; }
N long long cleared(long long a, long long b, int k) { struct { long long x, y; int z[4]; } s = {a, b, {1, 2, 3, 4}}; __builtin_memset((char *)&s + 4, 0, 4); if (k) __builtin_memset(&s.z, 0, sizeof s.z); return s.x + s.y * 3 + s.z[k & 3] + s.z[3]; }
N unsigned long long whole(float a, float b, long long c) { union { float f[2]; unsigned long long u; } p; struct { unsigned long long u; long long c; } r; p.f[0] = a; p.f[1] = b; r.u = p.u; r.c = c; return r.u ^ (unsigned long long)r.c; }
int main()
{
    for (int k = -2; k < 9; k++) {
        const Optional c = chain(k);
        printf("%g %d %g %lld %lld ", use(k), c.has, c.has ? c.value.d + c.value.i : 0.0, variant(k, k * 3), variant(k + 1, 11));
        printf("%d %lld %lld %llx\n", beside_volatile(k), cleared(k * 0x100000001ll, 9, 0), cleared(-k, k, k), whole(k, 1.f / (k + 3), k));
    }
}
