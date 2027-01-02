/*
 * if-conversion (doc/PLAN-vir-passes.md, the port of codegen/vir/if-conversion.cpp): diamonds and
 * triangles become selects, as LLVM's SimplifyCFG folds a two-entry phi.
 *
 * b ends in brif c, T, F where the arms hold nothing (or at most two cheap instructions without
 * effects each, which move up into b; a truncation is free, and a compare of integers or a select
 * is one: a clamp, whose other half an earlier conversion made) and meet in J (a diamond: both
 * arms blocks of b's alone; a triangle: one arm, the other edge goes to J itself), and J's
 * parameters differ between the two entries in at most eight values.  Each becomes select c, t, f
 * at the end of b, b jumps to J and the arms go.  The selects share the original condition.
 *
 * On VIR an edge with arguments goes through a block of its own (rule C4), so the pre-IR's
 * triangle into a J with parameters is a diamond here with an empty arm: the same selects.  An
 * arm's values for J are the arguments its br passes.
 *
 * Before the conversion, an arm's instructions that compute what b computed already (the same
 * pure expression, a load of the same address with no write between) read b's value: a branch
 * arm often reloads what its condition read.
 *
 * Then, as the pre-IR row (its ThenTrivial flag): a block parameter all of whose
 * arguments are one value (or itself) is that value, to a fixed point; the parameter and its
 * arguments go (one whose arguments are all itself, in an unreachable cycle, stays).
 *
 * Two arms that each only load, from one object at two constant offsets (`bit ? n->right : n->left`), are
 * one load at an offset that is selected: one of the two loads runs either way.
 *
 * A sum, a difference, an `or` or a `xor` that a loop carries and one way goes on with: what is joined to it
 * is selected, `s + (c ? x : 0)`, where the target asks for it (selects_operands).  Each round then waits
 * for one operation of the round before, not for a select too, and the vectorizer has a plain sum.  Such an
 * arm may also read the condition (`if (v) set |= 1 << v`).
 *
 * The last test of `p && q`, whose 0 the tests before it pass on too, is the value itself.
 *
 * A choice between x and -x by a bit is no select but the bit xor'ed into x's sign.
 *
 * A choice stays a branch when the next round's condition loads from where it leads (the larger
 * child of a heap, half of a sorted array): a select makes each load wait for the one before, a
 * predicted branch does not (LLVM's X86CmovConversion; Shootout/heapsort).
 *
 * Two rounds on the editing layer (vir/edit.h): the conversions, then the trivial parameters
 * (vir::parameters_trivial_remove, pass/trivial-parameters.cpp).
 */
#include <algorithm>
#include <array>
#include <bit>
#include <utility>
#include "../vir-internal.h"
#include "vir/alias.h"
#include "vir/edit.h"
#include "vir/pass.h"
#include "vir/target-traits.h"
#include "port/reserve.h"
#include "block-snapshot.h"

namespace vir::if_conversion
{

namespace
{

using vir::snapshot::block_body;
using vir::snapshot::blocks;
using vir::snapshot::blocks_save;
using vir::snapshot::br_argument;
using vir::snapshot::predecessor;
using vir::snapshot::terminator;

constexpr uint32_t NONE = vir::BLOCK_NONE;
constexpr uint32_t SELECTS_MAX = 8;

bool writes(const vir::Insn *in)
{
    return (vir::opcode_info(in->op).effects &
            (vir::VirEffectW | vir::VirEffectC | vir::VirEffectA)) ||
           (in->op == vir::Op::Load && (in->flags & vir::VirInsnFlagVol));
}

/* pure, and in an fenv function not a floating-point operation (its result depends on the
   rounding mode a call between may change, SPEC 7.3) */
bool is_pure(const vir::Function *f, vir::Op op)
{
    uint32_t effects = vir::opcode_info(op).effects;

    if ((f->flags & vir::VirFunctionFlagFenv) && vir::may_raise(op))
        return false;
    return effects & vir::VirEffectP;
}

struct Pass {
    vir::Function *f;
    vir::Editor *ed;
    uint32_t *block_of; /* per value: its block (NONE: a constant) */
    uint32_t *reused;   /* per block: one of its values reads b's now */
    uint32_t *rebuilt;  /* per block: restarted or removed by a conversion */
    uint32_t
        value_count; /* values before the pass: block_of knows only these */
    bool inner;      /* a block converted may be the arm of another branch */

    uint32_t resolve(uint32_t v) const
    {
        return ed->resolve(v);
    }

    /* x's third operand is the value v (a select's or an fma's; elsewhere c is an index into
       extra or an immediate, which is no value to resolve) */
    bool third_value_is(const vir::Insn &x, uint32_t v) const
    {
        return vir::operand_kind_is_value(
                   vir::opcode_info(x.op).operand_kinds[2]) &&
               resolve(x.c) == v;
    }

    /* v is x with its lowest bit flipped or set */
    bool low_bit_changes(uint32_t v, uint32_t x) const
    {
        const vir::Insn &in = f->insns[v];
        int64_t k = 0;

        return (in.op == vir::Op::Xor || in.op == vir::Op::Or) &&
               (in.type == vir::Type::I32 || in.type == vir::Type::I64) &&
               resolve(in.a) == resolve(x) &&
               vir::alias::signed_constant(f, in.b, &k) && k == 1;
    }

    /* a and b compute the same: the same pure expression, budget bounding the search */
    bool same_expression(uint32_t a, uint32_t b, uint32_t *budget) const
    {
        a = resolve(a), b = resolve(b);
        if (a == b)
            return true;
        if (!*budget)
            return false;
        --*budget;
        vir::Insn x = f->insns[a], y = f->insns[b];
        if (x.op != y.op || x.type != y.type || x.flags != y.flags ||
            !is_pure(f, x.op) || x.op == vir::Op::Bparam ||
            x.op == vir::Op::Param)
            return false;
        std::array<uint32_t, 3> u = {x.a, x.b, x.c}, v = {y.a, y.b, y.c};
        for (size_t k = 0; k < 3; k++) {
            if (vir::operand_kind_is_value(
                    vir::opcode_info(x.op).operand_kinds[k])) {
                if (!same_expression(u[k], v[k], budget))
                    return false;
            } else if (u[k] != v[k]) {
                return false;
            }
        }
        return true;
    }

    /* arm a's values that b computed already read b's */
    void arm_values_reuse(uint32_t a, uint32_t b)
    {
        const vir::Block *k = &blocks[a];
        uint32_t ab = 0, ae = 0, bb = 0, be = 0;

        if (a == b || k->predecessor_count != 1 || predecessor(f, a, 0) != b)
            return;
        block_body(f, a, &ab, &ae);
        block_body(f, b, &bb, &be);
        if (be - bb > 64 || ae - ab > 16)
            return;
        bool changed = false;
        for (uint32_t q = ab; q < ae; q++) {
            if (resolve(q) != q)
                continue;
            vir::Insn in = f->insns[q];
            bool load =
                in.op == vir::Op::Load && !(in.flags & vir::VirInsnFlagVol);

            changed |= writes(&in);
            if (!is_pure(f, in.op) && (!load || changed))
                continue;
            uint32_t found = 0;
            for (uint32_t p = bb; p < be; p++) {
                if (resolve(p) != p)
                    continue;
                vir::Insn x = f->insns[p];
                if (load && writes(&x))
                    found = 0;
                uint32_t budget = 128;
                bool same = false;
                if (load)
                    same = x.op == vir::Op::Load && x.type == in.type &&
                           x.flags == in.flags && x.b == in.b &&
                           same_expression(in.a, x.a, &budget);
                else
                    same = same_expression(q, p, &budget);
                if (same)
                    found = p;
            }
            if (found) {
                ed->replace(q, found);
                reused[a] = 1;
            }
        }
    }

