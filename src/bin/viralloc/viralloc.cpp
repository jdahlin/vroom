/*
 * viralloc: VIR register allocation on a text unit, with the synthetic target
 * (synthetic-target.cpp), checked by vir_alloc_check (SPEC-vir.md 15).
 *
 *   viralloc [options] FILE
 *     --regs N,M[,C,D]  N integer and M float registers, the top C and D callee-saved (default 6,4,2,1)
 *     --x86             x86-64's fixed registers and two-address operations
 *     --pool W          the live-in pool limit in words (smaller forces linear mode)
 *     --sweep           also allocate and check at every register count from the given one down
 *                       to the minimum, with and without --x86 and callee-saved registers
 *     --time R          allocate R times and print ns per instruction (sweeps 5+6, and the loops)
 *     --bless           rewrite the expected part of FILE
 *     --quiet           print nothing on success (the random tests)
 *     --mutate K        K times: allocate, corrupt one random thing (an operand or result
 *                       register, an edit, an edge move, a slot), run the checker; prints how
 *                       many it caught (a test of the checker; some mutations are harmless)
 *
 * `; MUTANTS: yes` (or --mutate): the mutants of viralloc_mutants_run, one place at a time
 * over the whole function, each of which the checker must catch; a miss fails the run.
 *
 * FILE is a unit, optionally followed by `; ---` and the expected output; directives in
 * the comments at the top: `; REGS: 4,2,1,0`, `; X86: yes`, `; POOL: 40`, `; SWEEP: yes`.
 * The unit is put in canonical form and verified.  Output: per function the
 * allocation (vir_alloc_print) and the checker's verdict; with --sweep one line
 * with the number of configurations checked.  Exit 0 when everything checks and
 * the output equals the expected part (when there is one), else 1.
 */
#include "port/clock.h"
#include <algorithm>
#include <array>
#include "common/cmdlib.h"
#include "port/command-line-help.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "common/buffer.h"
#include "common/span.h"

import vir;

