// EXPECT: OperandsFit
// a symbol where asm's template belongs
#include "vir/build.h"

void test(vir::Function *f, vir::TypedValue v)
{
#ifdef WRONG
    vir::emit<vir::Op::Asm>(f, vir::Type::Void, 0, vir::SymbolRef{0}, vir::Extra{0});
#else
    vir::emit<vir::Op::Asm>(f, vir::Type::Void, 0, vir::AsmTemplate{0}, vir::Extra{0});
#endif
}