    /* arm a reads its value v, or passes it on.  (What an earlier conversion replaced is still there) */
    bool is_read_in(uint32_t a, uint32_t v) const
    {
        const vir::Block &arm = blocks[a];

        for (uint32_t q = v + 1; q < arm.first + arm.insn_count; q++) {
            vir::Insn in = f->insns[q];
            vir::OperandIterator it = vir::operand_iterator(f, &in, true);
            for (const uint32_t *o = nullptr;
                 (o = vir::operand_iterator_next(&it));)
                if (resolve(*o) == v)
                    return true;
        }
        return false;
    }

    /* b loads from the object that address is in: what is beside it is in the cache too */
    bool is_loaded_from(uint32_t b, uint32_t address) const
    {
        uint32_t begin = 0, end = 0;
        const uint32_t base = offset_base(address);

        block_body(f, b, &begin, &end);
        for (uint32_t q = begin; q < end; q++)
            if (resolve(q) == q && f->insns[q].op == vir::Op::Load &&
                offset_base(f->insns[q].a) == base)
                return true;
        return false;
    }

    /* address without the constants added to it */
    uint32_t offset_base(uint32_t address) const
    {
        address = resolve(address);
        while (f->insns[address].op == vir::Op::Ptradd &&
               f->insns[resolve(f->insns[address].b)].op == vir::Op::Iconst)
            address = resolve(f->insns[address].a);
        return address;
    }

    /* load q of an arm of b, behind `before` others, can run whatever cond is, and costs less than a branch that is
       guessed wrong.  One from anywhere that is readable (std::string: is it long, its data and size are in
       memory, else it is its own); two beside what b loaded (the second key of two records, when the first
       are equal).  In front of a condition that is no compare there may be a write */
    bool is_load_hoistable(uint32_t q, uint32_t b, uint32_t cond,
                           uint32_t before) const
    {
        const vir::Insn &in = f->insns[q];

        if (!vir::target_traits(f).selects_loads || before > 1 ||
            (in.flags & vir::VirInsnFlagVol) || vir::type_is_vector(in.type) ||
            (!is_pure(f, f->insns[cond].op) &&
             f->insns[cond].op != vir::Op::Load) ||
            !vir::alias::is_readable(f, resolve(in.a),
                                     vir::alias::access_bytes(f, &in)))
            return false;
        return !before || is_loaded_from(b, in.a);
    }

    /* q adds a constant to an address for a load of its arm, which ends at end: part of the load */
    bool is_offset_of_load(uint32_t q, uint32_t end) const
    {
        const vir::Insn &in = f->insns[q];

        return in.op == vir::Op::Ptradd &&
               f->insns[resolve(in.b)].op == vir::Op::Iconst && q + 1 < end &&
               f->insns[q + 1].op == vir::Op::Load &&
               resolve(f->insns[q + 1].a) == q;
    }

    /* arm a of b: one predecessor, no parameters, a br, a few cheap instructions (n), and
       truncations, which are none */
    bool arm_is_hoistable(uint32_t a, uint32_t b, uint32_t cond,
                          uint32_t *n) const
    {
        const vir::Block *k = &blocks[a];
        uint32_t t = terminator(f, a), begin = 0, end = 0, read = 0, loads = 0;

        if (a == b || !t || f->insns[t].op != vir::Op::Br ||
            k->predecessor_count != 1 || predecessor(f, a, 0) != b ||
            k->parameter_count ||
            (k->flags & (vir::VirBlockFlagLpad | vir::VirBlockFlagAddr)))
            return false; /* (an address-taken arm stays: a labeladdr names it) */
        block_body(f, a, &begin, &end);
        for (uint32_t q = begin; q < end; q++) {
            vir::Op op = f->insns[q].op;

            if (resolve(q) != q)
                continue;
            switch (op) {
            case vir::Op::Add:
            case vir::Op::Sub:
            case vir::Op::Neg:
            case vir::Op::Not:
            case vir::Op::And:
            case vir::Op::Or:
            case vir::Op::Xor:
            case vir::Op::Shl:
            case vir::Op::Lshr:
            case vir::Op::Ashr:
            case vir::Op::Ext:
            case vir::Op::Trunc:
            case vir::Op::I2p:
            case vir::Op::P2i:
            case vir::Op::Ptradd:
            case vir::Op::Icmp:
                break;
            case vir::Op::Fcmp:
                /* (may raise "invalid" where the source does not compare) */
                if (!is_pure(f, op))
                    return false;
                break;
            case vir::Op::Fadd:
            case vir::Op::Fsub:
            case vir::Op::Fmul:
            case vir::Op::Fneg:
                if (!vir::target_traits(f).selects_floats || !is_pure(f, op) ||
                    vir::type_is_vector(f->insns[q].type))
                    return false;
                break;
            case vir::Op::Select:
                if (vir::type_is_vector(f->insns[q].type) ||
                    resolve(f->insns[q].c) == cond)
                    return false;
                break;
            case vir::Op::Load:
                if (!is_load_hoistable(q, b, cond, loads++))
                    return false;
                break;
            default:
                return false;
            }
            /* (resolved: arm_values_reuse may have made an operand cond, and the hoist puts the
               arm before a compare) */
            if ((!vir::target_traits(f).selects_operands ||
                 f->insns[cond].op == vir::Op::Icmp ||
                 f->insns[cond].op == vir::Op::Fcmp) &&
                (resolve(f->insns[q].a) == cond ||
                 resolve(f->insns[q].b) == cond))
                return false;
            if (op == vir::Op::Trunc || is_offset_of_load(q, end))
                continue;
            ++*n;
            if (is_read_in(a, q) &&
                ++read > vir::target_traits(f).arm_instructions)
                return false;
        }
        return true;
    }

    /* v is 0 or 1: a comparison, those constants, or what only chooses between or combines
       such values (depth bounds the search) */
    bool value_is_boolean(uint32_t v, unsigned depth) const
    {
        v = resolve(v);
        const vir::Insn *in = &f->insns[v];
        int64_t k = 0;

        if (vir::type_is_vector(in->type))
            return false;
        if (in->op == vir::Op::Icmp || in->op == vir::Op::Fcmp)
            return true;
        if (vir::alias::signed_constant(f, v, &k))
            return k == 0 || k == 1;
        if (!depth--)
            return false;
        switch (in->op) {
        case vir::Op::Load:
            /* (a bool in memory) */
            return vir::load_facts(in->c).bits == 1;
        case vir::Op::Select:
            return value_is_boolean(in->b, depth) &&
                   value_is_boolean(in->c, depth);
        case vir::Op::And:
            return value_is_boolean(in->a, depth) ||
                   value_is_boolean(in->b, depth);
        case vir::Op::Or:
        case vir::Op::Xor:
            return value_is_boolean(in->a, depth) &&
                   value_is_boolean(in->b, depth);
        case vir::Op::Ext:
        case vir::Op::Trunc:
            return value_is_boolean(in->a, depth);
        case vir::Op::Bparam: {
            if (v >= value_count)
                return false; /* (a copy an earlier conversion made) */
            uint32_t b = block_of[v];
            const vir::Block *blk = &blocks[b];

            if (b == NONE || !blk->predecessor_count)
                return false;
            for (uint32_t j = 0; j < blk->predecessor_count; j++) {
                uint32_t t = terminator(f, predecessor(f, b, j));

                if (!t || f->insns[t].op != vir::Op::Br ||
                    !value_is_boolean(br_argument(f, t, v - blk->first), depth))
                    return false;
            }
            return true;
        }
        default:
            return false;
        }
    }

