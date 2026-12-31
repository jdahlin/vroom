/*
 * field-masks: bits put into a word one field after another take one mask of its old value.
 *
 *     a = x & ~3; b = a & ~28; c = b | (k << 2 & 28)       a = x & ~(3 | 28 | 32 | 64)
 *     d = c | 32; e = d & ~64; r = e | (s << 6 & 64)   =>  b = a | (k << 2 & 28)
 *                                                          c = b | (s << 6 & 64); r = c | 32
 *
 * What assignments to bit-fields next to each other are once overwritten-stores has dropped all but the last
 * store of their word (CPython's PyUnicode_New sets five fields of a string's state).  Each assignment clears
 * its field in a word whose other fields it keeps, so the masks behind it have nothing to do to the bits put in
 * before: the chain is (x & keep) | the values put in | constant.  A value put in that a later mask cuts ends it.
 *
 * A chain is the `and`s and `or`s of one block with a constant, or with a value whose bits are known, each read
 * once, by the next one; also through the zero extensions and truncations that fields of a constant and
 * of a computed value leave between them.  It is made again where that takes fewer steps.
 */
#include <array>
#include <cstdint>

#include "../vir-internal.h"
#include "vir/edit.h"
#include "vir/pass.h"
#include "sum-tree.h"

namespace vir
{

namespace
{

constexpr uint32_t STEPS_MAX = 32, VALUES_MAX = 16, CHAINS_MAX = 64,
                   KNOWN_DEPTH_MAX = 6;

struct Chain {
    uint32_t old = 0; /* the word the fields are put into */
    uint64_t keep = 0, set = 0;
    uint32_t steps = 0; /* what the chain costs now */
    uint32_t value_count = 0;
    std::array<uint32_t, VALUES_MAX> value =
        {}; /* put in, the last one first */
    uint32_t gone_count = 0;
    std::array<uint32_t, STEPS_MAX> gone = {}; /* what it is made of now */
};

struct FieldMasks {
    vir::Function *f = nullptr;
    const uint32_t *uses = nullptr;

    static uint64_t bits_of(vir::Type type)
    {
        if (type == vir::Type::I32)
            return 0xffffffffu;
        return ~uint64_t{0};
    }

    bool constant(uint32_t v, uint64_t *k) const
    {
        const vir::Insn &in = f->insns[v];

        if (in.op != vir::Op::Iconst)
            return false;
        *k = (in.b | static_cast<uint64_t>(in.c) << 32) & bits_of(in.type);
        return true;
    }

    /* the bits of v that may be set */
    uint64_t possible(uint32_t v, uint32_t depth = 0) const
    {
        const vir::Insn &in = f->insns[v];
        const uint64_t all = bits_of(in.type);
        uint64_t k = 0;

        if (constant(v, &k))
            return k;
        if (depth == KNOWN_DEPTH_MAX)
            return all;
        switch (in.op) {
        case vir::Op::And:
            return possible(in.a, depth + 1) & possible(in.b, depth + 1);
        case vir::Op::Or:
        case vir::Op::Xor:
            return possible(in.a, depth + 1) | possible(in.b, depth + 1);
        case vir::Op::Shl:
            if (constant(in.b, &k) && k < 64)
                return possible(in.a, depth + 1) << k & all;
            return all;
        case vir::Op::Lshr:
            if (constant(in.b, &k) && k < 64)
                return possible(in.a, depth + 1) >> k;
            return all;
        case vir::Op::Trunc:
            return possible(in.a, depth + 1) & all;
        case vir::Op::Icmp:
        case vir::Op::Fcmp:
            return 1;
        case vir::Op::Ext:
            if (is_conversion(in))
                return possible(in.a, depth + 1) & converted_bits(in);
            return all;
        case vir::Op::Load:
            if ((in.flags & vir::VirInsnFlagMs) ||
                vir::insn_width_log2(in.flags) == 3)
                return all;
            k = (uint64_t{1} << (8U << vir::insn_width_log2(in.flags))) - 1;
            return k & all;
        default:
            return all;
        }
    }