namespace viralloc
{

static char *viralloc_file_read(const char *path, size_t *n)
{
    FILE *fp = fopen(path, "rb");
    char *b{};
    long sz{};

    if (!fp)
        return nullptr;
    fseek(fp, 0, SEEK_END);
    sz = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    b = static_cast<char *>(malloc(static_cast<size_t>(sz) + 1));
    if (!b || (sz > 0 && fread(b, 1, static_cast<size_t>(sz), fp) !=
                             static_cast<size_t>(sz))) {
        fclose(fp);
        free(b);
        return nullptr;
    }
    fclose(fp);
    b[sz] = 0;
    *n = static_cast<size_t>(sz);
    return b;
}

static size_t viralloc_separator_find(const char *s, size_t n)
{
    for (size_t i = 0; i < n;) {
        size_t e = i;

        while (e < n && s[e] != '\n')
            e++;
        if (e - i >= 5 && !memcmp(s + i, "; ---", 5))
            return i;
        i = e + 1;
    }
    return n;
}

static bool viralloc_registers_parse(const char *s, uint32_t *r)
{
    return sscanf(s, "%u,%u,%u,%u", &r[0], &r[1], &r[2], &r[3]) >= 2;
}

/* `; RETURNS_TWICE: yes`: the function calls a returns-twice function and the
 * allocator is told (private spill slots); `; RETURNS_TWICE: unprotected`: the
 * checker is told but the allocator is not, as a lowering that lost the option:
 * the check must then fail with the returns-twice rule */
static bool viralloc_returns_twice, viralloc_unprotected;

/* PLAN-debuginfo D5c: each variable's runs, `; dbg N: ins.k-ins.k LOCATION` (k: 0 before the
   edits, 1 the instruction, 2 after it) */
namespace
{
void viralloc_debug_locations_print(common::Buffer *out, vir::Function *f,
                                    const vir::TargetRegisters *regs,
                                    const vir::AllocOut *o)
{
    vir::DebugLocations d;

    vir::debug_locations_build(f, regs, o, &d);
    for (const auto &r : d.runs) {
        std::array<char, 16> where;

        switch (r.kind) {
        case vir::DebugLocation::Register:
            vir::alloc_register_name(where.data(), r.number);
            break;
        case vir::DebugLocation::Spill:
            snprintf(where.data(), where.size(), "ss%u", r.number);
            break;
        case vir::DebugLocation::Frame:
            snprintf(where.data(), where.size(), "mem $%u", r.number);
            break;
        default:
            snprintf(where.data(), where.size(), "const");
        }
        common::buffer_format_append(out, "; dbg %u: %u.%u-%u.%u %s\n",
                                     r.variable, r.start >> 2, r.start & 3,
                                     r.end >> 2, r.end & 3, where.data());
    }
    vir::debug_locations_free(&d);
}
} // namespace

/* an asm with more inputs than a constraint holds, which the compiler never builds; 0: none */
static uint32_t asm_over_limit(const vir::Function *f)
{
    for (uint32_t v = 0; v < f->insn_count; v++) {
        const vir::Insn *in = &f->insns[v];
        if ((in->op == vir::Op::Asm || in->op == vir::Op::Asmgoto) &&
            f->extra[in->b + 1] > vir::REGISTER_CONSTRAINT_MAX)
            return v;
    }
    return 0;
}

/* allocate and check one function with one configuration; 0 ok */
static uint32_t viralloc_function_allocate(vir::Function *f, const vir::Unit *u,
                                           const vir::Loops *lp, uint32_t *r,
                                           bool x86, uint64_t pool,
                                           common::Buffer *out, bool print)
{
    vir::SyntheticTarget t{};
    vir::AllocOut o{};
    vir::AllocOptions opt = {.pool = pool,
                             .private_spills = viralloc_returns_twice &&
                                               !viralloc_unprotected};
    std::array<char, 200> err;
    uint32_t nbad{};

    if (!vir::synth_init(&t, r[0], r[1], r[2], r[3], x86, err.data(),
                         sizeof(err))) {
        common::buffer_format_append(out, "viralloc: %s\n", err.data());
        return 1;
    }
    if (!vir::alloc(f, lp, &t.registers, &opt, &o)) {
        common::buffer_format_append(
            out, "; alloc @%s regs %u,%u,%u,%u%s: failed: %s\n",
            vir::function_name(u, f), r[0], r[1], r[2], r[3], x86 ? " x86" : "",
            o.error_message.data());
        return 1;
    }
    vir::dying_reloads_mark(f, &o);
    if (print) {
        common::buffer_format_append(out, "; alloc @%s regs %u,%u,%u,%u%s\n",
                                     vir::function_name(u, f), r[0], r[1], r[2],
                                     r[3], x86 ? " x86" : "");
        vir::alloc_print(out, u, f, lp, &o);
        viralloc_debug_locations_print(out, f, &t.registers, &o);
    }
    {
        common::Buffer m = {.p = nullptr};

        nbad =
            vir::alloc_check(f, &t.registers, &o, &m, viralloc_returns_twice);
        if (viralloc_unprotected) {
            bool caught = m.p && strstr(m.p, "returns-twice function");

            free(m.p);
            if (caught) {
                common::buffer_format_append(
                    out, "; unprotected: returns-twice rule fails the check\n");
                return 0;
            }
            common::buffer_format_append(
                out, "; unprotected: returns-twice rule NOT CAUGHT\n");
            return 1;
        }
        if (nbad) {
            if (!print) {
                common::buffer_format_append(
                    out, "; check @%s regs %u,%u,%u,%u%s pool %llu:\n",
                    vir::function_name(u, f), r[0], r[1], r[2], r[3],
                    x86 ? " x86" : "", static_cast<unsigned long long>(pool));
            }
            common::buffer_append(out, m.p, m.n);
        }
        free(m.p);
    }
    return nbad;
}

/*
 * Mutants of what the checker once took from the allocator (doc/PLAN-invariants.md IV1).  Each
 * breaks one thing that some path then reads, so a mutant the checker passes is a hole in it:
 *   result      a register is written before the `proj` that names the value in it
 *   parameter   ... before the `param`
 *   pad         ... before the landing pad, where the unwinder has left the values already
 *   edge        ... by a move on an invoke's normal edge, in front of its `proj`s
 *   moved       an edit or edge move names another value than the one it moves (lowering copies
 *               at the named value's width)
 *   slot        a spill slot is smaller than a value in it
 */
namespace
{
struct Mutants {
    vir::Function *function;
    const vir::TargetRegisters *registers;
    const vir::AllocOut *out; /* the allocation as made */
    common::Buffer *report;
    uint32_t tried, caught;
};

void mutant_check(Mutants *m, const vir::AllocOut *mutant)
{
    common::Buffer message = {.p = nullptr};

    m->tried++;
    if (vir::alloc_check(m->function, m->registers, mutant, &message, false))
        m->caught++;
    free(message.p);
}

template <class T> T *mutant_copy(const T *from, uint32_t count, uint32_t room)
{
    T *to = static_cast<T *>(
        malloc((static_cast<size_t>(count) + room) * sizeof(T)));

    if (!to)
        abort();
    if (count)
        memcpy(to, from, count * sizeof(T));
    return to;
}

uint8_t mutant_fixed_result(const Mutants *m, uint32_t v)
{
    vir::RegisterConstraint x = {};

    x = vir::fix_none();
    m->registers->fixed(m->function, v, &x, m->registers->context);
    return x.result;
}

/* another register of r's class */
uint8_t mutant_other_register(uint8_t r)
{
    if (vir::register_number(r))
        return static_cast<uint8_t>(r - 1);
    return static_cast<uint8_t>(r + 1);
}

/* register r written right before instruction i of block b, after its edits */
void mutant_write_before(Mutants *m, uint32_t b, uint32_t i, uint8_t r,
                         uint32_t v)
{
    vir::AllocOut o = *m->out;
    uint32_t nb = m->function->block_count;
    uint32_t at = o.block_offsets[nb + 1 + b];

    while (at < o.block_offsets[nb + 2 + b] && o.edit[at].pos <= i)
        at++;
    o.edit = mutant_copy(m->out->edit, o.edit_count, 1);
    o.block_offsets = mutant_copy(m->out->block_offsets, 2 * nb + 2, 0);
    memmove(o.edit + at + 1, o.edit + at,
            (o.edit_count - at) * sizeof(vir::Edit));
    o.edit[at] = {.pos = i,
                  .kind = vir::VirEditMove,
                  .dst = r,
                  .src = mutant_other_register(r),
                  .value = v};
    o.edit_count++;
    for (uint32_t k = nb + 2 + b; k <= 2 * nb + 1; k++)
        o.block_offsets[k]++;
    mutant_check(m, &o);
    free(o.edit);
    free(o.block_offsets);
}

/* register r written on block b's first edge, after its moves */
void mutant_write_on_edge(Mutants *m, uint32_t b, uint32_t to, uint8_t r,
                          uint32_t v)
{
    vir::AllocOut o = *m->out;
    uint32_t successor = o.slot_offsets[b], old = o.edge_indices[successor];
    uint32_t moves = 0;

    if (old != vir::BLOCK_NONE)
        moves = o.edge[old].count;
    o.edge = mutant_copy(m->out->edge, o.edge_count, 1);
    o.move = mutant_copy(m->out->move, o.move_count, moves + 1);
    o.edge_indices = mutant_copy(m->out->edge_indices,
                                 o.slot_offsets[m->function->block_count], 0);
    if (moves)
        memcpy(o.move + o.move_count, o.move + o.edge[old].first,
               moves * sizeof(vir::EdgeMove));
    o.move[o.move_count + moves] = {.dst = r,
                                    .src = mutant_other_register(r),
                                    .value = v,
                                    .kind = vir::VirEditMove};
    o.edge[o.edge_count] = {.from = b,
                            .to = to,
                            .successor_index = 0,
                            .first = o.move_count,
                            .count = moves + 1};
    o.edge_indices[successor] = o.edge_count++;
    o.move_count += moves + 1;
    mutant_check(m, &o);
    free(o.edge);
    free(o.move);
    free(o.edge_indices);
}

void mutant_kind_report(Mutants *m, const char *kind)
{
    if (m->tried)
        common::buffer_format_append(m->report, " %s %u/%u", kind, m->caught,
                                     m->tried);
}

void mutants_of_fixed_values(Mutants *m, vir::Op op, bool on_edge)
{
    const vir::Function *f = m->function;
    auto *uses = static_cast<uint8_t *>(calloc(f->insn_count + 1, 1));

    if (!uses)
        abort();
    vir::uses_count(f, uses);
    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block &k = f->blocks[b];

        for (uint32_t i = k.first; i < k.first + k.insn_count; i++) {
            const vir::Insn &in = f->insns[i];
            vir::Op named = in.op;
            uint32_t at = i;

            if (named == vir::Op::Proj)
                named = f->insns[in.a].op;
            else if (named != vir::Op::Param)
                continue;
            if (op == vir::Op::Proj) {
                if (in.op != vir::Op::Proj || named == vir::Op::Landingpad)
                    continue;
            } else if (named != op) {
                continue;
            }
            uint8_t r = mutant_fixed_result(m, i);

            if (!uses[i] || r == vir::VirRegisterNone)
                continue;
            if (named == vir::Op::Landingpad)
                at = in.a;
            if (on_edge)
                mutant_write_on_edge(m, f->extra[k.predecessor_first], b, r, i);
            else
                mutant_write_before(m, b, at, r, i);
        }
    }
    free(uses);
}

/* a value that is not v: another one of the function's */
uint32_t mutant_other_value(const vir::Function *f, uint32_t v)
{
    if (v != f->constant_count)
        return f->constant_count;
    return v + 1;
}

void mutants_of_moves(Mutants *m)
{
    vir::AllocOut o = *m->out;

    o.edit = mutant_copy(m->out->edit, o.edit_count, 1);
    for (uint32_t i = 0; i < o.edit_count; i++) {
        uint32_t v = o.edit[i].value;

        if (o.edit[i].kind != vir::VirEditMove)
            continue;
        o.edit[i].value = mutant_other_value(m->function, v);
        mutant_check(m, &o);
        o.edit[i].value = v;
    }
    free(o.edit);
    o.edit = m->out->edit;
    o.move = mutant_copy(m->out->move, o.move_count, 1);
    /* (by edge: a hoisted store leaves a move that no edge names) */
    for (const auto &edge : common::vspan(o.edge, o.edge_count))
        for (uint32_t i = edge.first; i < edge.first + edge.count; i++) {
            uint32_t v = o.move[i].value;

            if (o.move[i].kind != vir::VirEditMove)
                continue;
            o.move[i].value = mutant_other_value(m->function, v);
            mutant_check(m, &o);
            o.move[i].value = v;
        }
    free(o.move);
}

void mutants_of_slots(Mutants *m)
{
    vir::AllocOut o = *m->out;

    o.slot_sizes = mutant_copy(m->out->slot_sizes, o.spill_count, 1);
    for (uint32_t s = 0; s < o.spill_count; s++) {
        uint8_t size = o.slot_sizes[s];

        o.slot_sizes[s] = size / 2;
        mutant_check(m, &o);
        o.slot_sizes[s] = size;
    }
    free(o.slot_sizes);
}

/* a call's operand past the ones its constraint describes, in the register an
   earlier operand of the same value is in, not in its slot */
void mutants_of_rest(Mutants *m)
{
    vir::Function *f = m->function;
    vir::AllocOut o = *m->out;
    uint32_t last = o.block_offsets[f->block_count];

    o.operand_registers = mutant_copy(m->out->operand_registers, last, 1);
    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block &k = f->blocks[b];
        uint32_t at = o.block_offsets[b] + k.parameter_count;

        for (uint32_t i = k.first + k.parameter_count;
             i < k.first + k.insn_count; i++) {
            vir::Insn &in = f->insns[i];
            vir::RegisterConstraint fixed = {};
            std::array<uint32_t, vir::REGISTER_CONSTRAINT_MAX> placed{};
            uint32_t first = at, n = 0;

            fixed = vir::fix_none();
            m->registers->fixed(f, i, &fixed, m->registers->context);
            vir::OperandIterator it = vir::operand_iterator(f, &in, false);
            while (const uint32_t *p = vir::operand_iterator_next(&it)) {
                if (f->insns[*p].type == vir::Type::Multi)
                    continue;
                uint32_t j = n++;
                uint8_t &r = o.operand_registers[at++];
                if (j < fixed.operand_count) {
                    placed[j] = *p;
                    continue;
                }
                if (!(fixed.flags & vir::VirConstraintFlagRestMemory))
                    continue;
                for (uint32_t early = 0; early < fixed.operand_count; early++) {
                    uint8_t holds = o.operand_registers[first + early];
                    if (placed[early] != *p || holds == vir::VirRegisterNone)
                        continue;
                    uint8_t was = r;
                    r = holds;
                    mutant_check(m, &o);
                    r = was;
                    break;
                }
            }
            if (in.type != vir::Type::Void && in.type != vir::Type::Multi)
                at++;
        }
    }
    free(o.operand_registers);
}