    /* an instruction of arm a reads v */
    bool arm_reads(uint32_t a, uint32_t v) const
    {
        uint32_t begin = 0, end = 0;

        block_body(f, a, &begin, &end);
        for (uint32_t q = begin; q < end; q++)
            if (resolve(q) == q &&
                (resolve(f->insns[q].a) == v || resolve(f->insns[q].b) == v ||
                 third_value_is(f->insns[q], v)))
                return true;
        return false;
    }

    bool is_number(uint32_t v) const
    {
        const vir::Type type = f->insns[v].type;
        return type == vir::Type::I32 || type == vir::Type::I64;
    }

    /* condition v as a compare, which another can depend on: itself, or `v != 0` in front of t */
    uint32_t as_compare(uint32_t v, uint32_t t) const
    {
        v = resolve(v);
        const vir::Insn in = f->insns[v];

        if (in.op == vir::Op::Icmp || in.op == vir::Op::Fcmp ||
            ((in.op == vir::Op::And || in.op == vir::Op::Or) &&
             f->insns[resolve(in.a)].op == vir::Op::Icmp &&
             f->insns[resolve(in.b)].op == vir::Op::Icmp))
            return v;
        const uint32_t zero =
            ed->insert(vir::Insn{.op = vir::Op::Iconst, .type = in.type}, t);
        return ed->insert(
            vir::Insn{.op = vir::Op::Icmp,
                      .type = vir::Type::I32,
                      .flags = static_cast<uint16_t>(vir::IntCondition::Ne),
                      .a = v,
                      .b = zero},
            t);
    }

    /* `value` is a choice that arm a makes for its br alone, which gives x where its own condition d says so and else
       `other`, as the other way does (both: x under c and d; else under c or d): d; 0: not so.  Not of the smaller
       or larger of x and other, which is an operation of its own */
    uint32_t joined_condition(uint32_t a, uint32_t value, uint32_t other,
                              bool both, uint32_t *x) const
    {
        const vir::Insn &in = f->insns[value];

        if (!vir::target_traits(f).chains_compares || value >= value_count ||
            block_of[value] != a || in.op != vir::Op::Select ||
            vir::type_is_vector(in.type))
            return 0;
        const uint32_t d = resolve(in.a), yes = resolve(in.b),
                       no = resolve(in.c);
        *x = both ? yes : no;
        if ((both ? no : yes) != other || !is_number(d) || arm_reads(a, value))
            return 0;
        const vir::Insn &compare = f->insns[d];
        if ((compare.op == vir::Op::Icmp || compare.op == vir::Op::Fcmp) &&
            ((resolve(compare.a) == yes && resolve(compare.b) == no) ||
             (resolve(compare.a) == no && resolve(compare.b) == yes)))
            return 0;
        return d;
    }

    /* the way that goes on with the loop's value `kept` joins x to it, by *op: x; 0: not so.  (`n + 1` or n is one
       instruction) */
    uint32_t joined_operand(uint32_t changed, uint32_t kept, uint32_t p,
                            vir::Op *op) const
    {
        const vir::Insn &in = f->insns[changed];

        if (!vir::target_traits(f).selects_operands ||
            (in.type != vir::Type::I32 && in.type != vir::Type::I64) ||
            f->insns[kept].op != vir::Op::Bparam || !comes_back(kept, p))
            return 0;
        *op = in.op;
        if (in.op != vir::Op::Add && in.op != vir::Op::Sub &&
            in.op != vir::Op::Or && in.op != vir::Op::Xor)
            return 0;
        uint32_t x = 0;
        if (resolve(in.a) == kept)
            x = resolve(in.b);
        else if (in.op != vir::Op::Sub && resolve(in.b) == kept)
            x = resolve(in.a);
        const bool is_step = in.op == vir::Op::Add || in.op == vir::Op::Sub;
        if (is_step && f->insns[x].op == vir::Op::Iconst &&
            f->insns[x].b == 1 && f->insns[x].c == 0)
            return 0;
        return x == kept ? 0 : x;
    }

    /* where arm instructions go in b: before `*last` (0: at the end) */
    uint32_t hoist_point(uint32_t b, uint32_t cond, const uint32_t *arms,
                         uint32_t narms) const
    {
        uint32_t begin = 0, end = 0;

        for (uint32_t i = 0; i < narms; i++)
            if (arm_reads(arms[i], cond))
                return 0;
        block_body(f, b, &begin, &end);
        if (end == begin || end - 1 != cond)
            return 0;
        /* (the results of a call are read in a row behind it) */
        if (f->insns[cond].op == vir::Op::Proj)
            return 0;
        /* a joined condition (condition-merge: compare, compare, and/or ...) ends b: before
           all of it, when it is b's last instructions and the arms read none of them */
        std::array<uint32_t, 16> m;
        uint32_t nm = 0, v = cond;

        while (
            nm + 3 <= 16 &&
            (f->insns[v].op == vir::Op::And || f->insns[v].op == vir::Op::Or) &&
            f->insns[v].type == vir::Type::I32 && block_of[v] == b &&
            f->insns[resolve(f->insns[v].b)].op == vir::Op::Icmp) {
            m[nm++] = v, m[nm++] = resolve(f->insns[v].b);
            v = resolve(f->insns[v].a);
        }
        if (!nm || f->insns[v].op != vir::Op::Icmp || block_of[v] != b)
            return cond;
        m[nm++] = v;
        /* v ... cond: exactly the members, in a row, the last of b */
        if (end - v != nm)
            return cond;
        for (uint32_t q = v; q < end; q++) {
            bool in = false;

            for (uint32_t j = 0; j < nm; j++)
                in |= m[j] == q;
            if (!in)
                return cond;
        }
        for (uint32_t i = 0; i < narms; i++) {
            uint32_t ab = 0, ae = 0;

            block_body(f, arms[i], &ab, &ae);
            for (uint32_t q = ab; q < ae; q++)
                for (uint32_t j = 0; j < nm; j++)
                    if (resolve(f->insns[q].a) == m[j] ||
                        resolve(f->insns[q].b) == m[j] ||
                        third_value_is(f->insns[q], m[j]))
                        return cond;
        }
        return v;
    }

    /* copy c of an arm's instruction now runs whichever way the branch goes: what would make it
       undefined on the other way goes (nsw, nuw, exact, what a load says of its value; LLVM drops them when it speculates).
       The pre-IR kept them. */
    void speculate(uint32_t c) const
    {
        if (!c)
            return; /* (the copy failed: finish reports it) */
        vir::Insn *in = &f->insns[c];

        switch (in->op) {
        case vir::Op::Add:
        case vir::Op::Sub:
        case vir::Op::Neg:
        case vir::Op::Shl:
            in->flags &= static_cast<uint16_t>(
                ~(vir::VirInsnFlagNsw | vir::VirInsnFlagNuw));
            break;
        case vir::Op::Lshr:
        case vir::Op::Ashr:
            in->flags &= static_cast<uint16_t>(~vir::VirInsnFlagExact);
            break;
        case vir::Op::Load:
            in->c = 0;
            break;
        default:
            break;
        }
    }

