/* A vector put together of floats: one load and a shuffle of floats side by side in memory
 * (vir/pass/lane-moves.cpp), two unpcklps and a movlhps of any four, and an SSE2 insert into one
 * lane in place.
 *
 * Why: each float was stored and the vector loaded, which waits for all the stores
 * (SkMatrix::mapRectScaleTranslate, ten times clang's cycles), or took four instructions a lane.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * MATCH: swapped: movups\s+\(%rdi\), %xmm0
 * MATCH: swapped: pshufd\s+\$78,
 * NO-MATCH: swapped: movss|\(%rsp\)
 * MATCH: beside: movups\s+4\(%rdi\), %xmm0
 * NO-MATCH: beside: movss|pshufd|\(%rsp\)
 * Never: a store that may write them in between; three of the four.
 * MATCH: written: movss
 * NO-MATCH: written: movups\s+\(%rdi\)
 * MATCH: three: movss
 * NO-MATCH: three: movups
 * MATCH: four: unpcklps
 * MATCH: four: unpcklpd
 * NO-MATCH: four: xmm14|xmm15|shufp|pshufd|\(%rsp\)
 * MATCH: insert: pshufd\s+\$198, %xmm0, %xmm0
 * NO-MATCH: insert: xmm14|xmm15
 * MATCH: members: pshufd
 * NO-MATCH: members: shufpd|\(%rsp\)
 */
typedef float V __attribute__((vector_size(16)));
struct alignas(16) F4 { float v[4]; };
struct P { float x, y; };
extern "C" {
V swapped(const float *p)
{
    F4 t{{p[2], p[3], p[0], p[1]}};
    V v;
    __builtin_memcpy(&v, &t, sizeof v);
    return v;
}
V beside(const float *p) { return V{p[1], p[2], p[3], p[4]}; }
V written(float *p, float *q)
{
    float a = p[0], b = p[1];
    *q = 1;
    return V{a, b, p[2], p[3]};
}
V three(const float *p) { return V{p[0], p[1], p[2], p[2]}; }
V four(float a, float b, float c, float d) { return V{a, b, c, d}; }
V insert(V v, float a) { v[2] = a; return v; }
float members(P p) { return p.x + p.y; }
}
