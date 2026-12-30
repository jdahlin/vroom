#include <array>
#include <assert.h>
#include "codegen/opt/unusedinit.cpp"
#include "codegen/local-variables.cpp"
#include "codegen/symbol-name.cpp"
namespace codegen
{
/* the identifier table symbol-name.cpp reads: no identifiers here */
} // namespace codegen
port::Vident *port::intern_ents;
namespace codegen
{
/*USING*/
using cc::AstCastKind;
using cc::AstNodeInitializer;
using cc::AstNodeString;
using cc::AstNodeZero;
using cc::AstQualifierVolatile;
using cc::AstStorageClass;
using cc::AstSymbolFlagAddressTaken;
using cc::AstTypeKind;
using cc::AstNodeBinary;
using cc::AstNodeCall;
using cc::AstNodeCast;
using cc::AstNodeDeclaration;
using cc::AstNodeFloatNumber;
using cc::AstNodeKindCount;
using cc::AstNodeNumber;
using cc::AstNodeUnary;
using cc::AstNodeVariable;
using cc::AstQualifiedType;
using cc::AstSymbolKind;
using lex::LexTokenLessLess;
using lex::LexTokenPlus;
using lex::LexTokenSlash;
using lex::LexTokenStar;
using cc::AstTypeFlagAtomic;
using cc::AstTypeKindCount;
using cc::Unit;
using cc::Ctype;
using cc::Node;
using cc::Options;
using cc::Sym;
namespace
{
std::array<Ctype, AstTypeKindCount + 2> types;
std::array<Sym, 5> symbols;
std::array<Attrs, 5> attributes;
std::array<Node, 100> nodes;
std::array<uint8_t, 5> flags;
Options options;
Unit context;
CodegenUnit emit;
CodegenContext state;
unsigned count;
void reset()
{
    types.fill({}); symbols.fill({});
    attributes.fill({}); nodes.fill({});
    flags.fill(0); count=0;
    for(unsigned k=0;k<AstTypeKindCount;k++) types[k]=Ctype{.kind=static_cast<AstTypeKind>(k),.size=4,.canon=k};
    types[static_cast<size_t>(AstTypeKind::LongLong)].size=8; types[static_cast<size_t>(AstTypeKind::Int128)].size=16;
    types[AstTypeKindCount]=Ctype{.kind=AstTypeKind::Int,.size=4,.flags=AstTypeFlagAtomic,.canon=AstTypeKindCount};
    types[AstTypeKindCount+1]=Ctype{.kind=AstTypeKind::Int,.size=4,.n=24,.canon=AstTypeKindCount+1};
    for(unsigned s=1;s<5;s++) symbols[s]=Sym{.kind=AstSymbolKind::Variable,.sc=AstStorageClass::Auto,.depth=1,.ty=cc::ast_qualified_type(AstTypeKind::Int,0),.attrs=s};
    options=Options{.opt=1};
    context=Unit{}; context.o=&options; context.types.ty=types.data(); context.syms=symbols.data(); context.nodes=nodes.data(); context.attr=attributes.data();
    /* CodegenUnit holds std::atomic counters: cleared, not assigned */
    memset(static_cast<void *>(&emit),0,sizeof emit); emit.options=&options; emit.symbol_flags=flags.data();
    state=CodegenContext{.compile_context=&context,.unit=&emit};
}
unsigned make(unsigned op, unsigned aux, unsigned a, unsigned b, unsigned c, AstQualifiedType type)
{
    assert(++count<100);
    nodes[count]=Node{.op=op,.aux=aux,.a=a,.b=b,.c=c,.ty=type};
    return count;
}
unsigned cast(AstCastKind kind, unsigned a, unsigned b, unsigned c, AstQualifiedType type)
{
    return make(AstNodeCast,static_cast<unsigned>(kind),a,b,c,type);
}
unsigned recipe(unsigned initializer, unsigned budget)
{
    Node decl={.op=AstNodeDeclaration,.a=1,.b=initializer};
    return em_unused_init(&state,&decl,3,budget);
}
} // namespace
#define INT cc::ast_qualified_type(AstTypeKind::Int,0)
int test_main()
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
    unsigned boolean=cast(AstCastKind::Bool,source,0,0,INT);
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
    unsigned fp=make(AstNodeFloatNumber,0,0,0,0,cc::ast_qualified_type(AstTypeKind::Double,0));
    unsigned conversion=cast(AstCastKind::Integer,fp,0,0,INT);
    assert(recipe(fp,64)==EmUnusedKeep && recipe(conversion,64)==EmUnusedEval);
    const std::array<unsigned, 3> initforms={AstNodeInitializer,AstNodeZero,AstNodeString};
    for(unsigned int initform : initforms) assert(recipe(make(initform,0,0,0,0,INT),64)==EmUnusedKeep);
    symbols[2].ty=cc::ast_qualified_type(AstTypeKind::Int,AstQualifierVolatile); assert(recipe(source,64)==EmUnusedEval);
    symbols[2].ty=cc::ast_qualified_type(AstTypeKindCount,0); assert(recipe(source,64)==EmUnusedEval);
    symbols[2].ty=INT; attributes[2].asmname=1; assert(recipe(source,64)==EmUnusedEval);
    attributes[2].asmname=0; symbols[2].sc=AstStorageClass::Static; assert(recipe(source,64)==EmUnusedEval);
    symbols[2].sc=AstStorageClass::Auto;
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
    const std::array<AstStorageClass, 3> storage={AstStorageClass::Static,AstStorageClass::Extern,AstStorageClass::Typedef};
    for(const AstStorageClass k : storage){symbols[1].sc=k;assert(recipe(literal,64)==EmUnusedKeep);}
    symbols[1].sc=AstStorageClass::Auto;
    const std::array<AstQualifiedType, 6> excluded={{cc::ast_qualified_type(AstTypeKind::Int,AstQualifierVolatile),cc::ast_qualified_type(AstTypeKindCount,0),cc::ast_qualified_type(AstTypeKindCount+1,0),
        cc::ast_qualified_type(AstTypeKind::Int128,0),cc::ast_qualified_type(AstTypeKind::Double,0),cc::ast_qualified_type(AstTypeKind::Pointer,0)}};
    for(unsigned int k : excluded) {
        symbols[1].ty=k; assert(recipe(literal,64)==EmUnusedKeep);
    }
    reset();
    unsigned chain=make(AstNodeNumber,0,0,0,0,INT);
    for(unsigned k=0;k<63;k++) chain=cast(AstCastKind::Integer,chain,0,0,INT);
    assert(recipe(chain,63)==EmUnusedEval && recipe(chain,64)==EmUnusedOmit);
    chain=cast(AstCastKind::Integer,chain,0,0,INT);
    assert(recipe(chain,64)==EmUnusedEval && recipe(chain,65)==EmUnusedOmit);
    return 0;
}
} // namespace codegen

int main() { return codegen::test_main(); }
