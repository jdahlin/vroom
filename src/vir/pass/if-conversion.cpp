/*
 * if-conversion (doc/PLAN-vir-passes.md, the port of codegen/vir/if-conversion.cpp): diamonds and
 * triangles become selects, as LLVM's SimplifyCFG folds a two-entry phi.
 *
 * b ends in brif c, T, F where the arms hold nothing (or at most two cheap instructions without
 * effects each, which move up into b) and meet in J (a diamond: both arms blocks of b's alone; a
 * triangle: one arm, the other edge goes to J itself), and J's parameters differ between the two
 * entries in at most eight values.  Each becomes select c, t, f at the end of b, b jumps to J and
 * the arms go.  The selects share the original condition.
 *
 * On VIR an edge with arguments goes through a block of its own (rule C4), so the pre-IR's
 * triangle into a J with parameters is a diamond here with an empty arm: the same selects.  An
 * arm's values for J are the arguments its br passes.
 *
 * Before the conversion, an arm's instructions that compute what b computed already (the same
 * pure expression, a load of the same address with no write between) read b's value: a branch
 * arm often reloads what its condition read.
 *
 * Then, as the pre-IR row (VirbuildPassFlagThenTrivial): a block parameter all of whose
 * arguments are one value (or itself) is that value, to a fixed point; the parameter and its
 * arguments go (one whose arguments are all itself, in an unreachable cycle, stays).
 *
 * Two rounds on the editing layer (vir/edit.h): the conversions, then the trivial parameters.
 */
#include <array>
#include "../vir-internal.h"
#include "vir/edit.h"
#include "vir/pass.h"
#include "port/reserve.h"

namespace vir::if_conversion
{

namespace
{

/* the blocks as the phase found them: a restarted block's range is empty in f->blocks */
_Thread_local vir::Block *blocks;

void blocks_save(const vir::Function *f)
{
    if (!blocks)
        blocks = static_cast<vir::Block *>(port::vreserve(
            static_cast<size_t>(VIR_MAX_BLK) * sizeof(vir::Block),
            MAP_NORESERVE, "vir: if-conversion"));
    memcpy(blocks, f->blocks,
           static_cast<size_t>(f->block_count) * sizeof(vir::Block));
}

uint32_t terminator(const vir::Function *f, uint32_t b)
{
    const vir::Block *k = &blocks[b];

    for (uint32_t i = k->first + k->insn_count; i > k->first; i--)
        if (!vir::opcode_is_constant(f->insns[i - 1].op))
            return i - 1;
    return 0;
}

constexpr uint32_t NONE = VIR_BLOCK_NONE;
constexpr uint32_t SELECTS_MAX = 8;

uint32_t predecessor(const vir::Function *f, uint32_t b, uint32_t i)
{
    return f->extra[blocks[b].predecessor_first + i];
}

/* the argument br t passes to its target's parameter i */
uint32_t br_argument(const vir::Function *f, uint32_t t, uint32_t i)
{
    return f->extra[f->insns[t].c + i];
}

/* b's non-parameter, non-terminator instructions: [*begin, *end) */
void block_body(const vir::Function *f, uint32_t b, uint32_t *begin,
                uint32_t *end)
{
    const vir::Block *k = &blocks[b];
    uint32_t t = terminator(f, b);

    *begin = k->first + k->parameter_count;
    *end = k->first + k->insn_count;
    if (t)
        *end = t;
}

bool operand_kind_is_value(uint8_t k)
{
    return (k >= vir::VirOperandKindT && k <= vir::VirOperandKindBitc) ||
           k == vir::VirOperandKindConstv;
}

bool integer_constant(const vir::Function *f, uint32_t v, int64_t *k)
{
    const vir::Insn *in = &f->insns[v];

    if (in->op != vir::Op::Iconst)
        return false;
    *k = static_cast<int64_t>(static_cast<uint64_t>(in->b) |
                              static_cast<uint64_t>(in->c) << 32);
    if (in->type == vir::Type::I32)
        *k = static_cast<int32_t>(in->b);
    return true;
}

bool writes(const vir::Insn *in)
{
    return (vir::opcode_info(in->op).effects &
            (vir::VirEffectW | vir::VirEffectC | vir::VirEffectA)) ||
           (in->op == vir::Op::Load && (in->flags & vir::VirInsnFlagVol));
}

bool is_pure(vir::Op op)
{
    return vir::opcode_info(op).effects & vir::VirEffectP;
}

struct Pass {
    vir::Function *f;
    vir::Editor *ed;
    uint32_t *block_of; /* per value: its block (NONE: a constant) */
    uint32_t *reused;   /* per block: one of its values reads b's now */
    uint32_t *rebuilt;  /* per block: restarted or removed by a conversion */

