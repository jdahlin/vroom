#include <array>
#include <optional>
#include <assert.h>
#include "arch/x64/codegen/effects.cpp"
#include "codegen/flow/graph.cpp"
#include "codegen/flow/maskflow.cpp"
namespace codegen
{
using cc::AstSymbolFlagNoreturn;
using cc::Unit;
using cc::Sym;
namespace
{
Record op(int o, int size, int d, int a, int b)
{
    return Record{.opcode = o, .size = size, .registers = {d, a, b, X64RegisterNone}};
}
Record imm(int r)
{
    return op(X64OpMovi, 8, r, X64RegisterNone, X64RegisterNone);
}
Record mov(int d, int a)
{
    return op(X64OpMov, 8, d, a, X64RegisterNone);
}
Record label(uint32_t n)
{
    return Record{.opcode = X64OpLabel, .label = n};
}
Record jump(uint32_t n)
{
    return Record{.opcode = X64OpJmp, .label = n};
}
Record branch(uint32_t n)
{
    return Record{.opcode = X64OpJcc, .label = n};
}
struct Remap {
    uint32_t old, next;
};
std::array<Remap, 1024> remaps;
unsigned nremaps;
/* codegen_debug_rows_remap for the code under test: it records each remap */
void record_remap(CodegenContext *e, uint32_t *cursor, uint32_t old, uint32_t next)
{
    (void)e;
    (void)cursor;
    assert(nremaps < 1024);
    remaps[nremaps].old = old;
    remaps[nremaps++].next = next;
}
} // namespace
} // namespace codegen
#define codegen_debug_rows_remap record_remap
#include "arch/x64/codegen/dead.cpp"
namespace codegen
{
namespace
{
uint32_t optimize(Record *records, uint32_t count, uint32_t budget, bool debug, int interrupt)
{
    WalkState w={.frame_alignment=16};
    X64LoweringContext x={.records=records,.record_count=count,.interrupt=interrupt};
    CodegenContext e={.walk_state=&w,.x64_context=&x};
    if (debug)
        e.debug_rows.push_back({});
    nremaps=0;
    x64_dead_budget(&e,budget);
    e.debug_rows.release();
    return x.record_count;
}
void unchanged(Record *a, uint32_t n, uint32_t budget)
{
    std::array<Record, 300> before = {};
    assert(n<=300);
    memcpy(before.data(),a,n*sizeof(Record));
    assert(optimize(a,n,budget,false,0)==n);
    assert(!memcmp(a,before.data(),n*sizeof(Record)));
}
} // namespace
int test_main()
{
    std::array<Record, 2> dead = {imm(R10),imm(Rax)};
    assert(optimize(dead.data(),2,UINT32_MAX,true,0)==1 && dead[0].registers[0]==Rax);
    assert(nremaps==3 && remaps[0].old==0 && remaps[0].next==0 &&
           remaps[1].old==1 && remaps[1].next==0 &&
           remaps[2].old==UINT32_MAX && remaps[2].next==1);
    /* Budget exhaustion is transactional even after an earlier successful
       analysis reused the same worker buffers. */
    std::array<Record, 3> exhausted = {imm(R10),label(1),imm(Rax)};
    unchanged(exhausted.data(),3,0); unchanged(exhausted.data(),3,1);
    /* Liveness must meet both successors, including a cyclic backedge. */
    std::array<Record, 8> diamond = {imm(R10),branch(1),imm(R10),jump(2),label(1),imm(R10),label(2),mov(Rax,R10)};
    assert(optimize(diamond.data(),8,UINT32_MAX,false,0)==7 && diamond[0].opcode==X64OpJcc);
    std::array<Record, 5> loop = {imm(R10),label(1),op(X64OpAddi,8,R10,R10,X64RegisterNone),branch(1),mov(Rax,R10)};
    unchanged(loop.data(),5,UINT32_MAX);
    /* Return registers and implicit printer epilogue inputs remain live. */
    const std::array<int, 11> exits={Rax,Rdx,Xmm0,Xmm0+1,Rsp,Rbp,R12,Rbx,R13,R14,R15};
    for(int exit : exits) {
        std::array<Record, 2> a = {imm(exit),label(1)};
        unchanged(a.data(),2,UINT32_MAX);
    }
    /* A partial write reads the old high bits; a full overwrite can kill it. */
    std::array<Record, 3> partial = {imm(R10),op(X64OpMov,1,R10,Rcx,X64RegisterNone),mov(Rax,R10)};
    unchanged(partial.data(),3,UINT32_MAX);
    std::array<Record, 3> full = {imm(R10),op(X64OpMov,4,R10,Rcx,X64RegisterNone),mov(Rax,R10)};
    assert(optimize(full.data(),3,UINT32_MAX,false,0)==2 && full[0].size==4);
    std::array<Record, 4> flags = {op(X64OpAddi,8,R10,Rdi,X64RegisterNone),branch(1),label(1),imm(Rax)};
    unchanged(flags.data(),4,UINT32_MAX);
    /* Carry is an input to ADC, even if another ordinary result is dead. */
    std::array<Record, 3> carry = {op(X64OpAddi,8,R10,Rdi,X64RegisterNone),op(X64OpAdc,8,Rax,Rax,Rcx),label(1)};
    unchanged(carry.data(),3,UINT32_MAX);
    std::array<Record, 3> callargs = {imm(Rdi),op(X64OpCall,8,X64RegisterNone,X64RegisterNone,X64RegisterNone),imm(Rax)};
    unchanged(callargs.data(),3,UINT32_MAX);
    const std::array<int, 6> observable={X64OpLd,X64OpIdiv,X64OpFsqrt,X64OpXadd,X64OpX87,X64OpBarrier};
    for(int k : observable) {
        std::array<Record, 2> a = {op(k,8,R10,Rdi,Rcx),imm(Rax)};
        unchanged(a.data(),2,UINT32_MAX);
    }
    /* Extra entries, indirect edges, missing/duplicate labels and unknown
       opcodes invalidate the whole function, not just an isolated block. */
    const std::array<int, 6> opaque={X64OpRaw,X64OpNamed,X64OpJmpr,X64OpLeal,X64OpCount,255};
    for(int k : opaque) {
        std::array<Record, 3> a = {imm(R10),op(k,8,X64RegisterNone,X64RegisterNone,X64RegisterNone),imm(Rax)};
        unchanged(a.data(),3,UINT32_MAX);
    }
    std::array<Record, 3> missing = {imm(R10),jump(91),imm(Rax)};
    unchanged(missing.data(),3,UINT32_MAX);
    std::array<Record, 4> duplicate = {imm(R10),label(1),label(1),imm(Rax)};
    unchanged(duplicate.data(),4,UINT32_MAX);
    std::array<Record, 258> many = {}; many[0]=imm(R10);
    for(unsigned k=1;k<258;k++) many[k]=label(k);
    unchanged(many.data(),258,UINT32_MAX);
    std::array<Record, 2> intr={imm(R10),imm(Rax)}, before = {};
    memcpy(before.data(),intr.data(),sizeof intr);
    assert(optimize(intr.data(),2,UINT32_MAX,false,1)==2 && !memcmp(intr.data(),before.data(),sizeof intr));
    /* Ordinary functions without a lowering candidate must not allocate a
       graph. The explicit candidate enables the same real deletion. */
    em_flow_live_free(&x64_dead_work.live);
    em_flow_graph_free(&x64_dead_work.graph);
    std::array<Record, 2> gated = {imm(R10),imm(Rax)};
    WalkState w={.frame_alignment=16}; X64LoweringContext x={.records=gated.data(),.record_count=2};
    CodegenContext e={.walk_state=&w,.x64_context=&x};
    x64_dead(&e);
    assert(x.record_count==2 && x64_dead_work.graph.storage.empty() && x64_dead_work.live.in.empty());
    e.discarded_scalar=true;
    x64_dead(&e);
    assert(x.record_count==1 && gated[0].registers[0]==Rax);
    /* An explicit noreturn convention cannot use the ordinary exit seed. */
    std::array<Record, 2> nonreturn = {imm(R10),imm(Rax)};
    std::array<Sym, 2> syms={{{.name=0},{.flags=AstSymbolFlagNoreturn}}}; Unit c={}; c.syms=syms.data();
    w.function_symbol=1; e.compile_context=&c; x.records=nonreturn.data(); x.record_count=2;
    x64_dead(&e);
    assert(x.record_count==2 && nonreturn[0].registers[0]==R10);
    em_flow_live_free(&x64_dead_work.live);
    em_flow_graph_free(&x64_dead_work.graph);
    return 0;
}
} // namespace codegen

int main() { return codegen::test_main(); }
