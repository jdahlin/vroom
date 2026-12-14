#define VCC_UNITY
#include <assert.h>
#include "codegen/opt/udivconst.cpp"
#include "arch/x64/codegen/x64-internal.h"
#include "codegen/walk/division-unsigned-constant.h"
#include "arch/a64/codegen/udivconst.cpp"
VPRIV int x64_nfree(CodegenContext *e) { return 8 - __builtin_popcount(e->x64_context->temporaries_in_use & X64_TEMPORARIES); }
/* The typed wrapper is unused in this arithmetic-only contract. */
VPRIV __int128 em_trunc_to(cc::Context *c, __int128 v, cc::AstQualifiedType t) { (void)c; (void)t; return v; }
VPRIV void slot_tag(CodegenContext *e, A64Record *i, int64_t off, int64_t len)
{ (void)e; (void)i; (void)off; (void)len; }

static uint32_t apply(uint32_t n, const EmUdivconstRecipe *r)
{
    if (r->compare) return n >= r->divisor;
    auto q = static_cast<uint32_t>((static_cast<uint64_t>(n) * r->magic) >> 32);
    if (r->add) q += (n - q) >> 1;
    return q >> r->shift;
}
static uint32_t seed = 0x13579bdf;
static uint32_t random32() { seed ^= seed<<13; seed ^= seed>>17; seed ^= seed<<5; return seed; }
static void check(uint32_t n, uint32_t d, const EmUdivconstRecipe *r)
{
    uint32_t q = apply(n,r);
    assert(q == n/d);
    assert(n-q*d == n%d);
}
static void divisor(uint32_t d, bool exhaustive)
{
    EmUdivconstRecipe r;
    bool accepted = em_udivconst32(d,false,&r);
    assert(accepted == (d != 0 && (d & (d-1)) != 0));
    if (!accepted) return;
    assert(r.divisor==d && !r.remainder);
    EmUdivconstRecipe rem;
    assert(em_udivconst32(d,true,&rem) && rem.remainder);
    assert(rem.magic==r.magic && rem.shift==r.shift && rem.add==r.add && rem.compare==r.compare);
    const uint32_t edge[] = {0,1,2,d-1,d,d+1,0x7fffffff,0x80000000,0xfffffffe,0xffffffff};
    for (unsigned int i : edge) check(i,d,&r);
    for (unsigned i=0;i<64;i++) {
        uint32_t n=random32(); check(n,d,&r);
        uint32_t q=n/d;
        uint32_t multiple=q*d;
        check(multiple,d,&r);
        if (multiple) check(multiple-1,d,&r);
        if (multiple!=UINT32_MAX) check(multiple+1,d,&r);
    }
    if (exhaustive) for (uint32_t n=0;n<65536;n++) check(n,d,&r);
}
static uint64_t random64() { return (static_cast<uint64_t>(random32())<<32) | random32(); }
static void check64(uint64_t n, uint64_t d, const EmUdivconstRecipe *r)
{
    uint64_t q;
    if (r->compare) q=n>=d;
    else {
        q=static_cast<uint64_t>((static_cast<unsigned __int128>(n)*r->magic)>>64);
        if (r->add) q += (n-q)>>1;
        q >>= r->shift;
    }
    assert(q==n/d);
    assert(n-q*d==n%d);
}
static void divisor64(uint64_t d)
{
    EmUdivconstRecipe r,rem;
    bool accepted=em_udivconst64(d,false,&r);
    assert(accepted==(d!=0 && (d&(d-1))!=0));
    if (!accepted) return;
    assert(r.bits==64 && r.divisor==d && !r.remainder);
    assert(em_udivconst64(d,true,&rem) && rem.remainder);
    assert(rem.magic==r.magic && rem.shift==r.shift && rem.add==r.add && rem.compare==r.compare);
    uint64_t edge[]={0,1,2,d-1,d,d+1,INT64_MAX,UINT64_C(1)<<63,UINT64_MAX-1,UINT64_MAX};
    for (unsigned long i : edge) check64(i,d,&r);
    for (unsigned i=0;i<64;i++) {
        uint64_t n=random64();check64(n,d,&r);
        uint64_t multiple=(n/d)*d;
        check64(multiple,d,&r);
        if (multiple) check64(multiple-1,d,&r);
        if (multiple!=UINT64_MAX) check64(multiple+1,d,&r);
    }
}
/* the walker's register budget as a target reports it: the free ones of
 * an eight-register pool (x86-64's direct emitter, now deleted, had this
 * pool; the check is the walker's, so any target's count will do) */