    /* condition cond reads memory at an address that depends on parameter p, which a round of the
       loop before chose */
    bool loads_from_choice(uint32_t cond, uint32_t p) const;

    /* parameter v is what an earlier round of a loop passed for parameter p */
    bool comes_back(uint32_t v, uint32_t p) const;

    /* parameter p is what the round before made, kept, or `other`, which is not made of that: a sum waits
       for the round before anyway */
    bool is_replaced(uint32_t kept, uint32_t other, uint32_t p) const
    {
        const vir::Insn &in = f->insns[other];

        if (f->insns[kept].op != vir::Op::Bparam || !comes_back(kept, p))
            return false;
        switch (in.op) {
        case vir::Op::Add:
        case vir::Op::Sub:
        case vir::Op::Ptradd:
        case vir::Op::Or:
        case vir::Op::Xor:
        case vir::Op::Fadd:
        case vir::Op::Fsub:
        case vir::Op::Fmul:
            return resolve(in.a) != kept && resolve(in.b) != kept;
        default:
            return true;
        }
    }

    /* v is computed from x by arithmetic alone */
    bool is_computed_from(uint32_t v, uint32_t x) const;

    /* A binary search: one way moves an end and keeps the other, the other way does the opposite, and each
       new end is between the two.  No branch foretells which. */
    bool is_bisection(uint32_t low_moved, uint32_t low, uint32_t high,
                      uint32_t high_moved) const
    {
        return is_computed_from(low_moved, low) &&
               is_computed_from(low_moved, high) &&
               is_computed_from(high_moved, low) &&
               is_computed_from(high_moved, high);
    }

    /* ... that has a start and a count (std::lower_bound): one way moves the start by a part of the count, which is
       halved on both */
    bool is_counted_bisection(uint32_t moved, uint32_t start, uint32_t half,
                              uint32_t other_half, uint32_t p,
                              uint32_t count_p) const
    {
        if (f->insns[start].op != vir::Op::Bparam || !comes_back(start, p))
            return false;
        const uint32_t home = block_of[start];
        if (home == NONE || !is_computed_from(moved, start))
            return false;
        const vir::Block &round = blocks[home];
        for (uint32_t n = round.first; n < round.first + round.parameter_count;
             n++)
            if (n != start && comes_back(n, count_p) && is_halved(half, n) &&
                is_halved(other_half, n) && is_computed_from(moved, n))
                return true;
        return false;
    }
    /* v is computed from a half of x */
    bool is_halved(uint32_t v, uint32_t x) const
    {
        v = resolve(v);
        const vir::Insn &in = f->insns[v];
        int64_t k = 0;

        if (in.op == vir::Op::Add || in.op == vir::Op::Sub)
            return is_halved(in.a, x) || is_halved(in.b, x);
        const bool shifts = in.op == vir::Op::Lshr || in.op == vir::Op::Ashr;
        if ((!shifts && in.op != vir::Op::Udiv && in.op != vir::Op::Sdiv) ||
            !vir::alias::signed_constant(f, in.b, &k) || k != (shifts ? 1 : 2))
            return false;
        /* (x / 2 of a signed x: its sign is added to it first) */
        const vir::Insn &rounded = f->insns[resolve(in.a)];
        return resolve(in.a) == x ||
               (rounded.op == vir::Op::Add && resolve(rounded.a) == x &&
                f->insns[resolve(rounded.b)].op == vir::Op::Lshr &&
                resolve(f->insns[resolve(rounded.b)].a) == x);
    }

    /* the condition and parameter p are integers: a compare and a choice of two are two cycles, where
       floats take four or more */
    bool integers_alone(uint32_t cond, uint32_t p) const
    {
        const vir::Type type = f->insns[p].type;

        return f->insns[cond].op != vir::Op::Fcmp &&
               (type == vir::Type::I32 || type == vir::Type::I64 ||
                type == vir::Type::Ptr);
    }

    /* the conversion at b, if it qualifies */
    bool convert(uint32_t b);
    /* ... of a choice between x and -x by a bit */
    bool sign_convert(uint32_t b);
    /* ... of a choice between 1 and 0 whose arm other blocks go to as well */
    bool truth_convert(uint32_t b);
    uint32_t only_load(uint32_t a, uint32_t b, uint32_t *base,
                       int64_t *offset) const;
    bool loads_convert(uint32_t b);
};

/* the values that a condition is computed from, in the order they are found */
struct Origins {
    struct Reached {
        uint32_t value = 0;
        bool by_load =
            false; /* a load is on the way from it to the condition */
    };
    std::array<Reached, 32> seen = {};
    uint32_t count = 0;

