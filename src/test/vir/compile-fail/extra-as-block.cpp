// EXPECT: OperandsFit
// an extra offset where switch's default block belongs
#include "vir/build.h"

void test(vir::Function *f, vir::TypedValue v)
{
#ifdef WRONG
    vir::emit<vir::Op::Switch>(f, 0, v, vir::Extra{0}, vir::Extra{0});
#else
    vir::emit<vir::Op::Switch>(f, 0, v, vir::BlockId{1}, vir::Extra{0});
#endif
}
