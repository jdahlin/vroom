#!/usr/bin/env python3
"""Host-only contracts for the x86 adapter and shared forward-copy scan."""
import argparse
from pathlib import Path
import subprocess
import tempfile

from hostenv import R, llvm

SOURCE = r'''
#include <assert.h>
#include "arch/x64/codegen/effects.cpp"
#include "codegen/rec/copies.cpp"
#include "arch/x64/codegen/copies.cpp"
#define OP(op_,sz_,d_,a_,b_) ((Record){ .opcode=op_, .size=sz_, .registers={d_,a_,b_,X64RegisterNone} })
#define CP(d,s) OP(X64OpMov,8,d,s,X64RegisterNone)
#define IMM(d) OP(X64OpMovi,8,d,X64RegisterNone,X64RegisterNone)
#define STORE(s) OP(X64OpSt,8,X64RegisterNone,Rdi,s)
static uint32_t optimize(Record *in, uint32_t count)
{
    WalkState wk = { .frame_alignment=16 };
    X64LoweringContext x = { .records=in, .record_count=count };
    CodegenContext e = { .walk_state=&wk, .x64_context=&x };
    unsigned n = 0;
    for (unsigned k = 0; k < count; k++) {
        if (in[k].opcode == X64OpMov && x64_copy_forward_at(&e, k)) continue;
        in[n++] = in[k];
    }
    return n;
}
int main(void)
{
    /* A callee-saved variable's temporary is unnecessary for a store, if
     * that temporary is overwritten within the same straight-line block.
     */
    Record positive[] = { CP(Rax,Rbx), STORE(Rax), IMM(Rax) };
    assert(optimize(positive,3)==2);
    assert(positive[0].opcode==X64OpSt && positive[0].registers[2]==Rbx);
    /* Both explicit reads are rewritten, not only the first occurrence. */
    Record both[] = { CP(Rax,R13), OP(X64OpCmp,8,X64RegisterNone,Rax,Rax), IMM(Rax) };
    assert(optimize(both,3)==2 && both[0].registers[1]==R13 && both[0].registers[2]==R13);
    /* Base and data fields of a store can independently consume a copy. */
    Record address[] = { CP(Rax,Rbx), OP(X64OpSt,8,X64RegisterNone,Rax,Rdx), IMM(Rax) };
    assert(optimize(address,3)==2 && address[0].registers[1]==Rbx);

    /* No inter-block liveness assumption: the last use can still be outside
     * this block, so a copy without an in-block overwrite must remain.
     */
    Record liveout[] = { CP(Rax,Rbx), STORE(Rax) };
    assert(optimize(liveout,2)==2);
    Record changed[] = { CP(Rax,Rbx), IMM(Rbx), STORE(Rax), IMM(Rax) };
    assert(optimize(changed,4)==4 && changed[2].registers[2]==Rax);
    Record tied[] = { CP(Rax,Rbx), OP(X64OpAdd,8,Rax,Rax,Rcx), IMM(Rax) };
    assert(optimize(tied,3)==3 && tied[1].registers[1]==Rax);
    Record shift[] = { CP(Rcx,Rbx), OP(X64OpShl,8,Rax,Rax,Rcx), IMM(Rcx) };
    assert(optimize(shift,3)==3);
    Record partial[] = { CP(Rax,Rbx), OP(X64OpMov,1,Rax,Rcx,X64RegisterNone), STORE(Rax), IMM(Rax) };
    assert(optimize(partial,4)==4 && partial[2].registers[2]==Rax);
    Record narrow[] = { OP(X64OpMov,4,Rax,Rbx,X64RegisterNone), STORE(Rax), IMM(Rax) };
    assert(optimize(narrow,3)==3);
    Record persistent[] = { CP(Rbx,Rax), STORE(Rbx), IMM(Rbx) };
    assert(optimize(persistent,3)==3);
    Record xmm[] = { CP(Xmm8,Xmm0), OP(X64OpSt,8,X64RegisterNone,Rdi,Xmm8), IMM(Xmm8) };
    assert(optimize(xmm,3)==3);
    const int boundaries[]={X64OpLabel,X64OpNamed,X64OpRaw,X64OpBarrier,X64OpCall,X64OpJcc,X64OpJmp,X64OpJmpr};
    for (unsigned k=0;k<sizeof(boundaries)/sizeof(boundaries[0]);k++) {
        Record a[]={CP(Rax,Rbx),OP(boundaries[k],8,X64RegisterNone,X64RegisterNone,X64RegisterNone),STORE(Rax),IMM(Rax)};
        assert(optimize(a,4)==4 && a[2].registers[2]==Rax);
    }
    const int fixed[]={Rsp,Rbp,R11,R12};
    for (unsigned k=0;k<sizeof(fixed)/sizeof(fixed[0]);k++) {
        Record a[]={CP(Rax,fixed[k]),STORE(Rax),IMM(Rax)};
        assert(optimize(a,3)==3);
    }
    /* Failed scans are transactional, including bounded rewrite storage. */
    Record many[259];
    many[0]=CP(Rax,Rbx);
    for (unsigned k=1;k<=257;k++) many[k]=STORE(Rax);
    many[258]=IMM(Rax);
    assert(optimize(many,259)==259);
    for (unsigned k=1;k<=257;k++) assert(many[k].registers[2]==Rax);
    many[257]=IMM(Rax);
    assert(optimize(many,258)==257);
    for (unsigned k=0;k<256;k++) assert(many[k].registers[2]==Rbx);
    return 0;
}
'''


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--cc', default=llvm('clang'))
    parser.add_argument('--sanitize', action='store_true')
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix='vcc-rec-copies-') as tmp:
        source = Path(tmp) / 'copies.c'
        binary = Path(tmp) / 'copies'
        source.write_text(SOURCE)
        flags = ['-fsanitize=address,undefined', '-fno-omit-frame-pointer'] if args.sanitize else []
        subprocess.run([args.cc, '-x', 'c++', '-std=gnu++20', '-Wno-c++11-narrowing', '-O1', '-g', '-I', str(Path(R) / 'src'), '-I', str(Path(R) / 'src' / 'include'), '-I', str(Path(R) / 'src' / 'include' / 'host-posix'),
                        *flags, str(source), '-o', str(binary)], check=True, timeout=30)
        subprocess.run([str(binary)], check=True, timeout=10)
    print('machine record forward-copy contracts: PASS')


if __name__ == '__main__':
    main()
