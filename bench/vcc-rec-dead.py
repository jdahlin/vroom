#!/usr/bin/env python3
"""Host contracts for x86 dead results and bounded dataflow fallback."""
import argparse
from pathlib import Path
import subprocess
import tempfile

from hostenv import R, llvm

SOURCE = r'''
#include <assert.h>
#include "arch/x64/codegen/effects.cpp"
#include "codegen/flow/graph.cpp"
#include "codegen/flow/maskflow.cpp"
#include "arch/x64/codegen/dead.cpp"
using namespace cc;
#define OP(o,s,d,a,b) ((record){.opcode=o,.size=s,.registers={d,a,b,X64_REGISTER_NONE}})
#define IMM(r) OP(X64_OP_MOVI,8,r,X64_REGISTER_NONE,X64_REGISTER_NONE)
#define MOV(d,a) OP(X64_OP_MOV,8,d,a,X64_REGISTER_NONE)
#define LABEL(n) ((record){.opcode=X64_OP_LABEL,.label=n})
#define JUMP(n) ((record){.opcode=X64_OP_JMP,.label=n})
#define BRANCH(n) ((record){.opcode=X64_OP_JCC,.label=n})
static struct { uint32_t old, next; } remaps[1024];
static unsigned nremaps;
void codegen_debug_rows_remap(codegen_context *e, uint32_t *cursor, uint32_t old, uint32_t next)
{
    (void)e; (void)cursor;
    assert(nremaps < 1024);
    remaps[nremaps].old=old;
    remaps[nremaps++].next=next;
}
static uint32_t optimize(record *records, uint32_t count, uint32_t budget, bool debug, int interrupt)
{
    walk_state w={.frame_alignment=16};
    x64_lowering_context x={.records=records,.record_count=count,.interrupt=interrupt};
    codegen_context e={.walk_state=&w,.x64_context=&x,.debug_row_count=debug};
    nremaps=0;
    x64_dead_budget(&e,budget);
    return x.record_count;
}
static void unchanged(record *a, uint32_t n, uint32_t budget)
{
    record before[300];
    assert(n<=300);
    memcpy(before,a,n*sizeof(record));
    assert(optimize(a,n,budget,false,0)==n);
    assert(!memcmp(a,before,n*sizeof(record)));
}
int main(void)
{
    record dead[]={IMM(R10),IMM(RAX)};
    assert(optimize(dead,2,UINT32_MAX,true,0)==1 && dead[0].registers[0]==RAX);
    assert(nremaps==3 && remaps[0].old==0 && remaps[0].next==0 &&
           remaps[1].old==1 && remaps[1].next==0 &&
           remaps[2].old==UINT32_MAX && remaps[2].next==1);
    /* Budget exhaustion is transactional even after an earlier successful
       analysis reused the same worker buffers. */
    record exhausted[]={IMM(R10),LABEL(1),IMM(RAX)};
    unchanged(exhausted,3,0); unchanged(exhausted,3,1);
    /* Liveness must meet both successors, including a cyclic backedge. */
    record diamond[]={IMM(R10),BRANCH(1),IMM(R10),JUMP(2),LABEL(1),IMM(R10),LABEL(2),MOV(RAX,R10)};
    assert(optimize(diamond,8,UINT32_MAX,false,0)==7 && diamond[0].opcode==X64_OP_JCC);
    record loop[]={IMM(R10),LABEL(1),OP(X64_OP_ADDI,8,R10,R10,X64_REGISTER_NONE),BRANCH(1),MOV(RAX,R10)};
    unchanged(loop,5,UINT32_MAX);
    /* Return registers and implicit printer epilogue inputs remain live. */
    const int exits[]={RAX,RDX,XMM0,XMM0+1,RSP,RBP,R12,RBX,R13,R14,R15};
    for(unsigned k=0;k<sizeof(exits)/sizeof(exits[0]);k++) {
        record a[]={IMM(exits[k]),LABEL(1)};
        unchanged(a,2,UINT32_MAX);
    }
    /* A partial write reads the old high bits; a full overwrite can kill it. */
    record partial[]={IMM(R10),OP(X64_OP_MOV,1,R10,RCX,X64_REGISTER_NONE),MOV(RAX,R10)};
    unchanged(partial,3,UINT32_MAX);
    record full[]={IMM(R10),OP(X64_OP_MOV,4,R10,RCX,X64_REGISTER_NONE),MOV(RAX,R10)};
    assert(optimize(full,3,UINT32_MAX,false,0)==2 && full[0].size==4);
    record flags[]={OP(X64_OP_ADDI,8,R10,RDI,X64_REGISTER_NONE),BRANCH(1),LABEL(1),IMM(RAX)};
    unchanged(flags,4,UINT32_MAX);
    /* Carry is an input to ADC, even if another ordinary result is dead. */
    record carry[]={OP(X64_OP_ADDI,8,R10,RDI,X64_REGISTER_NONE),OP(X64_OP_ADC,8,RAX,RAX,RCX),LABEL(1)};
    unchanged(carry,3,UINT32_MAX);
    record callargs[]={IMM(RDI),OP(X64_OP_CALL,8,X64_REGISTER_NONE,X64_REGISTER_NONE,X64_REGISTER_NONE),IMM(RAX)};
    unchanged(callargs,3,UINT32_MAX);
    const int observable[]={X64_OP_LD,X64_OP_IDIV,X64_OP_FSQRT,X64_OP_XADD,X64_OP_X87,X64_OP_BARRIER};
    for(unsigned k=0;k<sizeof(observable)/sizeof(observable[0]);k++) {
        record a[]={OP(observable[k],8,R10,RDI,RCX),IMM(RAX)};
        unchanged(a,2,UINT32_MAX);
    }
    /* Extra entries, indirect edges, missing/duplicate labels and unknown
       opcodes invalidate the whole function, not just an isolated block. */
    const int opaque[]={X64_OP_RAW,X64_OP_NAMED,X64_OP_JMPR,X64_OP_LEAL,X64_OP_COUNT,255};
    for(unsigned k=0;k<sizeof(opaque)/sizeof(opaque[0]);k++) {
        record a[]={IMM(R10),OP(opaque[k],8,X64_REGISTER_NONE,X64_REGISTER_NONE,X64_REGISTER_NONE),IMM(RAX)};
        unchanged(a,3,UINT32_MAX);
    }
    record missing[]={IMM(R10),JUMP(91),IMM(RAX)};
    unchanged(missing,3,UINT32_MAX);
    record duplicate[]={IMM(R10),LABEL(1),LABEL(1),IMM(RAX)};
    unchanged(duplicate,4,UINT32_MAX);
    record many[258]; many[0]=IMM(R10);
    for(unsigned k=1;k<258;k++) many[k]=LABEL(k);
    unchanged(many,258,UINT32_MAX);
    record intr[]={IMM(R10),IMM(RAX)}, before[2];
    memcpy(before,intr,sizeof intr);
    assert(optimize(intr,2,UINT32_MAX,false,1)==2 && !memcmp(intr,before,sizeof intr));
    /* Ordinary functions without a lowering candidate must not allocate a
       graph. The explicit candidate enables the same real deletion. */
    em_flow_live_free(&x64_dead_work.live);
    em_flow_graph_free(&x64_dead_work.graph);
    record gated[]={IMM(R10),IMM(RAX)};
    walk_state w={.frame_alignment=16}; x64_lowering_context x={.records=gated,.record_count=2};
    codegen_context e={.walk_state=&w,.x64_context=&x};
    x64_dead(&e);
    assert(x.record_count==2 && !x64_dead_work.graph.storage && !x64_dead_work.live.in);
    e.discarded_scalar=true;
    x64_dead(&e);
    assert(x.record_count==1 && gated[0].registers[0]==RAX);
    /* An explicit noreturn convention cannot use the ordinary exit seed. */
    record nonreturn[]={IMM(R10),IMM(RAX)};
    sym syms[2]={{0},{.flags=AST_SYMBOL_FLAG_NORETURN}}; Context c={.syms=syms};
    w.function_symbol=1; e.compile_context=&c; x.records=nonreturn; x.record_count=2;
    x64_dead(&e);
    assert(x.record_count==2 && nonreturn[0].registers[0]==R10);
    em_flow_live_free(&x64_dead_work.live);
    em_flow_graph_free(&x64_dead_work.graph);
    return 0;
}
'''


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--cc', default=llvm('clang'))
    parser.add_argument('--sanitize', action='store_true')
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix='vcc-rec-dead-') as tmp:
        source = Path(tmp) / 'dead.c'
        binary = Path(tmp) / 'dead'
        source.write_text(SOURCE)
        flags = ['-fsanitize=address,undefined', '-fno-omit-frame-pointer'] if args.sanitize else []
        subprocess.run([args.cc, '-x', 'c++', '-std=gnu++20', '-Wno-c++11-narrowing', '-O1', '-g', '-I', str(Path(R) / 'src'), '-I', str(Path(R) / 'src' / 'include'),
                        *flags, str(source), '-o', str(binary)], check=True, timeout=30)
        subprocess.run([str(binary)], check=True, timeout=10)
    print('machine record dead-result contracts: PASS')


if __name__ == '__main__':
    main()