/* every mutant of each kind; the number the checker passed */
uint32_t viralloc_mutants_run(vir::Function *f, const vir::Unit *u,
                              const vir::Loops *lp, const uint32_t *regs,
                              bool x86, uint64_t pool, common::Buffer *out)
{
    vir::SyntheticTarget t = {};
    vir::AllocOut o = {};
    vir::AllocOptions opt = {.pool = pool,
                             .private_spills = viralloc_returns_twice};
    std::array<char, 200> err = {};
    uint32_t missed = 0;

    if (!vir::synth_init(&t, regs[0], regs[1], regs[2], regs[3], x86,
                         err.data(), err.size()) ||
        !vir::alloc(f, lp, &t.registers, &opt, &o))
        return 1;
    common::buffer_format_append(out,
                                 "; mutants @%s:", vir::function_name(u, f));
    for (uint32_t kind = 0; kind < 7; kind++) {
        Mutants m = {.function = f,
                     .registers = &t.registers,
                     .out = &o,
                     .report = out,
                     .tried = 0,
                     .caught = 0};

        switch (kind) {
        case 0:
            mutants_of_fixed_values(&m, vir::Op::Proj, false);
            mutant_kind_report(&m, "result");
            break;
        case 1:
            mutants_of_fixed_values(&m, vir::Op::Param, false);
            mutant_kind_report(&m, "parameter");
            break;
        case 2:
            mutants_of_fixed_values(&m, vir::Op::Landingpad, false);
            mutant_kind_report(&m, "pad");
            break;
        case 3:
            mutants_of_fixed_values(&m, vir::Op::Invoke, true);
            mutant_kind_report(&m, "edge");
            break;
        case 4:
            mutants_of_moves(&m);
            mutant_kind_report(&m, "moved");
            break;
        default:
            mutants_of_slots(&m);
            mutant_kind_report(&m, "slot");
            break;
        case 6:
            mutants_of_rest(&m);
            mutant_kind_report(&m, "rest");
        }
        missed += m.tried - m.caught;
    }
    common::buffer_format_append(out, " caught\n");
    return missed;
}
} // namespace

