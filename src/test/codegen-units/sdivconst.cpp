#define VCC_UNITY
#include <array>
#include <assert.h>
#include "codegen/opt/sdivconst.cpp"
#include "arch/x64/codegen/x64-internal.h"
#include "codegen/walk/division-signed-constant.h"
#include "arch/a64/codegen/sdivconst.cpp"
namespace codegen
{
namespace
{
uint64_t seed=UINT64_C(0x987654321abcdeff);
uint64_t random64() { seed^=seed<<13;seed^=seed>>7;seed^=seed<<17;return seed; }
int64_t apply(int64_t n, const EmSdivconstRecipe *r)
{
    int64_t q=0;
    if (r->bits==32) {
        q=(static_cast<int64_t>(static_cast<int32_t>(n)) * static_cast<int32_t>(r->magic))>>32;
        if (r->add) q=static_cast<int32_t>(static_cast<uint32_t>(q)+static_cast<uint32_t>(n));
        q >>= r->shift;
        q += static_cast<uint32_t>(q)>>31;
    } else {
        q=static_cast<int64_t>((static_cast<__int128>(n)*r->magic)>>64);
        if (r->add) q=static_cast<int64_t>(static_cast<uint64_t>(q)+static_cast<uint64_t>(n));
        q >>= r->shift;
        q += static_cast<uint64_t>(q)>>63;
    }
    return q;
}
void check(int64_t n, int64_t d, const EmSdivconstRecipe *r)
{
    int64_t q=apply(n,r);
    int64_t signedq=q;
    if (r->negative)
        signedq=-q;
    assert(signedq==n/d);
    assert(static_cast<__int128>(n)-static_cast<__int128>(q)*r->divisor==n%d);
}
void divisor(int64_t d, unsigned bits)
{
    EmSdivconstRecipe r = {}, rem = {};
    auto mag=static_cast<uint64_t>(d);
    if (d<0)
        mag=static_cast<uint64_t>(-static_cast<__int128>(d));
    bool accepted=false;
    if (bits==32)
        accepted=em_sdivconst32(static_cast<int32_t>(d),false,&r);
    else
        accepted=em_sdivconst64(d,false,&r);
    assert(accepted==(mag!=0 && (mag&(mag-1))!=0));
    if (!accepted) return;
    assert(r.bits==bits && r.divisor==mag && r.negative==(d<0) && !r.remainder);
    if (bits==32)
        assert(em_sdivconst32(static_cast<int32_t>(d),true,&rem));
    else
        assert(em_sdivconst64(d,true,&rem));
    assert(rem.remainder && rem.magic==r.magic && rem.shift==r.shift && rem.add==r.add);
    int64_t minimum=INT64_MIN;
    int64_t maximum=INT64_MAX;
    if (bits==32) {
        minimum=INT32_MIN;
        maximum=INT32_MAX;
    }
    const std::array<int64_t, 9> edge={minimum,minimum+1,maximum,maximum-1,0,1,-1,d,-d};
    for (int64_t j : edge) check(j,d,&r);
    for (unsigned j=0;j<64;j++) {
        auto n=static_cast<int64_t>(random64());
        if (bits==32)
            n=static_cast<int32_t>(random64());
        check(n,d,&r);
        int64_t multiple=(n/d)*d;
        check(multiple,d,&r);
        if (multiple>minimum) check(multiple-1,d,&r);
        if (multiple<maximum) check(multiple+1,d,&r);
    }
}
/* the walker's register budget as a target reports it: the free ones of
 * an eight-register pool (x86-64's direct emitter, now deleted, had this
 * pool; the check is the walker's, so any target's count will do) */
struct PoolTarget {
    static int op_nfree(CodegenContext *e)
    {
        const std::array<int, 8> regs={Rax,Rcx,Rdx,Rsi,Rdi,R8,R9,R10};
        int n=0;
        for (int reg : regs) n += !(e->x64_context->temporaries_in_use & (1u<<reg));
        return n;
    }
};
void pressure()
{
    CodegenUnit emit={.compile_context=nullptr}; X64LoweringContext x={.records=nullptr}; CodegenContext e={.unit=&emit,.x64_context=&x};
    const std::array<int, 8> regs={Rax,Rcx,Rdx,Rsi,Rdi,R8,R9,R10};
    for (unsigned count=0;count<=8;count++) {
        x.temporaries_in_use=0;
        for (unsigned j=0;j<8-count;j++) x.temporaries_in_use|=1u<<regs[j];
        e.temporaries_in_use=(1u<<(CODEGEN_TEMPORARY_COUNT-count))-1;
        for (unsigned materialize=0;materialize<2;materialize++)
        for (unsigned add=0;add<2;add++) for (unsigned rem=0;rem<2;rem++) {
            EmSdivconstRecipe r={.add=add,.remainder=rem};
            CodegenValue a={.kind=CodegenValueRegister};
            if (materialize)
                a.kind=CodegenValueAddress;
            unsigned needed=materialize+1+(add||rem);
            assert(walker_divide_signed_constant_check<PoolTarget>(&e,a,&r)==(count>=needed));
            assert(a64_sdivconst_ok(&e,a,&r)==(count>=needed));
        }
    }
}
} // namespace
int test_main()
{
    pressure();
    for (unsigned bits=32;bits<=64;bits+=32) {
        divisor(0,bits);divisor(1,bits);divisor(-1,bits);
        for (int64_t d=2;d<=65;d++) { divisor(d,bits);divisor(-d,bits); }
        for (unsigned shift=1;shift<bits-1;shift++) {
            int64_t d=INT64_C(1)<<shift;
            for (int delta=-1;delta<=1;delta++) {
                divisor(d+delta,bits);divisor(-(d+delta),bits);
            }
        }
        if (bits==32) {
            divisor(INT32_MIN,bits);
            divisor(INT32_MAX,bits);
        } else {
            divisor(INT64_MIN,bits);
            divisor(INT64_MAX,bits);
        }
        for (unsigned j=0;j<1024;j++) {
            if (bits==32)
                divisor(static_cast<int32_t>(random64()),bits);
            else
                divisor(static_cast<int64_t>(random64()),bits);
        }
    }
    EmSdivconstRecipe r = {};
    assert(em_sdivconst32(3,false,&r) && r.magic==INT32_C(0x55555556) && r.shift==0 && !r.add);
    assert(em_sdivconst32(6,false,&r) && r.magic==INT32_C(0x55555556) && r.shift==1 && !r.add);
    assert(em_sdivconst64(3,false,&r) && r.magic==INT64_C(0x5555555555555556) && r.shift==0 && !r.add);
    assert(em_sdivconst64(6,false,&r) && r.magic==INT64_C(0x5555555555555556) && r.shift==1 && !r.add);
    assert(em_sdivconst64(9,false,&r) && r.magic==INT64_C(0x71c71c71c71c71c8) && r.shift==2 && !r.add);
    assert(em_sdivconst32(7,false,&r) && r.magic==-INT32_C(1840700269) && r.shift==2 && r.add);
    assert(em_sdivconst64(7,false,&r) && r.magic==INT64_C(0x4924924924924925) && r.shift==1 && !r.add);
    return 0;
}
} // namespace codegen

int main() { return codegen::test_main(); }
