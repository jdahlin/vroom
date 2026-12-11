// EXPECT: OperandsFit
// emit_of over add and neg, which take different operands
#include "vir/build.h"

void test(vir::Function *f, vir::TypedValue v)
{
#ifdef WRONG
    vir::emit_of<vir::Op::Add, vir::Op::Neg>(f, vir::Op::Add, vir::Type::I32, 0, v, v);
#else
    vir::emit_of<vir::Op::Add, vir::Op::Sub>(f, vir::Op::Add, vir::Type::I32, 0, v, v);
#endif
}
