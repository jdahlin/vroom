// EXPECT: OperandsFit
// an instruction's index without its type where a value belongs
#include "vir/build.h"

void test(vir::Function *f, vir::TypedValue v)
{
#ifdef WRONG
    vir::emit<vir::Op::Add>(f, vir::Type::I32, 0, v.id, v);
#else
    vir::emit<vir::Op::Add>(f, vir::Type::I32, 0, v, v);
#endif
}