    /* v goes on with the chain of its one reader */
    bool is_step(uint32_t v, const vir::Block &block) const
    {
        const vir::Insn &in = f->insns[v];
        uint64_t k = 0;

        if (v < block.first + block.parameter_count ||
            v >= block.first + block.insn_count ||
            (uses[v] & ~SUM_CLAIMED) != 1 ||
            (in.type != vir::Type::I32 && in.type != vir::Type::I64))
            return false;
        if (in.op == vir::Op::And)
            return constant(in.b, &k);
        return in.op == vir::Op::Or || is_conversion(in);
    }

    /* in is its operand's low bits alone: a truncation, or a zero extension of the 32 or 64 bits it comes from */
    bool is_conversion(const vir::Insn &in) const
    {
        const vir::Type from = f->insns[in.a].type;

        if (from != vir::Type::I32 && from != vir::Type::I64)
            return false;
        return (in.op == vir::Op::Trunc && in.type == vir::Type::I32) ||
               (in.op == vir::Op::Ext && !(in.flags & vir::VirInsnFlagMs) &&
                vir::insn_width_log2(in.flags) < 3);
    }

    /* ... those bits */
    static uint64_t converted_bits(const vir::Insn &in)
    {
        if (in.op == vir::Op::Trunc)
            return 0xffffffffu;
        return (uint64_t{1} << (8U << vir::insn_width_log2(in.flags))) - 1;
    }

    /* how many steps lead to v */
    uint32_t steps_to(uint32_t v, const vir::Block &block) const
    {
        uint32_t steps = 0;

        while (steps < STEPS_MAX && is_step(v, block)) {
            const vir::Insn &in = f->insns[v];

            v = in.a;
            if (in.op == vir::Op::Or && !is_step(v, block) &&
                f->insns[in.b].op != vir::Op::Iconst)
                v = in.b;
            steps++;
        }
        return steps;
    }

    /* the chain that ends in root, if there is a shorter one */
    bool chain_find(uint32_t root, const vir::Block &block, Chain *chain) const
    {
        const uint64_t all = bits_of(f->insns[root].type);
        uint64_t k = 0;

        *chain = Chain{.old = root, .keep = all};
        for (uint32_t n = 0; n < STEPS_MAX; n++) {
            const uint32_t v = chain->old;

            if (v != root && !is_step(v, block))
                break;
            const vir::Insn &in = f->insns[v];
            if (is_conversion(in)) {
                chain->keep &= converted_bits(in);
                chain->old = in.a;
            } else if (in.op == vir::Op::And && constant(in.b, &k)) {
                chain->keep &= k;
                chain->old = in.a;
            } else if (in.op == vir::Op::Or && constant(in.b, &k)) {
                chain->set |= k & chain->keep;
                chain->old = in.a;
            } else if (in.op == vir::Op::Or) {
                uint32_t old = in.a, value = in.b;

                if (steps_to(value, block) > steps_to(old, block))
                    std::swap(old, value);
                if (chain->value_count == VALUES_MAX ||
                    possible(value) & all & ~chain->keep)
                    break;
                chain->value[chain->value_count++] = value;
                chain->old = old;
                chain->gone[chain->gone_count++] = v;
                continue; /* (one `or` each, as before) */
            } else {
                break;
            }
            chain->steps++;
            chain->gone[chain->gone_count++] = v;
        }
        const uint64_t held = possible(chain->old) & all;
        if (!(held & ~chain->keep & ~chain->set))
            chain->keep = all; /* (nothing is cleared that is not set) */
        else
            chain->keep |= ~held & all;
        return steps_made(*chain, f->insns[root].type) < chain->steps;
    }