static constexpr int OptRegs = 1, OptX86 = 2, OptSweep = 3, OptBless = 4,
                     OptQuiet = 5, OptPool = 6, OptMutate = 7, OptTime = 8;
static const auto viralloc_options = std::to_array<const common::CmdlibOption>(
    {{.id = OptRegs,
      .spelling = "--regs",
      .metavar = "N,M[,C,D]",
      .description = "Set register counts.",
      .attached = false},
     {.id = OptX86,
      .spelling = "--x86",
      .metavar = nullptr,
      .description = "Use the x86 register set.",
      .attached = false},
     {.id = OptSweep,
      .spelling = "--sweep",
      .metavar = nullptr,
      .description = "Check each register count.",
      .attached = false},
     {.id = OptBless,
      .spelling = "--bless",
      .metavar = nullptr,
      .description = "Update the expected dump.",
      .attached = false},
     {.id = OptQuiet,
      .spelling = "--quiet",
      .metavar = nullptr,
      .description = "Suppress the allocation dump.",
      .attached = false},
     {.id = OptPool,
      .spelling = "--pool",
      .metavar = "W",
      .description = "Set the allocation pool size.",
      .attached = false},
     {.id = OptMutate,
      .spelling = "--mutate",
      .metavar = "N",
      .description = "Run checker mutations.",
      .attached = false},
     {.id = OptTime,
      .spelling = "--time",
      .metavar = "N",
      .description = "Time repeated allocations.",
      .attached = false},
     {.id = 0,
      .spelling = nullptr,
      .metavar = nullptr,
      .description = nullptr,
      .attached = false}});

