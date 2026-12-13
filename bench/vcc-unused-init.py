#!/usr/bin/env python3
"""Host contracts for bounded unused integer initializer recipes."""
import argparse
from pathlib import Path
import subprocess
import tempfile

from hostenv import R, llvm

SOURCE = r'''
#include <assert.h>
#include "codegen/opt/unusedinit.cpp"
using namespace cc;
using namespace lex;
static Ctype types[AstTypeKindCount+2];
static Sym symbols[5];
static Attrs attributes[5];
static Node nodes[100];
static uint8_t flags[5];
static Options options;
static Context context;
static CodegenUnit emit;
static CodegenContext state;
static unsigned count;
bool codegen_symbol_is_local_variable(Context *c, uint32_t s)
{
    const Sym *y=&c->syms[s];
    return y->kind==AstSymbolVariable && y->depth && (y->sc==AstStorageAuto || y->sc==AstStorageRegister ||
        (y->flags&AstSymbolFlagParameter) || (y->sc==AstStorageNone && !(y->flags&AstSymbolFlagGlobal)));
}
const Attrs *codegen_symbol_attributes(const Context *c, uint32_t s) { return &c->attr[c->syms[s].attrs]; }
static void reset(void)
{
    memset(types,0,sizeof types); memset(symbols,0,sizeof symbols);
    memset(attributes,0,sizeof attributes); memset(nodes,0,sizeof nodes);
    memset(flags,0,sizeof flags); count=0;
    for(unsigned k=0;k<AstTypeKindCount;k++) types[k]=(Ctype){.kind=k,.size=4,.canon=k};
    types[AstTypeLongLong].size=8; types[AstTypeInt128].size=16;
    types[AstTypeKindCount]=(Ctype){.kind=AstTypeInt,.size=4,.flags=AstTypeFlagAtomic,.canon=AstTypeKindCount};
    types[AstTypeKindCount+1]=(Ctype){.kind=AstTypeInt,.size=4,.n=24,.canon=AstTypeKindCount+1};
    for(unsigned s=1;s<5;s++) symbols[s]=(Sym){.kind=AstSymbolVariable,.sc=AstStorageAuto,.depth=1,.ty=AST_QUALIFIED_TYPE(AstTypeInt,0),.attrs=s};
    options=(Options){.opt=1};
    context=(Context){.o=&options,.types={.ty=types},.syms=symbols,.nodes=nodes,.attr=attributes};
    /* CodegenUnit holds std::atomic counters: cleared, not assigned */
    memset(static_cast<void *>(&emit),0,sizeof emit); emit.options=&options; emit.symbol_flags=flags;
    state=(CodegenContext){.compile_context=&context,.unit=&emit};
}
static unsigned make(unsigned op, unsigned aux, unsigned a, unsigned b, unsigned c, AstQualifiedType type)
{
    assert(++count<100);
    nodes[count]=(Node){.op=op,.aux=aux,.a=a,.b=b,.c=c,.ty=type};
    return count;
}
static unsigned recipe(unsigned initializer, unsigned budget)
{
    Node decl={.op=AstNodeDeclaration,.a=1,.b=initializer};
    return em_unused_init(&state,&decl,3,budget);
}
#define INT AST_QUALIFIED_TYPE(AstTypeInt,0)
int main(void)
{
    reset();
    unsigned literal=make(AstNodeNumber,0,0,0,0,INT);
    assert(recipe(literal,0)==EmUnusedEval);
    assert(recipe(literal,1)==EmUnusedOmit);
    unsigned source=make(AstNodeVariable,0,2,0,0,INT);
    unsigned add=make(AstNodeBinary,LexTokenPlus,source,literal,0,INT);
    assert(recipe(add,2)==EmUnusedEval);
    assert(recipe(add,3)==EmUnusedOmit);
    assert(recipe(0,0)==EmUnusedOmit);
    unsigned boolean=make(AstNodeCast,AstCastBool,source,0,0,INT);
    assert(recipe(boolean,2)==EmUnusedOmit);
    unsigned division=make(AstNodeBinary,LexTokenSlash,source,literal,0,INT);
    assert(recipe(division,64)==EmUnusedEval);
    unsigned shift=make(AstNodeBinary,LexTokenLessLess,source,literal,0,INT);
    assert(recipe(shift,64)==EmUnusedEval);
    unsigned load=make(AstNodeUnary,LexTokenStar,source,0,0,INT);
    assert(recipe(load,64)==EmUnusedEval);
    unsigned call=make(AstNodeCall,0,0,0,0,INT);
    unsigned unknown=make(AstNodeKindCount,0,0,0,0,INT);
    assert(recipe(call,64)==EmUnusedEval && recipe(unknown,64)==EmUnusedEval);
    unsigned fp=make(AstNodeFloatNumber,0,0,0,0,AST_QUALIFIED_TYPE(AstTypeDouble,0));
    unsigned conversion=make(AstNodeCast,AstCastInteger,fp,0,0,INT);
    assert(recipe(fp,64)==EmUnusedKeep && recipe(conversion,64)==EmUnusedEval);
    const unsigned initforms[]={AstNodeInitializer,AstNodeZero,AstNodeString};
    for(unsigned k=0;k<3;k++) assert(recipe(make(initforms[k],0,0,0,0,INT),64)==EmUnusedKeep);
    symbols[2].ty=AST_QUALIFIED_TYPE(AstTypeInt,AstQualifierVolatile); assert(recipe(source,64)==EmUnusedEval);
    symbols[2].ty=AST_QUALIFIED_TYPE(AstTypeKindCount,0); assert(recipe(source,64)==EmUnusedEval);
    symbols[2].ty=INT; attributes[2].asmname=1; assert(recipe(source,64)==EmUnusedEval);
    attributes[2].asmname=0; symbols[2].sc=AstStorageStatic; assert(recipe(source,64)==EmUnusedEval);
    symbols[2].sc=AstStorageAuto;
    flags[1]=CodegenSymbolUsed; assert(recipe(literal,64)==EmUnusedKeep); flags[1]=0;
    options.opt=0; assert(recipe(literal,64)==EmUnusedKeep); options.opt=1;
    emit.cleanups_disabled=true; assert(recipe(literal,64)==EmUnusedKeep); emit.cleanups_disabled=false;
    attributes[3].flags=CcAttributeFlagOptnone; assert(recipe(literal,64)==EmUnusedKeep); attributes[3].flags=0;
    state.top_symbol=4; attributes[4].flags=CcAttributeFlagOptnone; assert(recipe(literal,64)==EmUnusedKeep);
    state.top_symbol=0; attributes[4].flags=0;
    attributes[1].cleanup=2; assert(recipe(literal,64)==EmUnusedKeep); attributes[1].cleanup=0;
    attributes[1].used=1; assert(recipe(literal,64)==EmUnusedKeep); attributes[1].used=0;
    attributes[1].asmname=1; assert(recipe(literal,64)==EmUnusedKeep); attributes[1].asmname=0;
    symbols[1].flags=AstSymbolFlagAddressTaken; assert(recipe(literal,64)==EmUnusedKeep); symbols[1].flags=0;
    const unsigned storage[]={AstStorageStatic,AstStorageExtern,AstStorageTypedef};
    for(unsigned k=0;k<3;k++){symbols[1].sc=storage[k];assert(recipe(literal,64)==EmUnusedKeep);}
    symbols[1].sc=AstStorageAuto;
    const AstQualifiedType excluded[]={AST_QUALIFIED_TYPE(AstTypeInt,AstQualifierVolatile),AST_QUALIFIED_TYPE(AstTypeKindCount,0),AST_QUALIFIED_TYPE(AstTypeKindCount+1,0),
        AST_QUALIFIED_TYPE(AstTypeInt128,0),AST_QUALIFIED_TYPE(AstTypeDouble,0),AST_QUALIFIED_TYPE(AstTypePointer,0)};
    for(unsigned k=0;k<sizeof(excluded)/sizeof(excluded[0]);k++) {
        symbols[1].ty=excluded[k]; assert(recipe(literal,64)==EmUnusedKeep);
    }
    reset();
    unsigned chain=make(AstNodeNumber,0,0,0,0,INT);
    for(unsigned k=0;k<63;k++) chain=make(AstNodeCast,AstCastInteger,chain,0,0,INT);
    assert(recipe(chain,63)==EmUnusedEval && recipe(chain,64)==EmUnusedOmit);
    chain=make(AstNodeCast,AstCastInteger,chain,0,0,INT);
    assert(recipe(chain,64)==EmUnusedEval && recipe(chain,65)==EmUnusedOmit);
    return 0;
}
'''


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--cc', default=llvm('clang'))
    parser.add_argument('--sanitize', action='store_true')
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix='vcc-unused-init-') as tmp:
        source = Path(tmp) / 'unused.c'
        binary = Path(tmp) / 'unused'
        source.write_text(SOURCE)
        flags = ['-fsanitize=address,undefined', '-fno-omit-frame-pointer'] if args.sanitize else []
        subprocess.run([args.cc, '-x', 'c++', '-std=gnu++23', '-Wno-c++11-narrowing', '-O1', '-g', '-I', str(Path(R) / 'src'), '-I', str(Path(R) / 'src' / 'include'), '-I', str(Path(R) / 'src' / 'include' / 'host-posix'),
                        *flags, str(source), '-o', str(binary)], check=True, timeout=30)
        subprocess.run([str(binary)], check=True, timeout=10)
    print('unused integer initializer contracts: PASS')


if __name__ == '__main__':
    main()
