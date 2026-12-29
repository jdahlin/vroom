/*
 * The allocation as text: the function as the printer writes
 * it, each instruction followed by `; operand registers -> result register`,
 * edits as `; reload r1 <- v3` lines before the instruction they precede,
 * block parameters' locations on the block's line, then the edges' moves,
 * spill slots, callee-saved registers and the counters.  Spill slots are
 * `ss0`, `ss1`, ...; `-` is no register (an immediate or memory operand).
 */
#include <array>
#include "vir-internal.h"
#include "vir/register-allocation.h"
#include "common/span.h"
#include "common/fail.h"

namespace vir
{

void alloc_register_name(char *o, uint32_t r)
{
    if (r == vir::VirRegisterNone)
        strcpy(o, "-");
    else if (r == vir::VirRegisterScratch0 || r == vir::VirRegisterScratch1)
        snprintf(o, 8, "s%u", r == vir::VirRegisterScratch1);
    else if (r < 128)
        snprintf(o, 8, "%c%u", vir::register_class_of(r) ? 'f' : 'r',
                 vir::register_number(r));
    else
        snprintf(o, 8, "?%u", r);
}

struct AllocPrinter {
    common::Buffer *buffer;
    const vir::Unit *unit;
    vir::Function *function;
    const vir::AllocOut *out;
    uint32_t *names;
};

static void alloc_print_value_name(const vir::AllocPrinter *d, char *o,
                                   size_t n, uint32_t v)
{
    const vir::Insn *in = &d->function->insns[v];

    if (v >= d->function->constant_count) {
        snprintf(o, n, "v%u", d->names[v]);
        return;
    }
    switch (in->op) {
    case vir::Op::Iconst: {
        uint64_t x = static_cast<uint64_t>(in->c) << 32 | in->b;

        long long selected = 0;
        if (in->type == vir::Type::I32) {
            selected = static_cast<long long>(static_cast<int32_t>(x));
        } else {
            selected = static_cast<long long>(x);
        }
        snprintf(o, n, "%lld", selected);
        break;
    }
    case vir::Op::Fconst:
        snprintf(o, n, "bits:0x%llx",
                 static_cast<unsigned long long>(
                     static_cast<uint64_t>(in->c) << 32 | in->b));
        break;
    case vir::Op::Symaddr: {
        const char *selected_2 = nullptr;
        if (d->unit && in->a < d->unit->symbols.size()) {
            selected_2 = d->unit->symbols[in->a].name;
        } else {
            selected_2 = "?";
        }
        snprintf(o, n, "@%s", selected_2);
    } break;
    case vir::Op::Slotaddr:
        snprintf(o, n, "$%u", in->a);
        break;
    case vir::Op::Labeladdr:
        snprintf(o, n, "&b%u", in->a);
        break;
    default:
        snprintf(o, n, "?");
    }
}

static void alloc_print_location_name(char *o, size_t n, uint32_t l)
{
    if (l & vir::LOCATION_SLOT)
        snprintf(o, n, "ss%u", l & ~vir::LOCATION_SLOT);
    else
        vir::alloc_register_name(o, l);
}

/* a debug value's line (`  dbg N = ...`, D5a): no instruction, nothing allocated */
static bool alloc_print_is_debug_value(const char *line, size_t n)
{
    return n > 6 && memcmp(line, "  dbg ", 6) == 0;
}

static void alloc_print_column_pad(common::Buffer *b, size_t start, size_t col)
{
    size_t w = b->n - start;

    if (w < col)
        common::buffer_append(
            b, "                                                            ",
            col - w < 60 ? col - w : 60);
    else
        common::buffer_string_append(b, " ");
}

void alloc_print(common::Buffer *b, const vir::Unit *u, vir::Function *f,
                 const vir::Loops *lp, const vir::AllocOut *o)
{
    common::Buffer t = {.p = nullptr};
    vir::AllocPrinter d = {
        .buffer = b, .unit = u, .function = f, .out = o, .names = nullptr};
    uint32_t blk = vir::BLOCK_NONE, ins = 0, pos = 0, e = 0, nv = 0;
    std::array<char, 48> s1;
    std::array<char, 48> s2;
    std::array<char, 48> s3;

    d.names = static_cast<uint32_t *>(
        malloc(static_cast<size_t>(f->insn_count) * 4 + 4));
    if (!d.names)
        common::out_of_memory();
    for (const auto &block : f->blocks_range())
        for (uint32_t i = block.first; i < block.first + block.insn_count; i++)
            if (f->insns[i].type != vir::Type::Void)
                d.names[i] = nv++;
    vir::print_function(&t, u, f);
    for (size_t i = 0; i < t.n;) {
        size_t j = i, ls = 0;

        while (j < t.n && t.p[j] != '\n')
            j++;
        ls = b->n;
        common::buffer_append(b, t.p + i, j - i);
        if (j - i >= 2 && t.p[i] == 'b' && t.p[j - 1] == ':') {
            const vir::Block *k = nullptr;

            if (blk == vir::BLOCK_NONE) {
                blk = 0;
            } else {
                blk = blk + 1;
            }
            k = &f->blocks[blk];
            ins = k->first + k->parameter_count;
            pos = o->block_offsets[blk];
            e = o->block_offsets[f->block_count + 1 + blk];
            if (lp && lp->inner[blk] != vir::BLOCK_NONE &&
                lp->loops[lp->inner[blk]].head == blk) {
                vir::alloc_print_column_pad(b, ls, 40);
                common::buffer_format_append(b, "; loop to b%u depth %u",
                                             lp->loops[lp->inner[blk]].end,
                                             lp->loops[lp->inner[blk]].depth);
            }
            for (uint32_t q = 0; q < k->parameter_count; q++) {
                uint8_t r = o->operand_registers[pos++];
                uint32_t v = k->first + q;

                if (!q && !(lp && lp->inner[blk] != vir::BLOCK_NONE &&
                            lp->loops[lp->inner[blk]].head == blk))
                    vir::alloc_print_column_pad(b, ls, 40),
                        common::buffer_string_append(b, ";");
                else if (!q)
                    common::buffer_string_append(b, ";");
                vir::alloc_print_value_name(&d, s1.data(), sizeof(s1), v);
                if (r != vir::VirRegisterNone)
                    vir::alloc_register_name(s2.data(), r);
                else if (o->slot[v] != vir::BLOCK_NONE)
                    snprintf(s2.data(), sizeof(s2), "ss%u", o->slot[v]);
                else
                    strcpy(s2.data(), "-");
                const char *selected = nullptr;
                if (q) {
                    selected = ",";
                } else {
                    selected = "";
                }
                common::buffer_format_append(b, "%s %s %s", selected, s1.data(),
                                             s2.data());
            }
        } else if (blk != vir::BLOCK_NONE && j - i > 2 && t.p[i] == ' ' &&
                   !vir::alloc_print_is_debug_value(t.p + i, j - i) &&
                   ins < f->blocks[blk].first + f->blocks[blk].insn_count) {
            const vir::Insn *in = &f->insns[ins];
            vir::Insn x = *in;
            uint32_t *p = nullptr, n = 0;
            size_t mark = b->n, back = ls;

            /* the edits go before the line: move the line after them */
            {
                common::Buffer ed = {.p = nullptr};

                for (; e < o->block_offsets[f->block_count + 2 + blk] &&
                       o->edit[e].pos == ins;
                     e++) {
                    const vir::Edit *x2 = &o->edit[e];

                    vir::alloc_register_name(s1.data(), x2->dst);
                    vir::alloc_print_value_name(&d, s2.data(), sizeof(s2),
                                                x2->value);
                    const char *last = "";
                    if (x2->dies)
                        last = ", dies";
                    switch (x2->kind) {
                    case vir::VirEditReload:
                        common::buffer_format_append(
                            &ed, "  ; reload %s <- %s (ss%u)%s\n", s1.data(),
                            s2.data(), o->slot[x2->value], last);
                        break;
                    case vir::VirEditRematerialize:
                        common::buffer_format_append(
                            &ed, "  ; remat %s <- %s\n", s1.data(), s2.data());
                        break;
                    case vir::VirEditMove:
                        vir::alloc_register_name(s3.data(), x2->src);
                        common::buffer_format_append(
                            &ed, "  ; move %s <- %s (%s)\n", s1.data(),
                            s3.data(), s2.data());
                        break;
                    case vir::VirEditSwap:
                        common::buffer_string_append(&ed,
                                                     "  ; swap operands\n");
                        break;
                    case vir::VirEditStore:
                        vir::alloc_register_name(s3.data(), x2->src);
                        common::buffer_format_append(
                            &ed, "  ; store ss%u <- %s (%s)\n",
                            o->slot[x2->value], s3.data(), s2.data());
                        break;
                    }
                }
                if (ed.n) {
                    size_t ln = mark - back;
                    char *line = static_cast<char *>(malloc(ln + 1));

                    memcpy(line, b->p + back, ln);
                    b->n = back;
                    common::buffer_append(b, ed.p, ed.n);
                    ls = b->n;
                    common::buffer_append(b, line, ln);
                    free(line);
                    free(ed.p);
                }
            }
            vir::alloc_print_column_pad(b, ls, 40);
            common::buffer_string_append(b, ";");
            vir::OperandIterator it = vir::operand_iterator(f, &x, false);
            while ((p = vir::operand_iterator_next(&it))) {
                if (f->insns[*p].type == vir::Type::Multi)
                    continue;
                vir::alloc_register_name(s1.data(),
                                         o->operand_registers[pos++]);
                common::buffer_format_append(b, "%s %s", n++ ? "," : "",
                                             s1.data());
            }
            if (in->type != vir::Type::Void && in->type != vir::Type::Multi) {
                uint8_t r = o->operand_registers[pos++];

                vir::alloc_register_name(s1.data(), r);
                common::buffer_format_append(b, " -> %s", s1.data());
                if (o->slot[ins] != vir::BLOCK_NONE)
                    common::buffer_format_append(
                        b, o->spill_defined[ins] ? " [ss%u]" : " [ss%u later]",
                        o->slot[ins]);
            }
            ins++;
        }
        common::buffer_string_append(b, "\n");
        i = j + 1;
    }
    for (const auto &edge : common::vspan(o->edge, o->edge_count)) {
        const vir::AllocEdge *g = &edge;

        common::buffer_format_append(b, "; edge b%u.%u -> b%u:", g->from,
                                     g->successor_index, g->to);
        for (uint32_t m = 0; m < g->count; m++) {
            const vir::EdgeMove *mv = &o->move[g->first + m];

            vir::alloc_print_location_name(s1.data(), sizeof(s1), mv->dst);
            vir::alloc_print_value_name(&d, s3.data(), sizeof(s3), mv->value);
            if (mv->kind == vir::VirEditRematerialize) {
                const char *selected_2 = nullptr;
                if (m) {
                    selected_2 = ";";
                } else {
                    selected_2 = "";
                }
                common::buffer_format_append(b, "%s %s <- %s", selected_2,
                                             s1.data(), s3.data());
            } else {
                vir::alloc_print_location_name(s2.data(), sizeof(s2), mv->src);
                const char *selected_3 = nullptr;
                if (m) {
                    selected_3 = ";";
                } else {
                    selected_3 = "";
                }
                const char *selected_4 = nullptr;
                if (mv->kind == vir::VirEditExchange) {
                    selected_4 = "<->";
                } else {
                    selected_4 = "<-";
                }
                common::buffer_format_append(b, "%s %s %s %s (%s)", selected_3,
                                             s1.data(), selected_4, s2.data(),
                                             s3.data());
            }
        }
        common::buffer_string_append(b, "\n");
    }
    if (o->spill_count) {
        common::buffer_string_append(b, "; spill slots:");
        for (uint32_t s = 0; s < o->spill_count; s++) {
            common::buffer_format_append(b, " ss%u(%u):", s, o->slot_sizes[s]);
            for (uint32_t v = f->constant_count; v < f->insn_count; v++)
                if (f->insns[v].type != vir::Type::Void &&
                    f->insns[v].type != vir::Type::Multi && o->slot[v] == s)
                    common::buffer_format_append(b, " v%u", d.names[v]);
        }
        common::buffer_string_append(b, "\n");
    }
    if (o->callee[0] | o->callee[1]) {
        common::buffer_string_append(b, "; callee-saved:");
        for (uint32_t r = 0; r < 128; r++)
            if (o->callee[vir::register_class_of(r)] >>
                    vir::register_number(r) &
                1) {
                vir::alloc_register_name(s1.data(), r);
                common::buffer_format_append(b, " %s (b%u)", s1.data(),
                                             o->callee_first[r]);
            }
        common::buffer_string_append(b, "\n");
    }
    {
        const vir::AllocStatistics *s = &o->statistics;

        const char *selected_5 = nullptr;
        if (s->linear) {
            selected_5 = " linear";
        } else {
            selected_5 = "";
        }
        common::buffer_format_append(
            b,
            "; spills %u reloads %u remats %u moves %u swaps %u stores %u; "
            "edges %u: moves %u reloads %u remats %u stores %u xchg %u; slots "
            "%u callee %u%s\n",
            s->spills, s->reloads, s->remats, s->moves, s->swaps, s->stores,
            s->edges, s->edge_moves, s->edge_reloads,
            s->edge_rematerializations, s->edge_stores, s->exchanges, s->slots,
            s->callee, selected_5);
    }
    free(t.p);
    free(d.names);
}

} // namespace vir
