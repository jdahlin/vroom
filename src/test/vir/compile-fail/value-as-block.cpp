// EXPECT: OperandsFit
// a value where br's block belongs
#include "vir/build.h"

void test(vir::Function *f, vir::TypedValue v)
{
#ifdef WRONG
    vir::emit<vir::Op::Br>(f, 0, v, vir::Extra{0});
#else
    vir::emit<vir::Op::Br>(f, 0, vir::BlockId{1}, vir::Extra{0});
#endif
}
