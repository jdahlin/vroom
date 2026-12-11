// EXPECT: OperandsFit
// an address where ptradd's i64 offset belongs
#include "vir/build.h"

void test(vir::Function *f, vir::TypedValue v)
{
    vir::Pointer p = vir::emit<vir::Op::Ptradd>(f, 0, vir::Pointer(v), v);
    vir::Ref<vir::Type::I64> n = vir::emit<vir::Op::Psub>(f, 0, p, p);
#ifdef WRONG
    vir::emit<vir::Op::Ptradd>(f, 0, p, p);
#else
    vir::emit<vir::Op::Ptradd>(f, 0, p, n);
#endif
}
