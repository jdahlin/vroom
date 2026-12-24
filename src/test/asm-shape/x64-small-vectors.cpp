/* 8-byte vectors are computed in the low half of an xmm register, and a class
 * of two floats copied into one and back never reaches the frame.
 *
 * Why: Skia's curve and matrix code is skvx::Vec<2, float>, a class of two
 * floats whose operators memcpy it into an 8-byte vector and the result back.
 * Each operator took the lanes apart, and each copy was a store that the next
 * load, of another width, had to wait for: conics ran 100 times slower than
 * clang's.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * MATCH: add: addps\s+%xmm1, %xmm0
 * MATCH: less: cmpps\s+\$1,\s+%xmm1, %xmm0
 * MATCH: words: pmullw\s
 * MATCH: line: mulps\s
 * MATCH: line: addps\s
 * MATCH: joined: unpcklps\s+%xmm1, %xmm0
 * MATCH: zero: x?p?xorp?s?\s
 * MATCH: ones: pcmpeqd\s
 * NO-MATCH: add: movaps|%rsp
 * NO-MATCH: less: %rsp
 * NO-MATCH: words: %rsp
 * NO-MATCH: line: %rsp|%rax|addss|mulss
 * NO-MATCH: joined: %rsp|shufps|movaps
 * NO-MATCH: ones: %r[a-d]x
 *
 * Never: a volatile object is read as it was written.
 * MATCH: volatile_pair: %rsp
 *
 * To do: three floats are 8 and 4 bytes, still lane by lane.
 * MATCH: three: addss\s
 */
typedef float F2 __attribute__((vector_size(8)));
typedef int I2 __attribute__((vector_size(8)));
typedef short S4 __attribute__((vector_size(8)));
typedef int I4 __attribute__((vector_size(16)));
struct Pair {
    float x, y;
    Pair() : x(0), y(0) {}
    Pair(float both) : x(both), y(both) {}
    Pair(float first, float second) : x(first), y(second) {}
};
struct Three {
    float x, y, z;
};
static inline F2 vector(Pair p)
{
    F2 v;
    __builtin_memcpy(&v, &p, sizeof v);
    return v;
}
static inline Pair pair(F2 v)
{
    Pair p;
    __builtin_memcpy(&p, &v, sizeof p);
    return p;
}
static inline Pair operator+(Pair a, Pair b)
{
    return pair(vector(a) + vector(b));
}
static inline Pair operator*(Pair a, Pair b)
{
    return pair(vector(a) * vector(b));
}
static inline Pair load(const float *p)
{
    Pair v;
    __builtin_memcpy(&v, p, sizeof v);
    return v;
}
extern "C" {
F2 add(F2 a, F2 b) { return a + b; }
I2 less(F2 a, F2 b) { return a < b; }
S4 words(S4 a, S4 b) { return a * b; }
Pair line(const float *p, float t) { return load(p) * t + load(p + 2); }
Pair joined(float x, float y) { return Pair(x, y); }
I4 zero() { return I4{} + 0; }
I4 ones() { return ~I4{}; }
double volatile_pair(float x, float y)
{
    volatile Pair p(x, y);
    return *reinterpret_cast<volatile double *>(&p);
}
Three three(Three a, Three b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
}
