// EXPECT: OperandsFit
// add with one operand
#include "vir/build.h"

void test(vir::Function *f, vir::TypedValue v)
{
#ifdef WRONG
    vir::emit<vir::Op::Add>(f, vir::Type::I32, 0, v);
#else
    vir::emit<vir::Op::Add>(f, vir::Type::I32, 0, v, v);
#endif
}