static uint32_t random_next(uint32_t *seed)
{
    *seed = *seed * 1103515245u + 12345u;
    return *seed >> 8;
}

static int run(int argc, char **argv)
{
    if (common::cmdlib_wants_help(argc, argv)) {
        port::cmdlib_print_help("Usage: viralloc [OPTIONS] FILE",
                                viralloc_options.data());
        return 0;
    }

    std::array<uint32_t, 4> regs = {6, 4, 2, 1};
    uint32_t nbad = 0;
    uint32_t rep = 0;
    uint32_t mut = 0;
    bool x86 = false, sweep = false, bless = false, quiet = false,
         mutants = false;
    uint64_t pool = 0;
    const char *path = nullptr;
    char *src{};
    size_t n{}, sep{};
    vir::Unit u;
    vir::ParseError perr{};
    common::Buffer out = {.p = nullptr};
    int rc = 1;

    for (int i = 1; i < argc; i++) {
        int option = common::cmdlib_match(viralloc_options.data(), argc - i,
                                          argv + i, nullptr);
        if (option == OptRegs) {
            if (!viralloc_registers_parse(argv[++i], regs.data()))
                goto usage;
        } else if (option == OptX86) {
            x86 = true;
        } else if (option == OptSweep) {
            sweep = true;
        } else if (option == OptBless) {
            bless = true;
        } else if (option == OptQuiet) {
            quiet = true;
        } else if (option == OptPool) {
            pool = strtoull(argv[++i], nullptr, 0);
        } else if (option == OptMutate) {
            mut = static_cast<uint32_t>(atoi(argv[++i]));
            mutants = true;
        } else if (option == OptTime) {
            rep = static_cast<uint32_t>(atoi(argv[++i]));
        } else if (argv[i][0] == '-' || path) {
            goto usage;
        } else {
            path = argv[i];
        }
    }
    if (!path)
        goto usage;
    src = viralloc_file_read(path, &n);
    if (!src) {
        fprintf(stderr, "viralloc: cannot read %s\n", path);
        return 2;
    }
    sep = viralloc_separator_find(src, n);
    for (size_t i = 0; i < sep;) {
        size_t e = i;

        while (e < sep && src[e] != '\n')
            e++;
        if (src[i] != ';' && e > i)
            break;
        if (!strncmp(src + i, "; REGS:", 7))
            viralloc_registers_parse(src + i + 7, regs.data());
        else if (!strncmp(src + i, "; X86: yes", 10))
            x86 = true;
        else if (!strncmp(src + i, "; RETURNS_TWICE: yes", 20))
            viralloc_returns_twice = true;
        else if (!strncmp(src + i, "; RETURNS_TWICE: unprotected", 28))
            viralloc_returns_twice = viralloc_unprotected = true;
        else if (!strncmp(src + i, "; SWEEP: yes", 12))
            sweep = true;
        else if (!strncmp(src + i, "; MUTANTS: yes", 14))
            mutants = true;
        else if (!strncmp(src + i, "; POOL:", 7))
            pool = strtoull(src + i + 7, nullptr, 0);
        i = e + 1;
    }
    vir::unit_init(&u);
    if (!vir::parse(&u, src, sep, &perr)) {
        common::buffer_format_append(&out, "%s:%u:%u: %s\n", path, perr.line,
                                     perr.col, perr.message.data());
        goto done;
    }
    for (uint32_t fi = 0; fi < u.functions.size(); fi++) {
        vir::Function f{};
        vir::Loops lp{};
        common::Buffer ver = {.p = nullptr};

        vir::function_load(&f, &u, fi);
        if (!vir::canon(&f)) {
            common::buffer_format_append(&out, "@%s: no canonical form\n",
                                         vir::function_name(&u, &f));
            nbad++;
            continue;
        }
        if (vir::verify(&f, &u, &ver, 10)) {
            common::buffer_append(&out, ver.p, ver.n);
            free(ver.p);
            nbad++;
            continue;
        }
        uint32_t wide = viralloc::asm_over_limit(&f);
        if (wide) {
            common::buffer_format_append(
                &out, "@%s: asm v%u has more than %u inputs\n",
                vir::function_name(&u, &f), wide, vir::REGISTER_CONSTRAINT_MAX);
            nbad++;
            continue;
        }
        if (!vir::loops_build(&f, &lp)) {
            common::buffer_format_append(&out, "@%s: no loops\n",
                                         vir::function_name(&u, &f));
            nbad++;
            continue;
        }
        nbad += viralloc_function_allocate(&f, &u, &lp, regs.data(), x86, pool,
                                           &out, !quiet);
        if (sweep) {
            uint32_t cnt = 0, fails = 0;

            for (uint32_t ni = regs[0]; ni >= 3; ni--)
                for (uint32_t nf = regs[1]; nf >= 2; nf--)
                    for (uint32_t cs = 0; cs < 3; cs++)
                        for (int xx = 0; xx < 2; xx++) {
                            std::array<uint32_t, 4> r = {
                                ni, nf,
                                cs == 0   ? 0
                                : cs == 1 ? (ni - 2 < 2 ? ni - 2 : 2)
                                          : ni - 2,
                                cs == 0   ? 0
                                : cs == 1 ? (nf - 2 < 1 ? nf - 2 : 1)
                                          : nf - 2};
                            uint32_t k = viralloc_function_allocate(
                                &f, &u, &lp, r.data(), xx, pool, &out, false);

                            cnt++;
                            fails += k != 0;
                            if (pool == 0 && !k) { /* linear mode too */
                                k = viralloc_function_allocate(
                                    &f, &u, &lp, r.data(), xx, 1, &out, false);
                                cnt++;
                                fails += k != 0;
                            }
                        }
            if (!quiet || fails)
                common::buffer_format_append(
                    &out, "; sweep @%s: %u configurations, %u failed\n",
                    vir::function_name(&u, &f), cnt, fails);
            nbad += fails;
        }
        if (mutants)
            nbad +=
                viralloc_mutants_run(&f, &u, &lp, regs.data(), x86, pool, &out);
        if (mut) {
            vir::SyntheticTarget t{};
            vir::AllocOut o{};
            vir::AllocOptions opt = {.pool = pool};
            std::array<char, 200> err;
            uint32_t caught = 0, tried = 0, seed = 12345;

            vir::synth_init(&t, regs[0], regs[1], regs[2], regs[3], x86,
                            err.data(), sizeof(err));
            for (uint32_t k = 0; k < mut; k++) {
                common::Buffer m = {.p = nullptr};
                uint32_t what{};

                if (!vir::alloc(&f, &lp, &t.registers, &opt, &o))
                    break;
                what = random_next(&seed) % 4;
                if (what == 0 && o.operand_register_count) {
                    uint32_t x = random_next(&seed) % o.operand_register_count;
                    uint8_t r = o.operand_registers[x];

                    if (r == vir::VirRegisterNone || r >= 128)
                        continue;
                    o.operand_registers[x] = vir::register_make(
                        vir::register_class_of(r),
                        (vir::register_number(r) + 1 + random_next(&seed) % 3) %
                            (vir::register_class_of(r) ? regs[1] : regs[0]));
                    if (o.operand_registers[x] == r)
                        continue;
                } else if (what == 1 && o.edit_count) {
                    vir::Edit *e = &o.edit[random_next(&seed) % o.edit_count];

                    if (e->kind == vir::VirEditSwap)
                        continue;
                    if (e->kind ==
                        vir::
                            VirEditStore) /* (its dst is unused: the register it stores from) */
                        e->src = vir::register_make(
                            vir::register_class_of(e->src),
                            (vir::register_number(e->src) + 1) %
                                (vir::register_class_of(e->src) ? regs[1]
                                                                : regs[0]));
                    else
                        e->dst = vir::register_make(
                            vir::register_class_of(e->dst),
                            (vir::register_number(e->dst) + 1) %
                                (vir::register_class_of(e->dst) ? regs[1]
                                                                : regs[0]));
                } else if (what == 2 && o.move_count) {
                    vir::EdgeMove *e =
                        &o.move[random_next(&seed) % o.move_count];

                    if (e->dst & vir::LOCATION_SLOT || e->dst >= 128)
                        continue;
                    e->dst = vir::register_make(
                        vir::register_class_of(e->dst),
                        (vir::register_number(e->dst) + 1) %
                            (vir::register_class_of(e->dst) ? regs[1]
                                                            : regs[0]));
                } else if (what == 3 && o.spill_count > 1) {
                    uint32_t v =
                        f.constant_count +
                        random_next(&seed) % (f.insn_count - f.constant_count);

                    if (o.slot[v] == vir::BLOCK_NONE)
                        continue;
                    o.slot[v] = (o.slot[v] + 1) % o.spill_count;
                } else {
                    continue;
                }
                tried++;
                if (vir::alloc_check(&f, &t.registers, &o, &m, false))
                    caught++;
                free(m.p);
            }
            common::buffer_format_append(
                &out, "; mutate @%s: %u mutations, %u caught\n",
                vir::function_name(&u, &f), tried, caught);
        }
        if (rep) {
            vir::SyntheticTarget t{};
            vir::AllocOut o{};
            vir::AllocOptions opt = {.pool = pool};
            std::array<char, 200> err;
            double t0{}, best = 1e30, bestl = 1e30;
            uint32_t nb = 0;

            vir::synth_init(&t, regs[0], regs[1], regs[2], regs[3], x86,
                            err.data(), sizeof(err));
            for (uint32_t k = 0; k < rep; k++) {
                t0 = port::clock_seconds();
                vir::loops_build(&f, &lp);
                double t1 = port::clock_seconds();

                vir::alloc(&f, &lp, &t.registers, &opt, &o);
                double t2 = port::clock_seconds();

                best = std::min(t2 - t1, best);
                bestl = std::min(t1 - t0, bestl);
            }
            for (const auto &block : f.blocks_range())
                nb += block.insn_count;
            fprintf(stderr,
                    "@%s: %u instructions, %u blocks, %u loops: alloc %.1f "
                    "ns/ins (%.3f ms), loops %.1f ns/ins%s\n",
                    vir::function_name(&u, &f), nb, f.block_count, lp.count,
                    best * 1e9 / nb, best * 1e3, bestl * 1e9 / nb,
                    o.statistics.linear ? " (linear)" : "");
        }
    }
    if (nbad) {
        rc = 1;
    } else {
        rc = 0;
    }
done:
    if (!quiet || rc)
        fwrite(out.p, 1, out.n, stdout);
    if (sep < n && !bless) {
        const char *exp = src + sep;

        while (*exp && *exp != '\n')
            exp++;
        if (*exp)
            exp++;
        if (strlen(exp) != out.n || memcmp(exp, out.p, out.n)) {
            if (!quiet)
                fprintf(stderr,
                        "viralloc: %s: output differs from the expected part\n",
                        path);
            rc = 1;
        }
    }
    if (bless) {
        FILE *fp = fopen(path, "wb");

        if (fp) {
            fwrite(src, 1, sep, fp);
            if (sep && src[sep - 1] != '\n')
                fputc('\n', fp);
            fputs("; ---\n", fp);
            fwrite(out.p, 1, out.n, fp);
            fclose(fp);
        }
    }
    vir::unit_free(&u);
    free(out.p);
    free(src);
    return rc;
usage:
    fprintf(stderr, "usage: viralloc [--regs N,M[,C,D]] [--x86] [--pool W] "
                    "[--sweep] [--time R] [--bless] [--quiet] FILE\n");
    return 2;
}

} // namespace viralloc

int main(int argc, char **argv)
{
    return viralloc::run(argc, argv);
}
