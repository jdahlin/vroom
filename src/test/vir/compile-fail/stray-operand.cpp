// EXPECT: OperandsFit
// neg with two operands
#include "vir/build.h"

void test(vir::Function *f, vir::TypedValue v)
{
#ifdef WRONG
    vir::emit<vir::Op::Neg>(f, vir::Type::I32, 0, v, v);
#else
    vir::emit<vir::Op::Neg>(f, vir::Type::I32, 0, v);
#endif
}
