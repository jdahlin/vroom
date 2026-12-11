// EXPECT: OperandsFit
// the void result of a store (a Ref<Void>) where a value of the result's type belongs
#include "vir/build.h"

void test(vir::Function *f, vir::TypedValue v)
{
    auto none = vir::emit<vir::Op::Store>(f, 0, vir::Pointer(v), v, 0u);
#ifdef WRONG
    vir::emit<vir::Op::Add>(f, vir::Type::I64, 0, v, none);
#else
    (void)none;
    vir::emit<vir::Op::Add>(f, vir::Type::I64, 0, v, v);
#endif
}