    uint32_t resolve(uint32_t v) const
    {
        return ed->resolve(v);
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
            !is_pure(x.op) || x.op == vir::Op::Bparam || x.op == vir::Op::Param)
            return false;
        std::array<uint32_t, 3> u = {x.a, x.b, x.c}, v = {y.a, y.b, y.c};
        for (size_t k = 0; k < 3; k++) {
            if (operand_kind_is_value(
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
        uint32_t ab, ae, bb, be;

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
            if (!is_pure(in.op) && (!load || changed))
                continue;
            uint32_t found = 0;
            for (uint32_t p = bb; p < be; p++) {
                if (resolve(p) != p)
                    continue;
                vir::Insn x = f->insns[p];
                if (load && writes(&x))
                    found = 0;
                uint32_t budget = 128;
                bool same;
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

    /* arm a of b: one predecessor, no parameters, a br, at most 2 cheap instructions (n) */
    bool arm_is_hoistable(uint32_t a, uint32_t b, uint32_t cond,
                          uint32_t *n) const
    {
        const vir::Block *k = &blocks[a];
        uint32_t t = terminator(f, a), begin, end;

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
                break;
            default:
                return false;
            }
            /* (resolved: arm_values_reuse may have made an operand cond, and the hoist puts the
               arm before cond) */
            if (resolve(f->insns[q].a) == cond ||
                resolve(f->insns[q].b) == cond || ++*n > 2)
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
        int64_t k;

        if (vir::type_is_vector(in->type))
            return false;
        if (in->op == vir::Op::Icmp || in->op == vir::Op::Fcmp)
            return true;
        if (integer_constant(f, v, &k))
            return k == 0 || k == 1;
        if (!depth--)
            return false;
        switch (in->op) {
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

    /* where arm instructions go in b: before `*last` (0: at the end) */
    uint32_t hoist_point(uint32_t b, uint32_t cond, const uint32_t *arms,
                         uint32_t narms) const
    {
        uint32_t begin, end;

        block_body(f, b, &begin, &end);
        if (end == begin || end - 1 != cond)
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
            uint32_t ab, ae;

            block_body(f, arms[i], &ab, &ae);
            for (uint32_t q = ab; q < ae; q++)
                for (uint32_t j = 0; j < nm; j++)
                    if (resolve(f->insns[q].a) == m[j] ||
                        resolve(f->insns[q].b) == m[j])
                        return cond;
        }
        return v;
    }

    /* copy c of an arm's instruction now runs whichever way the branch goes: what would make it
       undefined on the other way goes (nsw, nuw, exact; LLVM drops them when it speculates).
       The pre-IR kept them. */
    void speculate(uint32_t c) const
    {
        if (!c)
            return; /* (the copy failed: finish reports it) */
        vir::Insn *in = &f->insns[c];

        switch (in->op) {
        case vir::Op::Add:
        case vir::Op::Sub:
        case vir::Op::Shl:
            in->flags &= static_cast<uint16_t>(
                ~(vir::VirInsnFlagNsw | vir::VirInsnFlagNuw));
            break;
        case vir::Op::Lshr:
        case vir::Op::Ashr:
            in->flags &= static_cast<uint16_t>(~vir::VirInsnFlagExact);
            break;
        default:
            break;
        }
    }

    /* the conversion at b, if it qualifies */
    bool convert(uint32_t b);
};

bool Pass::convert(uint32_t b)
{
    uint32_t t = terminator(f, b);

    if (!t || f->insns[t].op != vir::Op::Brif)
        return false;
    uint32_t T = f->insns[t].b, F = f->insns[t].c,
             cond = resolve(f->insns[t].a);
    if (T == F)
        return false;
    uint32_t nt = 0, nf = 0, J;
    arm_values_reuse(T, b);
    arm_values_reuse(F, b);
    bool et = arm_is_hoistable(T, b, cond, &nt),
         ef = arm_is_hoistable(F, b, cond, &nf);
    uint32_t tj = NONE, fj = NONE;
    if (et)
        tj = f->insns[terminator(f, T)].a;
    if (ef)
        fj = f->insns[terminator(f, F)].a;
    if (et && ef && tj == fj)
        J = tj;
    else if (et && tj == F)
        J = F, ef = false;
    else if (ef && fj == T)
        J = T, et = false;
    else
        return false;
    if (J == b || (et && ef && (J == T || J == F)))
        return false;
    /* the values J gets along each way: an arm's br arguments (a direct edge passes none) */
    const vir::Block *jb = &blocks[J];
    uint32_t tbr = 0, fbr = 0;
    if (et)
        tbr = terminator(f, T);
    if (ef)
        fbr = terminator(f, F);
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
    /* Values that each either keep a block parameter or replace it (a maximum, and its index,
       in a search loop) stay a branch on arm64: as selects every round waits for the one
       before, and such a branch is mostly not taken (TSVC s314-s316, s3110).  x86-64 keeps the
       selects, which its vectorizer takes as ordered reductions. */
    if (nsel && f->target != vir::Target::X8664linux) {
        bool all = true;

        for (uint32_t k = 0; k < nsel; k++)
            all &= f->insns[tv[k]].op == vir::Op::Bparam ||
                   f->insns[fv[k]].op == vir::Op::Bparam;
        if (all)
            return false;
    }
    uint32_t work = 0;
    if (et)
        work += nt;
    if (ef)
        work += nf;
    if (!nsel && work)
        return false; /* (nothing to select: the arms' work is dead or shared; leave it) */

    std::array<uint32_t, 2> arms;
    uint32_t narms = 0;
    if (et)
        arms[narms++] = T;
    if (ef)
        arms[narms++] = F;
    uint32_t nargs = np;
    std::array<uint32_t, 64> args;
    if (np > args.size())
        return false;
    uint32_t last = hoist_point(b, cond, arms.data(), narms), begin, end;
    uint32_t first = blocks[b].first;
    block_body(f, b, &begin, &end);

    /* (before the edit: resolve(cond) is then the copy, which block_of does not know) */
    bool cond_is_boolean = value_is_boolean(cond, 4);
    ed->block_restart(b);
    rebuilt[b] = 1;
    for (uint32_t i = 0; i < narms; i++)
        rebuilt[arms[i]] = 1;
    for (uint32_t q = first; q < end; q++) {
        if (q == last) {
            for (uint32_t i = 0; i < narms; i++) {
                uint32_t ab, ae;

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
            uint32_t ab, ae;

            block_body(f, arms[i], &ab, &ae);
            for (uint32_t x = ab; x < ae; x++)
                if (resolve(x) == x)
                    speculate(ed->copy(x));
        }
    }
    for (uint32_t i = 0; i < np; i++)
        args[i] = resolve(br_argument(f, tbr, i));
    for (uint32_t k = 0; k < nsel; k++) {
        vir::Type ty = f->insns[jb->first + sel[k]].type;
        int64_t yes, no;
        uint32_t s;

        /* a choice of 1 and 0 is the condition compared with zero (the condition itself when
           it is 0 or 1), not a select */
        if (ty == vir::Type::I32 && f->insns[cond].type == vir::Type::I32 &&
            integer_constant(f, tv[k], &yes) &&
            integer_constant(f, fv[k], &no) && (yes | no) == 1 && !(yes & no)) {
            if (yes && cond_is_boolean) {
                args[sel[k]] = cond;
                continue;
            }
            uint32_t zero = ed->insert(
                vir::Insn{.op = vir::Op::Iconst, .type = vir::Type::I32}, t);
            s = ed->insert(vir::Insn{.op = vir::Op::Icmp,
                                     .type = vir::Type::I32,
                                     .flags = static_cast<uint16_t>(yes != 0),
                                     .a = cond,
                                     .b = zero},
                           t);
        } else {
            s = ed->insert(vir::Insn{.op = vir::Op::Select,
                                     .type = ty,
                                     .a = cond,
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
        vir::Insn{.op = vir::Op::Br, .type = vir::Type::Void, .a = J, .c = c},
        t);
    return true;
}

/* the value every argument to parameter p (of block b, index i) is, other than p itself: 0
   none, NONE two or more */
uint32_t trivial_value(const vir::Function *f, const vir::Editor *ed,
                       uint32_t b, uint32_t i)
{
    uint32_t p = blocks[b].first + i, same = 0;

    for (uint32_t j = 0; j < blocks[b].predecessor_count; j++) {
        uint32_t t = terminator(f, predecessor(f, b, j));

        if (!t || f->insns[t].op != vir::Op::Br)
            return NONE;
        uint32_t o = ed->resolve(br_argument(f, t, i));
        if (o == p || o == same)
            continue;
        if (same)
            return NONE;
        same = o;
    }
    return same;
}

/* e is an edge block (a br alone, one predecessor) into a block all of whose parameters go:
   that block; else NONE */
uint32_t edge_target(const vir::Function *f, const uint8_t *gone, uint32_t e)
{
    const vir::Block *k = &blocks[e];
    uint32_t t = terminator(f, e);

    if (k->parameter_count || k->insn_count != 1 || k->predecessor_count != 1 ||
        (k->flags & vir::VirBlockFlagAddr) || !t ||
        f->insns[t].op != vir::Op::Br)
        return NONE;
    const vir::Block *x = &blocks[f->insns[t].a];
    if (!x->parameter_count)
        return NONE;
    for (uint32_t i = 0; i < x->parameter_count; i++)
        if (!gone[x->first + i])
            return NONE;
    return f->insns[t].a;
}

/* a rebuilt br's arguments: one per parameter its target keeps */
_Thread_local uint32_t *arguments;

/* parameters whose arguments are one value become it, to a fixed point; then they and their
   arguments go */
bool trivial_parameters_remove(vir::Function *f, vir::PassContext *ctx)
{
    if (!vir::cfg_build(f))
        return false;
    blocks_save(f);
    if (!arguments)
        arguments = static_cast<uint32_t *>(port::vreserve(
            static_cast<size_t>(VIR_MAX_BPARAM) * sizeof(uint32_t),
            MAP_NORESERVE, "vir: trivial parameters"));
    vir::Editor ed(f);
    uint8_t *gone = reinterpret_cast<uint8_t *>(f->scratch); /* per value */
    bool any = false;

    for (uint32_t v = 0; v < f->insn_count; v++)
        gone[v] = 0;
    /* at most budget rounds (SPEC-vir 10.4): each replacement made is sound, so an unsettled
       rest only keeps parameters */
    uint32_t rounds = ctx->budget;
    for (bool again = true; again && rounds; rounds--) {
        again = false;
        for (uint32_t b = 1; b < f->block_count; b++)
            for (uint32_t i = 0; i < blocks[b].parameter_count; i++) {
                uint32_t p = blocks[b].first + i, same;

                if (gone[p])
                    continue;
                same = trivial_value(f, &ed, b, i);
                if (same == NONE)
                    continue;
                if (!same)
                    continue; /* (only itself: an unreachable cycle, left) */
                ed.replace(p, same);
                gone[p] = 1;
                again = any = true;
            }
    }
    if (!any)
        return false;
    /* each block that loses a parameter, and each br passing to one, rebuilt */
    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block *k = &blocks[b];
        uint32_t t = terminator(f, b), first = k->first, n = k->insn_count;
        bool lose = false, passes = false;

        for (uint32_t i = 0; i < k->parameter_count; i++)
            lose |= gone[first + i] != 0;
        if (t && f->insns[t].op == vir::Op::Br) {
            const vir::Block *x = &blocks[f->insns[t].a];

            for (uint32_t i = 0; i < x->parameter_count; i++)
                passes |= gone[x->first + i] != 0;
        }
        /* a brif to an edge block whose target has no parameter left: to the target (the
           pre-IR split after this, and made no block there) */
        vir::Insn brif{};
        bool skips = false;
        if (t && f->insns[t].op == vir::Op::Brif) {
            brif = f->insns[t];
            for (uint32_t *target : {&brif.b, &brif.c}) {
                uint32_t x = edge_target(f, gone, *target);

                if (x != NONE)
                    *target = x, skips = true;
            }
        }
        if (!lose && !passes && !skips)
            continue;
        ed.block_restart(b);
        for (uint32_t q = first; q < first + n; q++) {
            if (q < first + k->parameter_count && gone[q])
                continue;
            if (q == t && skips) {
                ed.insert(brif, t);
                continue;
            }
            if (q != t || !passes) {
                ed.copy(q);
                continue;
            }
            const vir::Block *x = &blocks[f->insns[t].a];
            uint32_t m = 0;

            for (uint32_t i = 0; i < x->parameter_count; i++)
                if (!gone[x->first + i])
                    arguments[m++] = br_argument(f, t, i);
            vir::Insn br = f->insns[t];
            br.c = 0;
            if (m)
                br.c = vir::extra_add(f, arguments, m);
            ed.insert(br, t);
        }
    }
    ctx->changes += ed.changes;
    return ed.finish();
}

} // namespace

} // namespace vir::if_conversion

namespace vir
{

bool if_conversion_run(vir::Function *f, vir::PassContext *ctx)
{
    using namespace vir::if_conversion;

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
    Pass P{.f = f,
           .ed = &ed,
           .block_of = block_of,
           .reused = reused,
           .rebuilt = rebuilt};
    bool any = false;
    uint32_t n = f->block_count;

    for (uint32_t b = 0; b < n; b++)
        reused[b] = rebuilt[b] = 0;
    for (uint32_t b = 0; b < n; b++)
        any |= P.convert(b);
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
    trivial_parameters_remove(f, ctx);
    return true;
}

} // namespace vir
