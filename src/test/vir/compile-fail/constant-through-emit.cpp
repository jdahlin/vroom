// EXPECT: OperandsFit
// a constant through emit (it is constant_add's: hash-consed, made before any block)
#include "vir/build.h"

void test(vir::Function *f, vir::TypedValue v)
{
#ifdef WRONG
    vir::emit<vir::Op::Iconst>(f, vir::Type::I32, 0, 1u, 0u);
#else
    vir::emit<vir::Op::Ptradd>(f, 0, vir::Pointer(v), v);
#endif
}
