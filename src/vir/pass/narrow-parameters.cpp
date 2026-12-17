/*
 * narrow-parameters: a 64-bit block parameter that only its low 32 bits are read of is a 32-bit
 * parameter.
 *
 *     b1(p:i64):                          b1(p:i32):
 *       n = trunc p                         ...n is p...
 *       ...                         =>      br b1(x)
 *       br b1(ext.4u x)                   (a value that is no extension of an i32 is truncated in
 *                                          front of the br that passes it)
 *
 * What the front end makes of a recursive call turned into a loop (tail-recursion) and of an `int`
 * argument in a register: the counter is widened and narrowed again each round, two instructions
 * and a register move that clang's loop does not have (Treesort's Insert).
 *
 * A parameter p of type i64 of a block of the function qualifies when every reader is a trunc to
 * i32, a store of 4 bytes (as the stored value), or a br passing p to the same parameter of its own
 * block.  Each br to the block then passes the i32 inside an `ext.4u` of one, or a trunc of its
 * argument made in front of it.  The block, and every block whose br goes to it, is rebuilt on the
 * editing layer (vir/edit.h); the truncs are replaced by the parameter and left unread, for
 * dead-values removal after.
 *
 * Scratch: f->scratch per value: 1 a candidate parameter, 2 a reader that is not one of those.
 * At most NARROW_MAX parameters per function.
 */
#include <array>

#include "../vir-internal.h"
#include "vir/edit.h"
#include "vir/pass.h"

namespace vir
{

namespace
{

constexpr uint32_t NARROW_MAX = 16, NARROW_CANDIDATE = 1, NARROW_BAD = 2,
                   NARROW_PARAMETERS = 64;

struct Narrow {
    std::array<uint32_t, NARROW_MAX> param; /* the candidates */
    uint32_t count;
};

/* is value v of f an i64 block parameter of a block other than the entry */
bool narrow_is_parameter(const vir::Function *f, uint32_t v)
{
    return v >= f->constant_count && f->insns[v].op == vir::Op::Bparam &&
           f->insns[v].type == vir::Type::I64;
}

/* the candidates, then the readers that disqualify them; the survivors in N */
void narrow_find(vir::Function *f, Narrow *narrow)
{
    uint32_t *s = f->scratch;

    narrow->count = 0;
    for (uint32_t v = 0; v < f->insn_count; v++)
        s[v] = 0;
    for (uint32_t v = f->constant_count; v < f->insn_count; v++)
        if (narrow_is_parameter(f, v))
            s[v] = NARROW_CANDIDATE;
    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block *k = &f->blocks[b];

        for (uint32_t i = k->first; i < k->first + k->insn_count; i++) {
            vir::Insn &in = f->insns[i];
            vir::OperandIterator it = {};
            const uint32_t *o = nullptr;

            vir::operand_iterator_init(&it, f, &in, false);
            while ((o = vir::operand_iterator_next(&it))) {
                if (*o >= f->insn_count || !(s[*o] & NARROW_CANDIDATE))
                    continue;
                if (in.op == vir::Op::Trunc && in.type == vir::Type::I32)
                    continue;
                if (in.op == vir::Op::Store && in.b == *o && in.a != *o &&
                    VIR_INSN_FLAG_WIDTH_LOG2(in.flags) == 2)
                    continue;
                if (in.op == vir::Op::Br) {
                    /* (p passed to its own slot of its own block) */
                    const vir::Block *t = &f->blocks[in.a];
                    auto slot = static_cast<uint32_t>(o - &f->extra[in.c]);

                    if (slot < t->parameter_count && t->first + slot == *o)
                        continue;
                }
                s[*o] |= NARROW_BAD;
            }
        }
    }
    for (uint32_t v = f->constant_count; v < f->insn_count; v++)
        if (s[v] == NARROW_CANDIDATE && narrow->count < NARROW_MAX)
            narrow->param[narrow->count++] = v;
}

bool narrow_listed(const Narrow &narrow, uint32_t v)
{
    for (uint32_t i = 0; i < narrow.count; i++)
        if (narrow.param[i] == v)
            return true;
    return false;
}

} // namespace

