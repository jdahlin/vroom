// EXPECT: OperandsFit
// a compare's result (an i32, which the C++ type says) where ptradd's address belongs
#include "vir/build.h"

void test(vir::Function *f, vir::TypedValue v)
{
    vir::Ref<vir::Type::I32> c = vir::emit<vir::Op::Icmp>(f, 0, v, v);
    vir::Pointer p = vir::emit<vir::Op::Ptradd>(f, 0, vir::Pointer(v), v);
#ifdef WRONG
    vir::emit<vir::Op::Ptradd>(f, 0, c, v);
#else
    vir::emit<vir::Op::Ptradd>(f, 0, p, v);
#endif
}