    /* what the chain costs when it is made again for a value of this type */
    uint32_t steps_made(const Chain &chain, vir::Type type) const
    {
        uint32_t steps = (chain.keep != bits_of(type)) + (chain.set != 0) +
                         (f->insns[chain.old].type != type);

        /* (a 64-bit constant that is no sign extension of 32 bits is an instruction of its own) */
        if (type == vir::Type::I64)
            for (const uint64_t k : {chain.keep, chain.set})
                steps += static_cast<int64_t>(k) !=
                         static_cast<int32_t>(static_cast<uint32_t>(k));

        for (uint32_t i = 0; i < chain.value_count; i++)
            steps += f->insns[chain.value[i]].type != type;
        return steps;
    }
};

/* the instructions of a chain made again in front of root */
struct Maker {
    vir::Editor *ed;
    uint32_t root;
    vir::Type type;

    uint32_t constant(uint64_t k) const
    {
        return ed->insert(vir::Insn{.op = vir::Op::Iconst,
                                    .type = type,
                                    .b = static_cast<uint32_t>(k),
                                    .c = static_cast<uint32_t>(k >> 32)},
                          root);
    }
    uint32_t step(vir::Op op, uint32_t a, uint32_t b) const
    {
        return ed->insert(vir::Insn{.op = op, .type = type, .a = a, .b = b},
                          root);
    }
    /* v in the chain's type */
    uint32_t converted(uint32_t v) const
    {
        if (ed->f->insns[v].type == type)
            return v;
        if (type == vir::Type::I32)
            return ed->insert(
                vir::Insn{.op = vir::Op::Trunc, .type = type, .a = v}, root);
        return ed->insert(
            vir::Insn{.op = vir::Op::Ext, .type = type, .flags = 2, .a = v},
            root);
    }
    uint32_t make(const Chain &chain, uint64_t all) const
    {
        uint32_t v = converted(chain.old);

        if (chain.keep != all)
            v = step(vir::Op::And, v, constant(chain.keep));
        for (uint32_t i = chain.value_count; i-- > 0;)
            v = step(vir::Op::Or, v, converted(chain.value[i]));
        if (chain.set)
            v = step(vir::Op::Or, v, constant(chain.set));
        return v;
    }
};

} // namespace

bool field_masks_run(vir::Function *f, vir::PassContext *ctx)
{
    /* (an unread copy of a value would count as a second reader) */
    vir::dead_values_remove(f);
    const SumTrees counted = {.f = f, .uses = f->scratch};
    const FieldMasks masks = {.f = f, .uses = f->scratch};
    thread_local std::array<Chain, CHAINS_MAX> chains;
    std::array<uint32_t, CHAINS_MAX> roots = {};
    uint32_t count = 0;

    counted.uses_count();
    /* the last of a chain comes first; what it goes through starts none */
    for (uint32_t b = f->block_count; b-- > 0;) {
        const vir::Block &k = f->blocks[b];

        for (uint32_t v = k.first + k.insn_count;
             v-- > k.first + k.parameter_count && count < CHAINS_MAX;) {
            const vir::Insn &in = f->insns[v];

            if ((in.op != vir::Op::And && in.op != vir::Op::Or) ||
                (in.type != vir::Type::I32 && in.type != vir::Type::I64) ||
                f->scratch[v] & SUM_CLAIMED ||
                !masks.chain_find(v, k, &chains[count]))
                continue;
            for (uint32_t i = 0; i < chains[count].gone_count; i++)
                f->scratch[chains[count].gone[i]] |= SUM_CLAIMED;
            roots[count++] = v;
        }
    }
    if (!count)
        return false;
    vir::Editor ed(f);

    /* (roots is in falling order) */
    for (uint32_t b = 0, left = count; b < f->block_count && left; b++) {
        const vir::Block old = f->blocks[b];

        if (roots[left - 1] >= old.first + old.insn_count ||
            roots[left - 1] < old.first)
            continue;
        ed.block_restart(b);
        for (uint32_t v = old.first; v < old.first + old.insn_count; v++) {
            if (!left || roots[left - 1] != v) {
                ed.copy(v);
                continue;
            }
            const Maker maker = {
                .ed = &ed, .root = v, .type = f->insns[v].type};

            ed.replace(
                v, maker.make(chains[--left], FieldMasks::bits_of(maker.type)));
        }
    }
    ctx->changes += count;
    if (!ed.finish())
        return true;
    vir::dead_values_remove(f);
    return true;
}

} // namespace vir
