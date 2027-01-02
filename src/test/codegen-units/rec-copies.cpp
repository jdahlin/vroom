#include <array>
#include <assert.h>
#include "arch/x64/codegen/effects.cpp"
#include "codegen/rec/copies.cpp"
#include "arch/x64/codegen/copies.cpp"
namespace codegen
{
namespace
{
Record op(int opcode, int size, int d, int a, int b)
{
    return Record{.opcode = opcode, .size = size, .registers = {d, a, b, X64RegisterNone}};
}
Record cp(int d, int s)
{
    return op(X64OpMov, 8, d, s, X64RegisterNone);
}
Record imm(int d)
{
    return op(X64OpMovi, 8, d, X64RegisterNone, X64RegisterNone);
}
Record store(int s)
{
    return op(X64OpSt, 8, X64RegisterNone, Rdi, s);
}
uint32_t optimize(Record *in, uint32_t count)
{
    FunctionState wk = { .frame_alignment=16 };
    X64LoweringContext x = { .records=in, .record_count=count };
    CodegenContext e = { .function_state=&wk, .x64_context=&x };
    unsigned n = 0;
    for (unsigned k = 0; k < count; k++) {
        if (in[k].opcode == X64OpMov && x64_copy_forward_at(&e, k)) continue;
        in[n++] = in[k];
    }
    return n;
}
} // namespace
int test_main()
{
    /* A callee-saved variable's temporary is unnecessary for a store, if
     * that temporary is overwritten within the same straight-line block.
     */
    std::array<Record, 3> positive = { cp(Rax,Rbx), store(Rax), imm(Rax) };
    assert(optimize(positive.data(),3)==2);
    assert(positive[0].opcode==X64OpSt && positive[0].registers[2]==Rbx);
    /* Both explicit reads are rewritten, not only the first occurrence. */
    std::array<Record, 3> both = { cp(Rax,R13), op(X64OpCmp,8,X64RegisterNone,Rax,Rax), imm(Rax) };
    assert(optimize(both.data(),3)==2 && both[0].registers[1]==R13 && both[0].registers[2]==R13);
    /* Base and data fields of a store can independently consume a copy. */
    std::array<Record, 3> address = { cp(Rax,Rbx), op(X64OpSt,8,X64RegisterNone,Rax,Rdx), imm(Rax) };
    assert(optimize(address.data(),3)==2 && address[0].registers[1]==Rbx);

    /* No inter-block liveness assumption: the last use can still be outside
     * this block, so a copy without an in-block overwrite must remain.
     */
    std::array<Record, 2> liveout = { cp(Rax,Rbx), store(Rax) };
    assert(optimize(liveout.data(),2)==2);
    std::array<Record, 4> changed = { cp(Rax,Rbx), imm(Rbx), store(Rax), imm(Rax) };
    assert(optimize(changed.data(),4)==4 && changed[2].registers[2]==Rax);
    std::array<Record, 3> tied = { cp(Rax,Rbx), op(X64OpAdd,8,Rax,Rax,Rcx), imm(Rax) };
    assert(optimize(tied.data(),3)==3 && tied[1].registers[1]==Rax);
    std::array<Record, 3> shift = { cp(Rcx,Rbx), op(X64OpShl,8,Rax,Rax,Rcx), imm(Rcx) };
    assert(optimize(shift.data(),3)==3);
    std::array<Record, 4> partial = { cp(Rax,Rbx), op(X64OpMov,1,Rax,Rcx,X64RegisterNone), store(Rax), imm(Rax) };
    assert(optimize(partial.data(),4)==4 && partial[2].registers[2]==Rax);
    std::array<Record, 3> narrow = { op(X64OpMov,4,Rax,Rbx,X64RegisterNone), store(Rax), imm(Rax) };
    assert(optimize(narrow.data(),3)==3);
    std::array<Record, 3> persistent = { cp(Rbx,Rax), store(Rbx), imm(Rbx) };
    assert(optimize(persistent.data(),3)==3);
    std::array<Record, 3> xmm = { cp(Xmm8,Xmm0), op(X64OpSt,8,X64RegisterNone,Rdi,Xmm8), imm(Xmm8) };
    assert(optimize(xmm.data(),3)==3);
    const std::array<int, 8> boundaries={X64OpLabel,X64OpNamed,X64OpRaw,X64OpBarrier,X64OpCall,X64OpJcc,X64OpJmp,X64OpJmpr};
    for (int boundarie : boundaries) {
        std::array<Record, 4> a = {cp(Rax,Rbx),op(boundarie,8,X64RegisterNone,X64RegisterNone,X64RegisterNone),store(Rax),imm(Rax)};
        assert(optimize(a.data(),4)==4 && a[2].registers[2]==Rax);
    }
    const std::array<int, 4> fixed={Rsp,Rbp,R11,R12};
    for (int k : fixed) {
        std::array<Record, 3> a = {cp(Rax,k),store(Rax),imm(Rax)};
        assert(optimize(a.data(),3)==3);
    }
    /* Failed scans are transactional, including bounded rewrite storage. */
    std::array<Record, 259> many = {};
    many[0]=cp(Rax,Rbx);
    for (unsigned k=1;k<=257;k++) many[k]=store(Rax);
    many[258]=imm(Rax);
    assert(optimize(many.data(),259)==259);
    for (unsigned k=1;k<=257;k++) assert(many[k].registers[2]==Rax);
    many[257]=imm(Rax);
    assert(optimize(many.data(),258)==257);
    for (unsigned k=0;k<256;k++) assert(many[k].registers[2]==Rbx);
    return 0;
}
} // namespace codegen

int main() { return codegen::test_main(); }
