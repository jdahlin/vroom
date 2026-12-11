// EXPECT: SingleResultType
// a type for icmp, whose result is always i32
#include "vir/build.h"

void test(vir::Function *f, vir::TypedValue v)
{
#ifdef WRONG
    vir::emit<vir::Op::Icmp>(f, vir::Type::I32, 0, v, v);
#else
    vir::emit<vir::Op::Icmp>(f, 0, v, v);
#endif
}
