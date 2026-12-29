/*
 * What the loop vectorizer asks of x86-64 (vir::PassContext::wide_operation): the instruction that
 * does a lane operation of VIR on a whole ymm or zmm register.  The vectorizer thinks in lanes of
 * 32 and 64 bits; I64x4 and I64x8 have none of their own (SPEC-vir.md 7.5.1c), so the operation's name says
 * what they are.  AVX2 for 256 bits, AVX-512BW and what comes with it for 512.
 */
module;

#include <array>
#include <stdint.h>

module codegen;

import :internal;
import :x64_lowering;
import :builder;

extern "C++" {

namespace codegen
{

namespace
{

struct LaneOperation {
    vir::Op op;
    vir::Type lanes;
    const char *mnemonic;
    bool is_unary = false;
};

/* (no pmullq: AVX-512DQ's alone, and three operations each) */
constexpr auto lane_operations = std::to_array<LaneOperation>({
    {.op = vir::Op::Add, .lanes = vir::Type::I32x4, .mnemonic = "paddd"},
    {.op = vir::Op::Add, .lanes = vir::Type::I64x2, .mnemonic = "paddq"},
    {.op = vir::Op::Sub, .lanes = vir::Type::I32x4, .mnemonic = "psubd"},
    {.op = vir::Op::Sub, .lanes = vir::Type::I64x2, .mnemonic = "psubq"},
    {.op = vir::Op::Mul, .lanes = vir::Type::I32x4, .mnemonic = "pmulld"},
    {.op = vir::Op::And, .lanes = vir::Type::I32x4, .mnemonic = "pand"},
    {.op = vir::Op::And, .lanes = vir::Type::I64x2, .mnemonic = "pand"},
    {.op = vir::Op::Or, .lanes = vir::Type::I32x4, .mnemonic = "por"},
    {.op = vir::Op::Or, .lanes = vir::Type::I64x2, .mnemonic = "por"},
    {.op = vir::Op::Xor, .lanes = vir::Type::I32x4, .mnemonic = "pxor"},
    {.op = vir::Op::Xor, .lanes = vir::Type::I64x2, .mnemonic = "pxor"},
    {.op = vir::Op::Fadd, .lanes = vir::Type::F32x4, .mnemonic = "addps"},
    {.op = vir::Op::Fadd, .lanes = vir::Type::F64x2, .mnemonic = "addpd"},
    {.op = vir::Op::Fsub, .lanes = vir::Type::F32x4, .mnemonic = "subps"},
    {.op = vir::Op::Fsub, .lanes = vir::Type::F64x2, .mnemonic = "subpd"},
    {.op = vir::Op::Fmul, .lanes = vir::Type::F32x4, .mnemonic = "mulps"},
    {.op = vir::Op::Fmul, .lanes = vir::Type::F64x2, .mnemonic = "mulpd"},
    {.op = vir::Op::Fdiv, .lanes = vir::Type::F32x4, .mnemonic = "divps"},
    {.op = vir::Op::Fdiv, .lanes = vir::Type::F64x2, .mnemonic = "divpd"},
    {.op = vir::Op::Fsqrt,
     .lanes = vir::Type::F32x4,
     .mnemonic = "sqrtps",
     .is_unary = true},
    {.op = vir::Op::Fsqrt,
     .lanes = vir::Type::F64x2,
     .mnemonic = "sqrtpd",
     .is_unary = true},
    {.op = vir::Op::Vs2f,
     .lanes = vir::Type::F32x4,
     .mnemonic = "cvtdq2ps",
     .is_unary = true},
    {.op = vir::Op::Vf2s,
     .lanes = vir::Type::I32x4,
     .mnemonic = "cvttps2dq",
     .is_unary = true},
});

/* the operator of 32- or of 64-bit lanes */
uint32_t operator_of(bool wide_lanes, const char *dwords, const char *qwords)
{
    if (wide_lanes)
        return x64_x86_operator_code(qwords);
    return x64_x86_operator_code(dwords);
}

constexpr uint32_t with_immediate(uint32_t code, uint32_t immediate)
{
    return code | X64X86Immediate | immediate << 16;
}

bool shift_operation(const vir::LaneRequest &request, vir::WideOperation *out)
{
    const bool wide_lanes = request.lanes == vir::Type::I64x2;
    const char *mnemonic = "psrad";

    if (request.op == vir::Op::Ashr && wide_lanes) {
        if (request.bytes != 64) /* (AVX2 has none) */
            return false;
        mnemonic = "psraq";
    }
    if (request.op == vir::Op::Shl) {
        mnemonic = "pslld";
        if (wide_lanes)
            mnemonic = "psllq";
    }
    if (request.op == vir::Op::Lshr) {
        mnemonic = "psrld";
        if (wide_lanes)
            mnemonic = "psrlq";
    }
    return x64_operator_by_count(mnemonic, request.detail, &out->code);
}

/* AVX's float predicates of VIR's conditions (all quiet or signalling as cmpps's own) */
constexpr std::array<uint8_t, 8> float_predicates = {
    0 /* eq */,  4 /* une */, 1 /* lt */,  2 /* le */,
    14 /* gt */, 13 /* ge */, 3 /* uno */, 12 /* one */};

bool integer_compare(const vir::LaneRequest &request, vir::WideOperation *out)
{
    const bool wide_lanes = request.lanes == vir::Type::I64x2;
    const uint32_t condition = request.detail;

    if (request.bytes == 64) {
        /* (every order has a predicate, signed and unsigned) */
        static constexpr std::array<uint8_t, 10> predicates = {0, 4, 1, 2, 6,
                                                               5, 1, 2, 6, 5};
        uint32_t code = operator_of(wide_lanes, "pcmpd", "pcmpq");
        if (condition >= 6)
            code = operator_of(wide_lanes, "pcmpud", "pcmpuq");
        out->code = with_immediate(code, predicates[condition]);
        return true;
    }
    /* equal and signed greater: the others turned over, or with the signs turned over */
    if (condition < 2) {
        out->code = operator_of(wide_lanes, "pcmpeqd", "pcmpeqq");
        out->inverts = condition == 1;
        return true;
    }
    out->turns_signs = condition >= 6;
    uint32_t order = condition;
    if (out->turns_signs)
        order -= 4;
    out->code = operator_of(wide_lanes, "pcmpgtd", "pcmpgtq");
    out->swaps = order == 2 || order == 5;
    out->inverts = order == 3 || order == 5;
    return true;
}

/* the lanes in the opposite order: inside each 128 or 256 bits, then those */
void reversal(const vir::LaneRequest &request, vir::WideOperation *out)
{
    const uint32_t backward = 0x1b, halves = 0x4e;

    if (request.lanes == vir::Type::I64x2 ||
        request.lanes == vir::Type::F64x2) {
        out->code = with_immediate(x64_x86_operator_code("permq"), backward) |
                    X64X86Unary;
        if (request.bytes == 64)
            out->then =
                with_immediate(x64_x86_operator_code("shufi64x2"), halves);
        return;
    }
    out->code =
        with_immediate(x64_x86_operator_code("pshufd"), backward) | X64X86Unary;
    if (request.bytes == 64)
        out->then =
            with_immediate(x64_x86_operator_code("shufi64x2"), backward);
    else
        out->then = with_immediate(x64_x86_operator_code("permq"), halves) |
                    X64X86Unary;
}

/* a scalar to every lane (a constant is a splat of 64 bits, which vsplat has) */
bool broadcast(const vir::LaneRequest &request, vir::WideOperation *out)
{
    switch (request.lanes) {
    case vir::Type::F32x4:
        out->code = x64_x86_operator_code("broadcastss");
        return true;
    case vir::Type::F64x2:
        out->code = x64_x86_operator_code("broadcastsd");
        return true;
    case vir::Type::I32x4:
        out->code = x64_x86_operator_code("pbroadcastd");
        return true;
    default:
        return false;
    }
}

/* (AVX2 orders no 64-bit lanes this way) */
bool extremum(const vir::LaneRequest &request, vir::WideOperation *out)
{
    static constexpr std::array<const char *, 4> dwords = {"pminsd", "pmaxsd",
                                                           "pminud", "pmaxud"},
                                                 qwords = {"pminsq", "pmaxsq",
                                                           "pminuq", "pmaxuq"};
    const bool wide_lanes = request.lanes == vir::Type::I64x2;
    const uint32_t condition = request.detail;
    uint32_t which = 0;

    if (wide_lanes && request.bytes != 64)
        return false;
    if (condition == 4 || condition == 5 || condition >= 8)
        which = 1;
    if (condition >= 6)
        which += 2;
    out->code = operator_of(wide_lanes, dwords[which], qwords[which]);
    return true;
}

} // namespace

/* the instruction, or false: the vectorizer then does the loop on narrower registers */
bool x64_wide_operation(const vir::LaneRequest &request,
                        vir::WideOperation *out)
{
    *out = {};
    switch (request.op) {
    case vir::Op::Shl:
    case vir::Op::Lshr:
    case vir::Op::Ashr:
        return shift_operation(request, out);
    case vir::Op::Vicmp:
        return integer_compare(request, out);
    case vir::Op::Vfcmp:
        out->code = with_immediate(
            operator_of(request.lanes == vir::Type::I64x2, "cmpps", "cmppd"),
            float_predicates[request.detail]);
        return true;
    case vir::Op::Vrev:
        reversal(request, out);
        return true;
    case vir::Op::Vsplat:
        return broadcast(request, out);
    case vir::Op::Select:
        return extremum(request, out);
    case vir::Op::Fma:
        /* (x86dot is a plus b times c) */
        out->is_fused = true;
        out->code = vir::VirInsnFlagDotFma;
        if (request.lanes == vir::Type::F64x2)
            out->code |= vir::VirInsnFlagDotQwords;
        if (request.detail & vir::VirInsnFlagNegp)
            out->code |= vir::VirInsnFlagDotFmaNegativeProduct;
        if (request.detail & vir::VirInsnFlagNegc)
            out->code |= vir::VirInsnFlagDotFmaNegativeAddend;
        return true;
    default:
        break;
    }
    const LaneOperation *found = nullptr;
    for (const LaneOperation &row : lane_operations) {
        if (row.op == request.op && row.lanes == request.lanes)
            found = &row;
    }
    if (!found)
        return false;
    out->code = x64_x86_operator_code(found->mnemonic);
    if (found->is_unary)
        out->code |= X64X86Unary;
    return true;
}

} // namespace codegen

} // extern "C++"
