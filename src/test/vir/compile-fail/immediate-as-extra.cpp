// EXPECT: OperandsFit
// a number where ret's extra list belongs
#include "vir/build.h"

void test(vir::Function *f, vir::TypedValue v)
{
#ifdef WRONG
    vir::emit<vir::Op::Ret>(f, 0, 0u);
#else
    vir::emit<vir::Op::Ret>(f, 0, vir::Extra{0});
#endif
}