struct pool_target {
    static int op_nfree(CodegenContext *e)
    {
        const int regs[]={Rax,Rcx,Rdx,Rsi,Rdi,R8,R9,R10};
        int n=0;
        for (int reg : regs) n += !(e->x64_context->temporaries_in_use & (1u<<reg));
        return n;
    }
};
static void pressure()
{
    CodegenUnit emit={.compile_context=nullptr};
    X64LoweringContext x={.records=nullptr};
    CodegenContext e={.unit=&emit,.x64_context=&x};
    const int regs[]={Rax,Rcx,Rdx,Rsi,Rdi,R8,R9,R10};
    for (unsigned count=0;count<=8;count++) {
        x.temporaries_in_use=0;
        for (unsigned j=0;j<8-count;j++) x.temporaries_in_use |= 1u<<regs[j];
        e.temporaries_in_use=(1u<<(CODEGEN_TEMPORARY_COUNT-count))-1;
        for (unsigned materialize=0;materialize<2;materialize++) {
            CodegenValue a={.kind=materialize ? CodegenValueAddress : CodegenValueRegister};
            for (unsigned add=0;add<2;add++) for (unsigned rem=0;rem<2;rem++) {
                EmUdivconstRecipe r={.add=add,.remainder=rem};
                /* Independently model the peak: optional input materialization,
                 * a saved numerator when needed, and the large multiplier. */
                unsigned peak=materialize + (add || rem) + 1;
                assert(walker_divide_unsigned_constant_check<pool_target>(&e,a,&r) == (count>=peak));
                assert(a64_udivconst_ok(&e,a,&r) == (count>=peak));
            }
        }
    }
    e.temporaries_in_use=0; e.temporaries_reserved=((1u<<CODEGEN_TEMPORARY_COUNT)-1) ^ 3u;
    EmUdivconstRecipe corrected={.add=true};
    assert(a64_udivconst_ok(&e,(CodegenValue){.kind=CodegenValueRegister},&corrected));
    assert(!a64_udivconst_ok(&e,(CodegenValue){.kind=CodegenValueAddress},&corrected));
}
int main()
{
    pressure();
    divisor(0,false); divisor(1,false);
    for (uint32_t d=2;d<=65;d++) divisor(d,true);
    for (unsigned shift=1;shift<32;shift++) {
        uint32_t n=UINT32_C(1)<<shift;
        divisor(n-1,false); divisor(n,false); divisor(n+1,false);
    }
    for (unsigned i=0;i<4096;i++) divisor(random32(),false);
    divisor(UINT32_MAX,false); divisor(UINT32_MAX-1,false);
    divisor64(0); divisor64(1);
    for (uint64_t d=2;d<=65;d++) divisor64(d);
    for (unsigned shift=1;shift<64;shift++) {
        uint64_t d=UINT64_C(1)<<shift;
        divisor64(d-1);divisor64(d);divisor64(d+1);
    }
    for (unsigned i=0;i<4096;i++) divisor64(random64());
    /* Full-width uniform samples mostly exercise very large divisors. Add
     * independent samples at each width to vary reciprocal/postshift classes. */
    for (unsigned bits=2;bits<64;bits++) for (unsigned i=0;i<32;i++) {
        uint64_t d=(random64() & ((UINT64_C(1)<<bits)-1)) | (UINT64_C(1)<<(bits-1));
        divisor64(d);
    }
    divisor64(UINT64_MAX);divisor64(UINT64_MAX-1);
    EmUdivconstRecipe r;
    assert(em_udivconst64(3,false,&r) && r.magic==UINT64_C(0xaaaaaaaaaaaaaaab) && r.shift==1 && !r.add);
    assert(em_udivconst64(7,false,&r) && r.magic==UINT64_C(0x2492492492492493) && r.shift==2 && r.add);
    assert(em_udivconst64(10,false,&r) && r.magic==UINT64_C(0xcccccccccccccccd) && r.shift==3 && !r.add);
    assert(em_udivconst32(3,false,&r) && r.magic==UINT32_C(0xaaaaaaab) && r.shift==1 && !r.add);
    assert(em_udivconst32(7,false,&r) && r.magic==UINT32_C(0x24924925) && r.shift==2 && r.add);
    assert(em_udivconst32(10,false,&r) && r.magic==UINT32_C(0xcccccccd) && r.shift==3 && !r.add);
    return 0;
}