bool narrow_parameters_run(vir::Function *f, vir::PassContext *ctx)
{
    Narrow narrow = {};

    if (f->block_count < 2)
        return false;
    narrow_find(f, &narrow);
    if (!narrow.count)
        return false;
    /* a parameter whose block is entered by no br (the entry is block 0, not a candidate) cannot
       be fixed: every predecessor must end in a br that passes it */
    std::array<uint32_t, NARROW_MAX> kept = {};
    uint32_t kept_count = 0;

    for (uint32_t i = 0; i < narrow.count; i++) {
        uint32_t p = narrow.param[i], blk = 0;
        bool fine = true;

        for (uint32_t b = 0; b < f->block_count; b++)
            if (p >= f->blocks[b].first &&
                p < f->blocks[b].first + f->blocks[b].parameter_count)
                blk = b;
        for (uint32_t b = 0; b < f->block_count && fine; b++) {
            uint32_t t = vir::block_terminator(f, b);
            vir::OperandIterator it = {};
            const uint32_t *o = nullptr;

            if (!t || f->insns[t].op == vir::Op::Br)
                continue;
            vir::operand_iterator_init(&it, f, &f->insns[t], true);
            while ((o = vir::operand_iterator_next(&it)))
                if (*o == blk)
                    fine =
                        false; /* (a brif or switch edge cannot carry an argument) */
        }
        if (fine)
            kept[kept_count++] = p;
    }
    if (!kept_count)
        return false;
    narrow.count = kept_count;
    for (uint32_t i = 0; i < kept_count; i++)
        narrow.param[i] = kept[i];

    uint32_t *rebuild = vir::context_get()->bs[6], nb = f->block_count;

    for (uint32_t b = 0; b < nb; b++)
        rebuild[b] = 0;
    for (uint32_t b = 0; b < nb; b++) {
        const vir::Block *k = &f->blocks[b];
        uint32_t t = vir::block_terminator(f, b);

        for (uint32_t j = 0; j < k->parameter_count; j++)
            if (narrow_listed(narrow, k->first + j))
                rebuild[b] = 1;
        if (t && f->insns[t].op == vir::Op::Br) {
            const vir::Block *g = &f->blocks[f->insns[t].a];

            for (uint32_t j = 0; j < g->parameter_count; j++)
                if (narrow_listed(narrow, g->first + j))
                    rebuild[b] = 1;
        }
    }
    /* each br that passes to a narrowed parameter: its new argument list, made now from the
       old values (an extension is looked through; the truncs are inserted below) */
    /* (the blocks' first values as they are now: a rebuilt block's range moves) */
    uint32_t *old_first = vir::context_get()->bs[7];

    for (uint32_t b = 0; b < nb; b++)
        old_first[b] = f->blocks[b].first;
    vir::Editor ed(f);

    for (uint32_t b = 0; b < nb; b++) {
        if (!rebuild[b])
            continue;
        const vir::Block *k = &f->blocks[b];
        uint32_t first = k->first, np = k->parameter_count,
                 t = vir::block_terminator(f, b);
        const vir::Block *g = nullptr;
        bool passes = false;

        ed.block_restart(b);
        for (uint32_t v = first; v < first + np; v++) {
            uint32_t c = ed.copy(v);

            if (narrow_listed(narrow, v)) {
                f->insns[c].type = vir::Type::I32;
                ed.replace(v, c);
                /* the truncs of it read it */
                for (uint32_t u = f->constant_count; u < ed.old_insn_count; u++)
                    if (f->insns[u].op == vir::Op::Trunc &&
                        f->insns[u].type == vir::Type::I32 &&
                        f->insns[u].a == v)
                        ed.replace(u, c);
            }
        }
        for (uint32_t v = first + np; v < t; v++) {
            const vir::Insn &body = f->insns[v];

            /* (a trunc of a narrowed parameter is the parameter now: not copied) */
            if (body.op == vir::Op::Trunc && body.type == vir::Type::I32 &&
                narrow_listed(narrow, body.a))
                continue;
            ed.copy(v);
        }
        if (f->insns[t].op == vir::Op::Br) {
            g = &f->blocks[f->insns[t].a];
            for (uint32_t j = 0; j < g->parameter_count; j++)
                passes = passes ||
                         narrow_listed(narrow, old_first[f->insns[t].a] + j);
        }
        if (!passes) {
            ed.copy(t);
            continue;
        }
        std::array<uint32_t, NARROW_PARAMETERS> words = {};
        uint32_t list = f->insns[t].c, n = g->parameter_count;

        if (n > NARROW_PARAMETERS) {
            ed.failed = true;
            break;
        }
        for (uint32_t j = 0; j < n; j++) {
            uint32_t arg = f->extra[list + j];

            words[j] = arg;
            uint32_t param = old_first[f->insns[t].a] + j;

            if (!narrow_listed(narrow, param) || arg == param)
                continue;
            const vir::Insn &a = f->insns[arg];

            if (arg >= f->constant_count && a.op == vir::Op::Ext &&
                a.type == vir::Type::I64 && (a.flags & 7u) == 2u &&
                f->insns[a.a].type == vir::Type::I32) {
                words[j] = a.a;
                continue;
            }
            words[j] = ed.insert(vir::Insn{.op = vir::Op::Trunc,
                                           .type = vir::Type::I32,
                                           .a = arg},
                                 t);
        }
        uint32_t made = vir::extra_add(f, words.data(), n);

        if (!made) {
            ed.failed = true;
            break;
        }
        ed.insert(vir::Insn{.op = vir::Op::Br,
                            .type = vir::Type::Void,
                            .a = f->insns[t].a,
                            .c = made},
                  t);
    }
    ctx->changes += narrow.count;
    if (!ed.finish())
        return true;
    vir::dead_values_remove(f);
    return true;
}

} // namespace vir
