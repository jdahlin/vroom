/* The pre-IR's integer constants: a value's, and a comparison of two (unroll.cpp,
   slot-promotion.cpp). */
#include "../walk/walk.h"
#include "../walk/proto.h"
#include "preir.h"

/* v is an Iconst: its value, sign-extended from an i32, in *k */
VPRIV bool virbuild_value_integer_constant(const VirbuildContext *V, uint32_t v,
                                           int64_t *k)
{
    const vir::Insn *in = &V->insns[v].insn;

    if (in->op != vir::Op::Iconst)
        return false;
    if (in->type == vir::Type::I32) {
        *k = static_cast<int64_t>(static_cast<int32_t>(in->b));
    } else {
        *k = static_cast<int64_t>(static_cast<uint64_t>(in->b) |
                                  static_cast<uint64_t>(in->c) << 32);
    }
    return true;
}

/* icmp's condition cc (eq ne slt sle sgt sge ult ule ugt uge) of two constants of type ty */
VPRIV bool virbuild_compare_constants(uint32_t cc, vir::Type ty, int64_t a,
                                      int64_t b)
{
    auto x = static_cast<uint64_t>(a), y = static_cast<uint64_t>(b);

    if (ty == vir::Type::I32)
        x = static_cast<uint32_t>(x), y = static_cast<uint32_t>(y);
    switch (cc) {
    case 0:
        return x == y;
    case 1:
        return x != y;
    case 2:
        return a < b;
    case 3:
        return a <= b;
    case 4:
        return a > b;
    case 5:
        return a >= b;
    case 6:
        return x < y;
    case 7:
        return x <= y;
    case 8:
        return x > y;
    default:
        return x >= y;
    }
}