    void add(uint32_t v, bool by_load)
    {
        if (count == seen.size())
            return;
        for (uint32_t i = 0; i < count; i++)
            if (seen[i].value == v && (seen[i].by_load || !by_load))
                return;
        seen[count++] = {.value = v, .by_load = by_load};
    }
};

bool Pass::comes_back(uint32_t v, uint32_t p) const
{
    std::array<uint32_t, 32> seen = {v};
    uint32_t count = 1;

    for (uint32_t i = 0; i < count; i++) {
        const vir::Insn &in = f->insns[seen[i]];
        const auto add = [&](uint32_t from) {
            if (std::ranges::contains(seen.begin(), seen.begin() + count, from))
                return true;
            if (count == seen.size())
                return false;
            seen[count++] = from;
            return true;
        };

        if (in.op == vir::Op::Select) {
            if (!add(resolve(in.b)) || !add(resolve(in.c)))
                return true;
            continue;
        }
        if (in.op != vir::Op::Bparam)
            continue;
        if (seen[i] >= value_count)
            return true; /* (a copy an earlier conversion made) */
        const uint32_t b = block_of[seen[i]];
        for (uint32_t k = 0; b != NONE && k < blocks[b].predecessor_count;
             k++) {
            const uint32_t t = terminator(f, predecessor(f, b, k));
            if (!t || f->insns[t].op != vir::Op::Br)
                return true;
            const uint32_t from =
                resolve(br_argument(f, t, seen[i] - blocks[b].first));
            if (from == p || !add(from))
                return true;
        }
    }
    return false;
}

bool Pass::is_computed_from(uint32_t v, uint32_t x) const
{
    std::array<uint32_t, 16> seen = {v};
    uint32_t count = 1;

    for (uint32_t i = 0; i < count; i++) {
        const vir::Insn &in = f->insns[seen[i]];

        switch (in.op) {
        case vir::Op::Add:
        case vir::Op::Sub:
        case vir::Op::Lshr:
        case vir::Op::Ashr:
        case vir::Op::Shl:
        case vir::Op::Mul:
        case vir::Op::And:
        case vir::Op::Sdiv:
        case vir::Op::Udiv:
        case vir::Op::Ptradd:
        case vir::Op::Psub:
        case vir::Op::I2p:
        case vir::Op::P2i:
        case vir::Op::Ext:
        case vir::Op::Trunc:
            break;
        default:
            continue;
        }
        vir::Insn copy = in;
        vir::OperandIterator it = vir::operand_iterator(f, &copy, false);
        for (const uint32_t *o = nullptr;
             (o = vir::operand_iterator_next(&it));) {
            const uint32_t from = resolve(*o);
            if (from == x)
                return true;
            if (count < seen.size() &&
                !std::ranges::contains(seen.begin(), seen.begin() + count,
                                       from))
                seen[count++] = from;
        }
    }
    return false;
}

bool Pass::loads_from_choice(uint32_t cond, uint32_t p) const
{
    Origins origins;

    origins.add(resolve(cond), false);
    for (uint32_t i = 0; i < origins.count; i++) {
        const Origins::Reached at = origins.seen[i];

        if (at.value < f->constant_count || at.value >= value_count)
            continue; /* (block_of knows the pass's first values) */
        vir::Insn in = f->insns[at.value];
        if (at.value == p && at.by_load)
            return true;
        if (in.op == vir::Op::Bparam) {
            const uint32_t home = block_of[at.value];

            if (home == NONE)
                continue;
            for (uint32_t j = 0; j < blocks[home].predecessor_count; j++) {
                const uint32_t t = terminator(f, predecessor(f, home, j));

                if (t && f->insns[t].op == vir::Op::Br)
                    origins.add(resolve(br_argument(
                                    f, t, at.value - blocks[home].first)),
                                at.by_load);
            }
            continue;
        }
        if (vir::op_is_call(in.op))
            continue;
        vir::OperandIterator it = vir::operand_iterator(f, &in, false);
        for (const uint32_t *o = nullptr;
             (o = vir::operand_iterator_next(&it));)
            origins.add(resolve(*o), at.by_load || in.op == vir::Op::Load);
    }
    return false;
}

/* cond is not zero when a bit of *masked, which has no other, is set (or when it is clear) */
bool is_bit_test(const vir::Function *f, uint32_t cond, uint32_t *masked,
                 uint32_t *bit, bool *when_clear)
{
    int64_t k = 0;
    const vir::Insn *in = &f->insns[cond];

    *when_clear = false;
    *masked = cond;
    if (in->op == vir::Op::Icmp && in->flags < 2 &&
        alias::integer_constant(f, in->b, &k) && !k) {
        *when_clear = !in->flags;
        *masked = in->a;
        in = &f->insns[in->a];
    }
    if (in->op != vir::Op::And || !alias::integer_constant(f, in->b, &k))
        return false;
    auto mask = static_cast<uint64_t>(k);
    if (in->type == vir::Type::I32)
        mask = static_cast<uint32_t>(k);
    *bit = static_cast<uint32_t>(std::countr_zero(mask));
    return std::has_single_bit(mask);
}

/* bit ? -x : x is x with the bit xor'ed into its sign (Perlin noise's gradients).  Only x86-64,
   where a select of floats is a branch; the bits there never leave the vector registers but for
   the move of the one (arch/x64/vir/operators.cpp). */
bool Pass::sign_convert(uint32_t b)
{
    const uint32_t t = terminator(f, b);
    const uint32_t t_arm = f->insns[t].b, f_arm = f->insns[t].c;
    uint32_t cond = resolve(f->insns[t].a), masked = 0, bit = 0;
    bool when_clear = false;

    if (!target_traits(f).signs_by_bits || rebuilt[t_arm] || rebuilt[f_arm] ||
        !is_bit_test(f, cond, &masked, &bit, &when_clear))
        return false;
    masked = resolve(masked);
    for (const uint32_t arm : {t_arm, f_arm}) {
        const vir::Block &k = blocks[arm];
        const uint32_t end = terminator(f, arm);

        if (arm == b || !end || f->insns[end].op != vir::Op::Br ||
            k.predecessor_count != 1 || k.parameter_count ||
            (k.flags & (vir::VirBlockFlagLpad | vir::VirBlockFlagAddr)))
            return false;
    }
    const uint32_t t_br = terminator(f, t_arm), f_br = terminator(f, f_arm);
    const uint32_t join = f->insns[t_br].a;
    const uint32_t count = blocks[join].parameter_count;
    std::array<uint32_t, SELECTS_MAX> arguments;
    uint32_t at = NONE;

    if (join != f->insns[f_br].a || join == b || !count ||
        count > arguments.size())
        return false;
    for (uint32_t i = 0; i < count; i++) {
        arguments[i] = resolve(br_argument(f, t_br, i));
        if (arguments[i] == resolve(br_argument(f, f_br, i)))
            continue;
        if (at != NONE)
            return false;
        at = i;
    }
    if (at == NONE)
        return false;
    uint32_t minus = arguments[at], x = resolve(br_argument(f, f_br, at));
    uint32_t minus_arm = t_arm, x_arm = f_arm;
    if (f->insns[x].op == vir::Op::Fneg && resolve(f->insns[x].a) == minus) {
        std::swap(minus, x);
        std::swap(minus_arm, x_arm);
        when_clear = !when_clear;
    }
    const vir::Type type = f->insns[x].type;
    uint32_t begin = 0, end = 0, x_begin = 0, x_end = 0;
    block_body(f, minus_arm, &begin, &end);
    block_body(f, x_arm, &x_begin, &x_end);
    if (f->insns[minus].op != vir::Op::Fneg ||
        resolve(f->insns[minus].a) != x || end - begin != 1 || begin != minus ||
        x_begin != x_end || (type != vir::Type::F64 && type != vir::Type::F32))
        return false;

    vir::Type integer = vir::Type::I64;
    uint32_t sign = 63;
    if (type == vir::Type::F32) {
        integer = vir::Type::I32;
        sign = 31;
    }
    const vir::Type from = f->insns[masked].type;
    if (bit > sign || (when_clear && bit > 30))
        return false;
    const auto constant = [&](vir::Type ty, uint32_t k) {
        return ed->insert({.op = vir::Op::Iconst, .type = ty, .b = k}, t);
    };

    block_body(f, b, &begin, &end);
    ed->block_restart(b);
    rebuilt[b] = rebuilt[t_arm] = rebuilt[f_arm] = 1;
    inner |= blocks[b].predecessor_count == 1 && !blocks[b].parameter_count;
    for (uint32_t q = blocks[b].first; q < end; q++)
        if (resolve(q) == q)
            ed->copy(q);
    ed->debug_values_none(t_arm, true);
    ed->debug_values_none(f_arm, true);
    uint32_t bits = masked;
    if (!bit) /* (the shift leaves no other) */
        bits = resolve(f->insns[masked].a);
    if (when_clear)
        bits = ed->insert({.op = vir::Op::Xor,
                           .type = from,
                           .a = bits,
                           .b = constant(from, uint32_t{1} << bit)},
                          t);
    if (from == vir::Type::I32 && integer == vir::Type::I64)
        bits = ed->insert({.op = vir::Op::Ext,
                           .type = integer,
                           .flags = 2, /* (from 32 bits) */
                           .a = bits},
                          t);
    else if (from != integer)
        bits =
            ed->insert({.op = vir::Op::Trunc, .type = integer, .a = bits}, t);
    if (bit != sign)
        bits = ed->insert({.op = vir::Op::Shl,
                           .type = integer,
                           .a = bits,
                           .b = constant(integer, sign - bit)},
                          t);
    const uint32_t whole =
        ed->insert({.op = vir::Op::Bitcast, .type = integer, .a = x}, t);
    const uint32_t flipped = ed->insert(
        {.op = vir::Op::Xor, .type = integer, .a = whole, .b = bits}, t);
    arguments[at] =
        ed->insert({.op = vir::Op::Bitcast, .type = type, .a = flipped}, t);
    ed->insert({.op = vir::Op::Br,
                .type = vir::Type::Void,
                .a = join,
                .c = vir::extra_add(f, arguments.data(), count)},
               t);
    return true;
}

/* a block that only passes values on */
static bool only_goes_on(const vir::Function *f, const Pass &pass, uint32_t a)
{
    const uint32_t t = terminator(f, a);
    uint32_t begin = 0, end = 0;

    if (!t || f->insns[t].op != vir::Op::Br || blocks[a].parameter_count ||
        (blocks[a].flags & (vir::VirBlockFlagLpad | vir::VirBlockFlagAddr)))
        return false;
    block_body(f, a, &begin, &end);
    for (uint32_t q = begin; q < end; q++)
        if (pass.resolve(q) == q)
            return false;
    return true;
}

/* The last test of `p && q` is its value: b's branch goes to a block that passes 1 on and to one that passes 0, which the
   tests before it go to as well.  b passes the condition itself, or its opposite, and the shared block stays theirs */
bool Pass::truth_convert(uint32_t b)
{
    const uint32_t t = terminator(f, b);
    const uint32_t yes = f->insns[t].b, no = f->insns[t].c;
    const uint32_t cond = resolve(f->insns[t].a);
    if (yes == b || no == b || !only_goes_on(f, *this, yes) ||
        !only_goes_on(f, *this, no) || rebuilt[yes] || rebuilt[no])
        return false;
    const uint32_t yes_end = terminator(f, yes), no_end = terminator(f, no);
    const uint32_t join = f->insns[yes_end].a;
    if (join != f->insns[no_end].a || join == b || join == yes || join == no ||
        f->insns[cond].type != vir::Type::I32)
        return false;
    std::array<uint32_t, 64> args;
    const uint32_t count = blocks[join].parameter_count;
    uint32_t chosen = NONE;
    int64_t one = 0, other = 0;
    if (count > args.size())
        return false;
    for (uint32_t i = 0; i < count; i++) {
        args[i] = resolve(br_argument(f, yes_end, i));
        const uint32_t against = resolve(br_argument(f, no_end, i));
        if (args[i] == against)
            continue;
        if (chosen != NONE ||
            f->insns[blocks[join].first + i].type != vir::Type::I32 ||
            !vir::alias::signed_constant(f, args[i], &one) ||
            !vir::alias::signed_constant(f, against, &other) ||
            (one | other) != 1 || (one & other))
            return false;
        chosen = i;
    }
    if (chosen == NONE)
        return false;
    /* (before the edit: block_of does not know the copy) */
    const bool is_value = one && value_is_boolean(cond, 4);
    uint32_t begin = 0, end = 0;
    block_body(f, b, &begin, &end);
    inner |= blocks[b].predecessor_count == 1 && !blocks[b].parameter_count;
    ed->block_restart(b);
    rebuilt[b] = 1;
    for (uint32_t q = blocks[b].first; q < end; q++)
        if (resolve(q) == q)
            ed->copy(q);
    args[chosen] = resolve(cond);
    if (!is_value) {
        const uint32_t zero = ed->insert(
            vir::Insn{.op = vir::Op::Iconst, .type = vir::Type::I32}, t);
        args[chosen] =
            ed->insert(vir::Insn{.op = vir::Op::Icmp,
                                 .type = vir::Type::I32,
                                 .flags = static_cast<uint16_t>(one != 0),
                                 .a = resolve(cond),
                                 .b = zero},
                       t);
    }
    ed->insert(vir::Insn{.op = vir::Op::Br,
                         .type = vir::Type::Void,
                         .a = join,
                         .c = vir::extra_add(f, args.data(), count)},
               t);
    return true;
}

/* the arm a does nothing but load what it passes on: the load, from base + offset; 0: it does more */
uint32_t Pass::only_load(uint32_t a, uint32_t b, uint32_t *base,
                         int64_t *offset) const
{
    uint32_t begin = 0, end = 0, load = 0, address = 0;

    const uint32_t t = terminator(f, a);

    if (a == b || !t || f->insns[t].op != vir::Op::Br || rebuilt[a] ||
        blocks[a].predecessor_count != 1 || blocks[a].parameter_count ||
        (blocks[a].flags & (vir::VirBlockFlagLpad | vir::VirBlockFlagAddr)))
        return 0;
    block_body(f, a, &begin, &end);
    for (uint32_t q = begin; q < end; q++) {
        if (resolve(q) != q)
            continue;
        if (f->insns[q].op == vir::Op::Load && !load)
            load = q;
        else if (f->insns[q].op == vir::Op::Ptradd && !address && !load)
            address = q;
        else
            return 0;
    }
    if (!load || (f->insns[load].flags & vir::VirInsnFlagVol))
        return 0;
    *base = resolve(f->insns[load].a), *offset = 0;
    if (address && *base != address)
        return 0;
    const vir::Insn &in = f->insns[*base];
    if (in.op == vir::Op::Ptradd &&
        vir::alias::signed_constant(f, resolve(in.b), offset))
        *base = resolve(in.a);
    return address && *base == address ? 0 : load;
}

/* c ? p->x : p->y, a branch over two loads: one load at the offset that c selects.  Not where c comes of what the
   round before loaded so (a search down a tree), which a predicted branch does not wait for */
bool Pass::loads_convert(uint32_t b)
{
    const uint32_t t = terminator(f, b), cond = resolve(f->insns[t].a);
    const std::array<uint32_t, 2> arms = {f->insns[t].b, f->insns[t].c};
    std::array<uint32_t, 2> loads = {}, bases = {};
    std::array<int64_t, 2> offsets = {};

    for (uint32_t i = 0; i < 2; i++) {
        loads[i] = only_load(arms[i], b, &bases[i], &offsets[i]);
        if (!loads[i])
            return false;
    }
    const vir::Insn load = f->insns[loads[0]], other = f->insns[loads[1]];
    const uint32_t br = terminator(f, arms[0]),
                   other_br = terminator(f, arms[1]), join = f->insns[br].a;
    std::array<uint32_t, 64> args;
    const uint32_t count = blocks[join].parameter_count;
    if (bases[0] != bases[1] || load.type != other.type ||
        load.flags != other.flags || load.b != other.b || load.c != other.c ||
        join != f->insns[other_br].a || join == b || count > args.size())
        return false;
    uint32_t chosen = NONE;
    for (uint32_t i = 0; i < count; i++) {
        args[i] = resolve(br_argument(f, br, i));
        const uint32_t second = resolve(br_argument(f, other_br, i));

        if (args[i] == loads[0] && second == loads[1] && chosen == NONE)
            chosen = i;
        else if (args[i] != second)
            return false;
    }
    if (chosen == NONE || loads_from_choice(cond, blocks[join].first + chosen))
        return false;

    uint32_t begin = 0, end = 0;
    block_body(f, b, &begin, &end);
    inner |= blocks[b].predecessor_count == 1 && !blocks[b].parameter_count;
    ed->block_restart(b);
    rebuilt[b] = rebuilt[arms[0]] = rebuilt[arms[1]] = 1;
    for (uint32_t q = blocks[b].first; q < end; q++)
        if (resolve(q) == q)
            ed->copy(q);
    for (const uint32_t arm : arms)
        ed->debug_values_none(arm, true);
    constexpr vir::Type word = vir::Type::I64;
    const auto constant = [&](int64_t k) {
        const auto u = static_cast<uint64_t>(k);
        return ed->insert(vir::Insn{.op = vir::Op::Iconst,
                                    .type = word,
                                    .b = static_cast<uint32_t>(u),
                                    .c = static_cast<uint32_t>(u >> 32)},
                          t);
    };
    const uint32_t yes = constant(offsets[0]), no = constant(offsets[1]);
    const uint32_t offset = ed->insert(vir::Insn{.op = vir::Op::Select,
                                                 .type = word,
                                                 .a = resolve(cond),
                                                 .b = yes,
                                                 .c = no},
                                       t);
    vir::Insn one = load;
    one.a = ed->insert(vir::Insn{.op = vir::Op::Ptradd,
                                 .type = vir::Type::Ptr,
                                 .a = resolve(bases[0]),
                                 .b = offset},
                       t);
    args[chosen] = ed->insert(one, t);
    ed->insert(vir::Insn{.op = vir::Op::Br,
                         .type = vir::Type::Void,
                         .a = join,
                         .c = vir::extra_add(f, args.data(), count)},
               t);
    return true;
}

bool Pass::convert(uint32_t b)
{
    uint32_t t = terminator(f, b);

    if (!t || f->insns[t].op != vir::Op::Brif)
        return false;
    uint32_t t_value = f->insns[t].b, f_value = f->insns[t].c,
             cond = resolve(f->insns[t].a);
    if (t_value == f_value)
        return false;
    if (sign_convert(b))
        return true;
    uint32_t nt = 0, nf = 0, j = 0;
    arm_values_reuse(t_value, b);
    arm_values_reuse(f_value, b);
    bool et = arm_is_hoistable(t_value, b, cond, &nt),
         ef = arm_is_hoistable(f_value, b, cond, &nf);
    uint32_t tj = NONE, fj = NONE;
    if (et)
        tj = f->insns[terminator(f, t_value)].a;
    if (ef)
        fj = f->insns[terminator(f, f_value)].a;
    if (et && ef && tj == fj)
        j = tj;
    else if (et && tj == f_value)
        j = f_value, ef = false;
    else if (ef && fj == t_value)
        j = t_value, et = false;
    else
        return loads_convert(b) || truth_convert(b);
    if (j == b || (et && ef && (j == t_value || j == f_value)))
        return false;
    /* the values J gets along each way: an arm's br arguments (a direct edge passes none) */
    const vir::Block *jb = &blocks[j];
    uint32_t tbr = 0, fbr = 0;
    if (et)
        tbr = terminator(f, t_value);
    if (ef)
        fbr = terminator(f, f_value);
    if (jb->parameter_count && (!tbr || !fbr))
        return false; /* (a direct edge into parameters: not on VIR) */
    std::array<uint32_t, SELECTS_MAX> sel, tv, fv;
    uint32_t nsel = 0, np = jb->parameter_count;

    for (uint32_t i = 0; i < np; i++) {
        uint32_t p = jb->first + i, a = resolve(br_argument(f, tbr, i)),
                 c = resolve(br_argument(f, fbr, i));
        vir::Type ty = f->insns[p].type;

        if (a == c)
            continue;
        /* (no select of a 256- or 512-bit value: VIR has none) */
        if (nsel == SELECTS_MAX || ty == vir::Type::Void ||
            ty == vir::Type::Multi || vir::type_size(ty) > 16 || a == p ||
            c == p)
            return false;
        sel[nsel] = i, tv[nsel] = a, fv[nsel++] = c;
    }
    /* Values that each either keep what the round before made or replace it (a maximum, and its
       index, in a search loop) stay a branch on arm64 where they are floats, or more than two: as
       selects every round waits for the one before, and such a branch is mostly not taken (TSVC
       s314-s316, s3110).  x86-64 keeps the
       selects, which its vectorizer takes as ordered reductions. */
    bool halves = false;
    if (nsel && !vir::target_traits(f).chained_selects) {
        bool all = true;

        for (uint32_t k = 0; k < nsel; k++)
            all &= is_replaced(tv[k], fv[k], jb->first + sel[k]) ||
                   is_replaced(fv[k], tv[k], jb->first + sel[k]);
        halves = all && nsel == 2 &&
                 (is_bisection(tv[0], fv[0], tv[1], fv[1]) ||
                  is_bisection(tv[1], fv[1], tv[0], fv[0]));
        /* (by two keys: that is a choice already.  By one it stays a branch: lookups near each other go the same
           way, and the loads behind a select wait for each other, twice the time of such a search) */
        const bool is_by_keys = f->insns[cond].op == vir::Op::Select;
        for (uint32_t k = 0; k < 2 && nsel == 2 && is_by_keys && !halves; k++) {
            const uint32_t start = jb->first + sel[k],
                           rest = jb->first + sel[1 - k];
            halves = is_counted_bisection(tv[k], fv[k], tv[1 - k], fv[1 - k],
                                          start, rest) ||
                     is_counted_bisection(fv[k], tv[k], tv[1 - k], fv[1 - k],
                                          start, rest);
        }
        for (uint32_t k = 0; k < nsel && all && !halves; k++)
            if (nsel > 2 || !integers_alone(cond, jb->first + sel[k]))
                return false;
    }
    for (uint32_t k = 0; k < nsel && !halves; k++)
        if (loads_from_choice(cond, jb->first + sel[k]))
            return false;
    uint32_t work = 0;
    if (et)
        work += nt;
    if (ef)
        work += nf;
    /* (with three or more to select, what is left unread counts too: it is what was made for them) */
    if (std::max(nt, nf) > vir::target_traits(f).arm_instructions &&
        (nsel > 2 || !vir::target_traits(f).selects_operands))
        return loads_convert(b) || truth_convert(b);
    if (!nsel && work)
        return false; /* (nothing to select: the arms' work is dead or shared; leave it) */

    std::array<uint32_t, 2> arms;
    uint32_t narms = 0;
    if (et)
        arms[narms++] = t_value;
    if (ef)
        arms[narms++] = f_value;
    uint32_t nargs = np;
    std::array<uint32_t, 64> args;
    if (np > args.size())
        return false;
    uint32_t last = hoist_point(b, cond, arms.data(), narms), begin = 0,
             end = 0;
    uint32_t first = blocks[b].first;
    block_body(f, b, &begin, &end);

    inner |= blocks[b].predecessor_count == 1 && !blocks[b].parameter_count;
    /* (before the edit: resolve(cond) is then the copy, which block_of does not know) */
    bool cond_is_boolean = value_is_boolean(cond, 4);
    std::array<uint32_t, SELECTS_MAX> joined = {};
    std::array<vir::Op, SELECTS_MAX> joins = {};
    std::array<bool, SELECTS_MAX> joined_if_true = {};
    /* (`if (p && q) x = y`: one choice, by both conditions) */
    std::array<uint32_t, SELECTS_MAX> second = {};
    std::array<vir::Op, SELECTS_MAX> join = {};
    for (uint32_t k = 0; k < nsel; k++) {
        uint32_t x = 0;
        if (!is_number(cond))
            break;
        if (et &&
            (second[k] = joined_condition(t_value, tv[k], fv[k], true, &x)))
            join[k] = vir::Op::And, tv[k] = x;
        else if (ef && (second[k] =
                            joined_condition(f_value, fv[k], tv[k], false, &x)))
            join[k] = vir::Op::Or, fv[k] = x;
    }
    for (uint32_t k = 0; k < nsel; k++) {
        joined[k] = joined_operand(tv[k], fv[k], jb->first + sel[k], &joins[k]);
        joined_if_true[k] = joined[k] != 0;
        if (!joined[k])
            joined[k] =
                joined_operand(fv[k], tv[k], jb->first + sel[k], &joins[k]);
    }
    ed->block_restart(b);
    rebuilt[b] = 1;
    for (uint32_t i = 0; i < narms; i++)
        rebuilt[arms[i]] = 1;
    for (uint32_t q = first; q < end; q++) {
        if (q == last) {
            for (uint32_t i = 0; i < narms; i++) {
                uint32_t ab = 0, ae = 0;

                block_body(f, arms[i], &ab, &ae);
                for (uint32_t x = ab; x < ae; x++)
                    if (resolve(x) == x)
                        speculate(ed->copy(x));
            }
        }
        if (resolve(q) == q)
            ed->copy(q);
    }
    if (!last) {
        for (uint32_t i = 0; i < narms; i++) {
            uint32_t ab = 0, ae = 0;

            block_body(f, arms[i], &ab, &ae);
            for (uint32_t x = ab; x < ae; x++)
                if (resolve(x) == x)
                    speculate(ed->copy(x));
        }
    }
    /* (D5b: the arms' records ran on one path only; the join's give the values again) */
    for (uint32_t i = 0; i < narms; i++)
        ed->debug_values_none(arms[i], true);
    for (uint32_t i = 0; i < np; i++)
        args[i] = resolve(br_argument(f, tbr, i));
    for (uint32_t k = 0; k < nsel; k++) {
        vir::Type ty = f->insns[jb->first + sel[k]].type;
        int64_t yes = 0, no = 0;
        uint32_t s = 0, by = cond;

        if (second[k])
            by = ed->insert(vir::Insn{.op = join[k],
                                      .type = vir::Type::I32,
                                      .a = as_compare(cond, t),
                                      .b = as_compare(second[k], t)},
                            t);
        /* a choice of 1 and 0 is the condition compared with zero (the condition itself when
           it is 0 or 1), not a select */
        if (ty == vir::Type::I32 && f->insns[cond].type == vir::Type::I32 &&
            vir::alias::signed_constant(f, tv[k], &yes) &&
            vir::alias::signed_constant(f, fv[k], &no) && (yes | no) == 1 &&
            !(yes & no)) {
            if (yes && cond_is_boolean) {
                args[sel[k]] = by;
                continue;
            }
            uint32_t zero = ed->insert(
                vir::Insn{.op = vir::Op::Iconst, .type = vir::Type::I32}, t);
            s = ed->insert(vir::Insn{.op = vir::Op::Icmp,
                                     .type = vir::Type::I32,
                                     .flags = static_cast<uint16_t>(yes != 0),
                                     .a = by,
                                     .b = zero},
                           t);
        } else if (cond_is_boolean && low_bit_changes(tv[k], fv[k])) {
            /* c ? x ^ 1 : x is x ^ c, and so with or (McGill/misr) */
            uint32_t bit = by;

            if (ty == vir::Type::I64)
                bit = ed->insert(vir::Insn{.op = vir::Op::Ext,
                                           .type = ty,
                                           .flags = 2, /* (from 32 bits) */
                                           .a = by},
                                 t);
            s = ed->insert(
                vir::Insn{
                    .op = f->insns[tv[k]].op, .type = ty, .a = fv[k], .b = bit},
                t);
        } else if (joined[k]) {
            const uint32_t none =
                ed->insert(vir::Insn{.op = vir::Op::Iconst, .type = ty}, t);
            uint32_t if_true = none, if_false = joined[k], kept = tv[k];
            if (joined_if_true[k])
                std::swap(if_true, if_false), kept = fv[k];
            const uint32_t chosen = ed->insert(vir::Insn{.op = vir::Op::Select,
                                                         .type = ty,
                                                         .a = by,
                                                         .b = if_true,
                                                         .c = if_false},
                                               t);
            s = ed->insert(
                vir::Insn{.op = joins[k], .type = ty, .a = kept, .b = chosen},
                t);
        } else {
            s = ed->insert(vir::Insn{.op = vir::Op::Select,
                                     .type = ty,
                                     .a = by,
                                     .b = tv[k],
                                     .c = fv[k]},
                           t);
        }
        args[sel[k]] = s;
    }
    uint32_t c = 0;
    if (nargs)
        c = vir::extra_add(f, args.data(), nargs);
    ed->insert(
        vir::Insn{.op = vir::Op::Br, .type = vir::Type::Void, .a = j, .c = c},
        t);
    return true;
}

/* the conversions that f has; *inner: one of them may have made the arm of another */
bool round_run(vir::Function *f, vir::PassContext *ctx, bool *inner)
{
    if (!vir::cfg_build(f))
        return false;
    blocks_save(f);
    uint32_t *block_of = f->scratch;
    for (uint32_t v = 0; v < f->constant_count; v++)
        block_of[v] = NONE;
    for (uint32_t b = 0; b < f->block_count; b++)
        for (uint32_t i = 0; i < f->blocks[b].insn_count; i++)
            block_of[f->blocks[b].first + i] = b;
    vir::Editor ed(f);
    uint32_t *reused = vir::context_get()->bs[0],
             *rebuilt = vir::context_get()->bs[1];
    Pass pass{.f = f,
              .ed = &ed,
              .block_of = block_of,
              .reused = reused,
              .rebuilt = rebuilt,
              .value_count = f->insn_count,
              .inner = false};
    bool any = false;
    uint32_t n = f->block_count;

    for (uint32_t b = 0; b < n; b++)
        reused[b] = rebuilt[b] = 0;
    for (uint32_t b = 0; b < n; b++)
        any |= pass.convert(b);
    /* a block whose values read b's now, without them (an arm that went is not reached) */
    for (uint32_t b = 0; b < n; b++) {
        uint32_t first = blocks[b].first, end = first + blocks[b].insn_count;

        if (!reused[b] || rebuilt[b])
            continue;
        ed.block_restart(b);
        for (uint32_t q = first; q < end; q++)
            if (ed.resolve(q) == q)
                ed.copy(q);
    }
    if (!any) {
        if (!ed.changes)
            return false;
        ctx->changes += ed.changes;
        return ed.finish();
    }
    ctx->changes += ed.changes;
    if (!ed.finish())
        return false;
    vir::parameters_trivial_remove(f, ctx);
    *inner = pass.inner;
    return true;
}

} // namespace

} // namespace vir::if_conversion

namespace vir
{

bool if_conversion_run(vir::Function *f, vir::PassContext *ctx)
{
    constexpr uint32_t rounds_max = 4;
    bool changed = false, inner = true;

    /* (a clamp, x < low ? low : x > high ? high : x: the inner choice and then the block behind
       it are the outer one's arm) */
    for (uint32_t round = 0; round < rounds_max && inner; round++) {
        inner = false;
        if (round)
            vir::join_blocks_run(f, ctx);
        changed |= vir::if_conversion::round_run(f, ctx, &inner);
    }
    return changed;
}

} // namespace vir
