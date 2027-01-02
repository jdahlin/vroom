/*
 * The number that a value is in every execution, by the bits of each operand that are known: of what has to be
 * printed as a constant and that no pass made one (an operand of inline assembly).  LLVM's known bits, asked of one
 * value; known-bits.cpp has the ranges of all.
 */
#include "vir-internal.h"
#include "vir/pass.h"

namespace vir
{

namespace
{

/* the bits of `mask` are those of `bits`; of the type's width, 0 above it */
struct KnownValue {
    uint64_t mask = 0;
    uint64_t bits = 0;
};

class ProvenValue
{
  public:
    explicit ProvenValue(const Function &f) : f(f)
    {
    }

    KnownValue of(uint32_t v);

    static uint64_t all(Type t)
    {
        if (t == Type::I32)
            return 0xffffffff;
        if (t == Type::I64)
            return ~uint64_t{0};
        return 0;
    }

  private:
    KnownValue computed(const Insn &in, uint64_t width);
    KnownValue parameter(uint32_t v);
    KnownValue shifted(const Insn &in, uint64_t width);
    static KnownValue either(KnownValue a, KnownValue b)
    {
        const uint64_t same = a.mask & b.mask & ~(a.bits ^ b.bits);
        return {.mask = same, .bits = a.bits & same};
    }
    /* the low `low` bits, and above them their sign or 0 */
    static KnownValue extended(KnownValue a, uint32_t low, bool is_signed,
                               uint64_t width);

    const Function &f;
    /* (a loop, or values used again and again, end with it) */
    uint32_t visits = 512;
};

KnownValue ProvenValue::extended(KnownValue a, uint32_t low, bool is_signed,
                                 uint64_t width)
{
    if (low >= 64)
        return a;
    const uint64_t kept = (uint64_t{1} << low) - 1;
    const uint64_t above = width & ~kept;
    const uint64_t sign = uint64_t{1} << (low - 1);
    KnownValue made{.mask = a.mask & kept, .bits = a.bits & kept};
    if (!is_signed) {
        made.mask |= above;
    } else if (a.mask & sign) {
        made.mask |= above;
        if (a.bits & sign)
            made.bits |= above;
    }
    return made;
}

KnownValue ProvenValue::shifted(const Insn &in, uint64_t width)
{
    const uint32_t size = width >> 32 ? 64 : 32;
    const KnownValue by = of(in.b);
    if (by.mask != all(f.insns[in.b].type) || by.bits >= size)
        return {};
    const auto n = static_cast<uint32_t>(by.bits);
    const KnownValue a = of(in.a);
    if (in.op == Op::Shl)
        return {.mask = (a.mask << n | ((uint64_t{1} << n) - 1)) & width,
                .bits = a.bits << n & width};
    return extended({.mask = a.mask >> n, .bits = a.bits >> n}, size - n,
                    in.op == Op::Ashr, width);
}

/* the parameter v of its block: what every branch to it passes */
KnownValue ProvenValue::parameter(uint32_t v)
{
    for (uint32_t b = 0; b < f.block_count; b++) {
        const Block &block = f.blocks[b];
        if (v < block.first || v >= block.first + block.parameter_count)
            continue;
        KnownValue made{};
        for (uint32_t j = 0; j < block.predecessor_count; j++) {
            const uint32_t t =
                block_terminator(&f, f.extra[block.predecessor_first + j]);
            const Insn &from = f.insns[t];
            if (!t || from.op != Op::Br || from.a != b)
                return {};
            const KnownValue passed = of(f.extra[from.c + (v - block.first)]);
            made = j ? either(made, passed) : passed;
        }
        return made;
    }
    return {};
}

KnownValue ProvenValue::computed(const Insn &in, uint64_t width)
{
    const bool is_signed = in.flags & VirInsnFlagMs;
    switch (in.op) {
    case Op::Iconst:
        return {.mask = width, .bits = (in.b | uint64_t{in.c} << 32) & width};
    case Op::Load:
        if (is_signed)
            return {};
        return extended({}, 8U << insn_width_log2(in.flags), false, width);
    case Op::Ext:
        return extended(of(in.a), 8U << (in.flags & 3), is_signed, width);
    case Op::Trunc: {
        const KnownValue a = of(in.a);
        return {.mask = a.mask & width, .bits = a.bits & width};
    }
    case Op::And: {
        const KnownValue a = of(in.a), b = of(in.b);
        return {.mask =
                    (a.mask & b.mask) | (a.mask & ~a.bits) | (b.mask & ~b.bits),
                .bits = a.bits & b.bits};
    }
    case Op::Or: {
        const KnownValue a = of(in.a), b = of(in.b);
        return {.mask = (a.mask & b.mask) | a.bits | b.bits,
                .bits = a.bits | b.bits};
    }
    case Op::Xor: {
        const KnownValue a = of(in.a), b = of(in.b);
        const uint64_t both = a.mask & b.mask;
        return {.mask = both, .bits = (a.bits ^ b.bits) & both};
    }
    case Op::Shl:
    case Op::Lshr:
    case Op::Ashr:
        return shifted(in, width);
    case Op::Icmp: {
        KnownValue made = extended({}, 1, false, width);
        const KnownValue a = of(in.a), b = of(in.b);
        /* (a bit that differs: a value with a known 1 is not 0) */
        if ((in.flags & 15) <= 1 && (a.mask & b.mask & (a.bits ^ b.bits)))
            made = {.mask = width, .bits = in.flags & 1U};
        return made;
    }
    case Op::Fcmp:
        return extended({}, 1, false, width);
    case Op::Select:
        return either(of(in.b), of(in.c));
    default:
        return {};
    }
}

KnownValue ProvenValue::of(uint32_t v)
{
    const Insn &in = f.insns[v];
    const uint64_t width = all(in.type);
    if (!width || !visits)
        return {};
    visits--;
    if (in.op == Op::Bparam)
        return parameter(v);
    return computed(in, width);
}

} // namespace

std::optional<uint64_t> value_proven(Function *f, uint32_t v)
{
    const uint64_t width = ProvenValue::all(f->insns[v].type);
    if (!width || !cfg_build(f))
        return {};
    const KnownValue known = ProvenValue(*f).of(v);
    if (known.mask != width)
        return {};
    return known.bits;
}

} // namespace vir
