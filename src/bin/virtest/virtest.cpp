/*
 * virtest: parse a VIR unit, run the passes the file names (`canon` and the
 * registry's, vir/pass.h), verify after each, print (SPEC-vir.md 16, 17.1).
 *
 *   virtest [--no-verify] [--bless] [--passes A,B,...] FILE
 *   virtest --selftest		the builder API (construction, canon, uses, compact) and the editing layer (edit-test.cpp), not a file
 *
 * A test file is a unit with directives in comments at the top
 * (`; PASSES: canon,compact`), a line `; ---`, and the expected printed output.
 * --passes overrides the file's list (ad hoc runs, not for the suite).  After each pass the
 * function is verified (`@f bN.I: after PASS: RULE: message`) and the analyses its `keeps`
 * names are checked against a fresh computation; the first failure stops the function.
 * `; CHANGES: yes` appends `; pass NAME @f: changed, N instructions` (or `unchanged`) for each
 * pass of the registry and function, so that a test can state that nothing changed.
 * `; CHANGES: no`: it is an error if the last pass changes a function.
 * The unit is the text before that line.  Prints the unit (or the errors:
 * `file:line:col: message` for syntax, `@f bN.I: RULE: message` for the
 * verifier) on standard output and exits 0, or 1 on any error.  The printed
 * text is parsed and printed again and must be identical (11.1).
 * `; RUN: @f 1 2 ; @g -1` runs @f and @g in the interpreter after the passes, with those
 * argument pieces, and appends each log as comments (`; run @f 1 2: ok`, then its lines).
 * `; EQUIV: @f 1 2 ; ...` runs them before and after the passes: the logs must be equal
 * unless the run before is UB.
 * `; VERIFY: no` is --no-verify.  `; DOM:` appends each function's dominator tree (idom, preorder, subtree end) as comments.
 * --bless rewrites the part after `; ---` with what was printed.
 *
 *   virtest --equiv [--passes A,B,...] [--each] [--own-calls] [--seeds N] FILE...
 *   virtest --equiv-dump [--seeds N] FILE...
 *   virtest --rules
 *   virtest --loops
 *   virtest --dump FILE...
 *   virtest --run [--seed N] [--steps N] [--args X,Y,...] FILE
 *
 * --equiv runs each function of each file in the interpreter (vir/interpret.h) on N seeds
 * (default 4), runs the passes (default compact), runs it again and compares the logs
 * (SPEC-vir.md 13.9): a function is equal, differs (an error), has UB before the passes (not a
 * difference), or cannot be run (an instruction the interpreter lacks, too many steps).
 * --rules prints such a dump of made-up functions, for each rule of the simplifier (rule-units.cpp),
 * and compares their runs.
 * --equiv-dump reads what `v++ -fvir-dump-after=all` printed: each function's runs after
 * a row of the compiler's pass table are compared with those after the row before it.  A changed
 * function whose every run before was undefined or cannot be told is `not compared`.
 * --dump prints such a dump of the functions of a pass's own tests (test/vir/pass), for virprove.
 * --run prints each function's log, `; status` first; --args gives the argument pieces.
 */
#include "common/format.h"
#include <algorithm>
#include <array>
#include <string_view>
#include "common/cmdlib.h"
#include "port/command-line-help.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "common/buffer.h"
#include "common/fail.h"
#include "common/span.h"
#include "common/vector.h"
#include "virtest.h"
#include "binary-test.h"
#include "edit-test.h"
#include "gen-test.h"
#include "prediction-test.h"
#include "program-test.h"
#include "rule-units.h"

import vir;

namespace virtest
{

/* the streams of the call in progress (one per thread: run_to) */
static thread_local FILE *virtest_out = stdout, *virtest_err = stderr;

/* the unit's text in memory, for the call in progress (run_text): any path reads it */
/* --steps N: the interpreter's limit on instructions executed (the default is vir::RunOptions's) */
static thread_local uint64_t virtest_steps = 0;
static thread_local bool virtest_own_calls = false; /* --own-calls */
static thread_local const char *virtest_text = nullptr;
static thread_local size_t virtest_text_size = 0;

static thread_local bool virtest_diff_form =
    false; /* the file read last was in diff form (vir/diff-form.h) */

static char *virtest_file_read(const char *path, size_t *n)
{
    if (virtest_text) {
        char *copy = static_cast<char *>(malloc(virtest_text_size + 1));
        if (!copy)
            return nullptr;
        memcpy(copy, virtest_text, virtest_text_size);
        copy[virtest_text_size] = 0;
        *n = virtest_text_size;
        return vir::diff_form_expand(copy, n, &virtest_diff_form);
    }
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
    return vir::diff_form_expand(b, n, &virtest_diff_form);
}

/* the start of the line `; ---`, or n when there is none */
static size_t virtest_separator_find(const char *s, size_t n)
{
    for (size_t i = 0; i < n;) {
        size_t e = i;

        while (e < n && s[e] != '\n')
            e++;
        if (e - i >= 5 && !memcmp(s + i, "; ---", 5)) {
            size_t k = i + 5;

            while (k < e && (s[k] == ' ' || s[k] == '\r'))
                k++;
            if (k == e)
                return i;
        }
        i = e + 1;
    }
    return n;
}

/* the builder API (vir_function_begin, vir_constant_add, vir_insn_add, ... vir_canon, vir_uses_count): a function built in the
 * builder form, with a constant created inside a block, a nop, an unreachable block and an unused constant */
static int virtest_selftest()
{
    static constexpr std::string_view want =
        "func @f %s0 {\n"
        "b0:\n  v0:i64 = param 0.0\n  v1:i64 = add v0, 9 nsw\n  v2:i64 = add "
        "v1, 5\n  v3:i32 = icmp.slt v2, 7\n"
        "  brif v3, b2, b1\n"
        "b1:\n  ret v2\n"
        "b2:\n  ret v0\n"
        "}\n";
    int vir_alloc_check_failure_add = 0;
    vir::Unit u{};
    vir::Function f{};
    common::Buffer out = {.p = nullptr}, ver = {.p = nullptr};
    std::array<uint32_t, 5> sg = {
        vir::signature_header(1, false),
        vir::group_word0(vir::VirGroupReg, 1, vir::VirClassInt, 0, 0, 0, 0), 0,
        vir::group_word0(vir::VirGroupReg, 1, vir::VirClassInt, 0, 0, 0, 0), 0};
    uint32_t sym{};
    uint32_t p{};
    uint32_t c5{};
    uint32_t c9{};
    uint32_t c7{};
    uint32_t a{};
    uint32_t b{};
    uint32_t cond{};
    std::array<uint32_t, 2> l{};
    std::array<uint8_t, 64> cnt{};

#define VIRTEST_CHECK(c)                                                       \
    do {                                                                       \
        if (!(c)) {                                                            \
            fprintf(virtest_out, "selftest: line %d: %s\n", __LINE__, #c);     \
            vir_alloc_check_failure_add++;                                     \
        }                                                                      \
    } while (0)
    vir::unit_init(&u);
    u.version = 1;
    u.target = vir::Target::X8664linux;
    sym = vir::unit_symbol_intern(&u, "f", 1);
    u.symbols[sym].kind = vir::SymbolKind::Function;
    vir::unit_signature_words_intern(&u, sg.data(), 5);
    vir::function_begin(&f, vir::Target::X8664linux, sym, 0);
    VIRTEST_CHECK(!vir::is_failed());
    f.signature = vir::extra_add(&f, sg.data(), 5);
    VIRTEST_CHECK(
        vir::insn_add(&f, vir::Op::Nop, vir::Type::Void, 0, 0, 0, 0) == 0 &&
        vir::is_failed()); /* no block is open */
    vir::function_begin(&f, vir::Target::X8664linux, sym, 0);
    f.signature = vir::extra_add(&f, sg.data(), 5);
    VIRTEST_CHECK(!vir::is_failed() && f.signature == 1);
    vir::block_add(&f, 0);
    p = vir::insn_add(&f, vir::Op::Param, vir::Type::I64, 0, 0, 0, 0);
    c5 = vir::constant_add(&f, vir::Op::Iconst, vir::Type::I64, 0, 5, 0);
    VIRTEST_CHECK(vir::constant_add(&f, vir::Op::Iconst, vir::Type::I64, 0, 5,
                                    0) == c5); /* hash-consed (5.3) */
    VIRTEST_CHECK(vir::constant_add(&f, vir::Op::Iconst, vir::Type::I32, 0, 5,
                                    0) != c5); /* the type is part of the key */
    vir::insn_add(&f, vir::Op::Nop, vir::Type::Void, 0, 0, 0, 0);
    c9 = vir::constant_add(&f, vir::Op::Iconst, vir::Type::I64, 0, 9, 0);
    a = vir::insn_add(&f, vir::Op::Add, vir::Type::I64, vir::VirInsnFlagNsw, p,
                      c9, 0);
    c7 = vir::constant_add(&f, vir::Op::Iconst, vir::Type::I64, 0, 7, 0);
    b = vir::insn_add(&f, vir::Op::Add, vir::Type::I64, 0, a, c5, 0);
    cond = vir::insn_add(&f, vir::Op::Icmp, vir::Type::I32, 2, b, c7, 0);
    vir::insn_add(&f, vir::Op::Brif, vir::Type::Void, 0, cond, 3, 2);
    vir::block_add(&f, 0); /* b1: nothing reaches it */
    {
        uint32_t k =
            vir::constant_add(&f, vir::Op::Iconst, vir::Type::I64, 0, 1234, 0);

        l[0] = 1;
        l[1] = k;
        vir::insn_add(&f, vir::Op::Ret, vir::Type::Void, 0, 0, 0,
                      vir::extra_add(&f, l.data(), 2));
    }
    vir::block_add(&f, 0); /* b2 */
    l[1] = b;
    vir::insn_add(&f, vir::Op::Ret, vir::Type::Void, 0, 0, 0,
                  vir::extra_add(&f, l.data(), 2));
    vir::block_add(&f, 0); /* b3 */
    l[1] = p;
    vir::insn_add(&f, vir::Op::Ret, vir::Type::Void, 0, 0, 0,
                  vir::extra_add(&f, l.data(), 2));
    VIRTEST_CHECK(!vir::is_failed());
    VIRTEST_CHECK(f.constant_count == 0 &&
                  vir::verify(&f, &u, &ver, 5) >
                      0); /* the builder form is not the layout of 2.3 */
    ver.n = 0;
    VIRTEST_CHECK(vir::canon(&f));
    VIRTEST_CHECK(f.block_count == 3 &&
                  f.constant_count ==
                      4); /* 9, 5, 7 by first use; 5:i32 and 1234 are gone */
    VIRTEST_CHECK(vir::verify(&f, &u, &ver, 5) == 0);
    if (ver.n)
        fwrite(ver.p, 1, ver.n, virtest_out);
    vir::print_function(&out, &u, &f);
    VIRTEST_CHECK(out.n == want.size() && !memcmp(out.p, want.data(), out.n));
    if (out.n != want.size() || memcmp(out.p, want.data(), out.n))
        fprintf(virtest_out, "selftest: printed\n%.*s", static_cast<int>(out.n),
                out.p);
    VIRTEST_CHECK(f.insns[1].b == 9 && f.insns[2].b == 5 && f.insns[3].b == 7);
    VIRTEST_CHECK(
        vir::block_dominates(&f, 0, 1) && vir::block_dominates(&f, 0, 2) &&
        !vir::block_dominates(&f, 1, 2) && vir::block_dominates(&f, 1, 1));
    vir::uses_count(&f, cnt.data());
    VIRTEST_CHECK(cnt[4] == 2 && cnt[5] == 1 && cnt[6] == 2 && cnt[7] == 1 &&
                  cnt[1] == 1 && cnt[2] == 1 && cnt[3] == 1);
    /* Target-independent demand facts: a return's width must propagate through
	 * a loop parameter and its back edge. Constants/shift masks have no ABI. */
    vir::function_begin(&f, vir::Target::X8664linux, sym, 0);
    f.signature = vir::extra_add(&f, sg.data(), 5);
    vir::block_add(&f, 0);
    p = vir::insn_add(&f, vir::Op::Param, vir::Type::I64, 0, 0, 0, 0);
    a = vir::insn_add(&f, vir::Op::Trunc, vir::Type::I32, 0, p, 0, 0);
    b = vir::insn_add(&f, vir::Op::Ext, vir::Type::I64, 2 | vir::VirInsnFlagMs,
                      a, 0, 0);
    l[0] = b;
    vir::insn_add(&f, vir::Op::Br, vir::Type::Void, 0, 1, 0,
                  vir::extra_add(&f, l.data(), 1));
    vir::block_add(&f, 0);
    p = vir::insn_add(&f, vir::Op::Bparam, vir::Type::I64, 0, 0, 0, 0);
    a = vir::insn_add(&f, vir::Op::Trunc, vir::Type::I32, 0, p, 0, 0);
    c5 = vir::constant_add(&f, vir::Op::Iconst, vir::Type::I32, 0, 15, 0);
    c9 = vir::constant_add(&f, vir::Op::Iconst, vir::Type::I32, 0, 4, 0);
    b = vir::insn_add(&f, vir::Op::And, vir::Type::I32, 0, a, c5, 0);
    b = vir::insn_add(&f, vir::Op::Shl, vir::Type::I32, 0, b, c9, 0);
    cond = vir::insn_add(&f, vir::Op::Icmp, vir::Type::I32, 0, b, c5, 0);
    vir::insn_add(&f, vir::Op::Brif, vir::Type::Void, 0, cond, 2, 3);
    vir::block_add(&f, 0);
    l[0] = p;
    vir::insn_add(&f, vir::Op::Br, vir::Type::Void, 0, 1, 0,
                  vir::extra_add(&f, l.data(), 1));
    vir::block_add(&f, 0);
    l[0] = 1;
    l[1] = p;
    vir::insn_add(&f, vir::Op::Ret, vir::Type::Void, 0, 0, 0,
                  vir::extra_add(&f, l.data(), 2));
    VIRTEST_CHECK(vir::canon(&f) && f.insn_count < sizeof cnt);
    ver.n = 0;
    VIRTEST_CHECK(vir::verify(&f, &u, &ver, 5) == 0);
    vir::demand_low32_compute(&f, false, cnt.data());
    for (uint32_t i = f.constant_count; i < f.insn_count; i++) {
        if (f.insns[i].op == vir::Op::Bparam || f.insns[i].op == vir::Op::Ext)
            VIRTEST_CHECK(!cnt[i]);
        if (f.insns[i].op == vir::Op::Shl)
            VIRTEST_CHECK(vir::value_possible_bits(&f, i, 8) == 0xf0 &&
                          vir::value_possible_bits(&f, i, 0) == UINT32_MAX);
    }
    vir::demand_low32_compute(&f, true, cnt.data());
    for (uint32_t i = f.constant_count; i < f.insn_count; i++)
        if (f.insns[i].op == vir::Op::Bparam || f.insns[i].op == vir::Op::Ext)
            VIRTEST_CHECK(cnt[i]);
    /* The layout is a plan, including the entry guard; a reordered latch
	 * alone would add a jump on every entry into a short loop. */
    {
        std::array<uint32_t, 4> chase = {0, 1, 2, 3};
        std::array<uint32_t, 4> order;
        std::array<uint32_t, 4> position;
        std::array<uint32_t, 4> rotation;
        std::array<uint32_t, 4> path;
        vir::Loop loop = {
            .head = 1, .end = 2, .parent = vir::BLOCK_NONE, .depth = 1};
        vir::Loops lp = {.loops = &loop, .count = 1};
        vir::layout_order(&f, &lp, chase.data(), false, false, order.data(),
                          position.data(), rotation.data());
        VIRTEST_CHECK(order[0] == 0 && order[1] == 1 && order[2] == 2 &&
                      order[3] == 3);
        vir::layout_order(&f, &lp, chase.data(), true, false, order.data(),
                          position.data(), rotation.data());
        VIRTEST_CHECK(order[0] == 0 && order[1] == 2 && order[2] == 1 &&
                      order[3] == 3 && position[1] == 2);
        VIRTEST_CHECK(
            rotation[1] == 0 &&
            vir::layout_duplicate(&f, &lp, rotation.data(), 0, 1, 2, 0, true));
        VIRTEST_CHECK(
            !vir::layout_duplicate(&f, &lp, rotation.data(), 2, 1, 1, 0, true));
        VIRTEST_CHECK(
            !vir::layout_duplicate(&f, &lp, rotation.data(), 1, 1, 2, 0, true));
        VIRTEST_CHECK(
            !vir::layout_duplicate(&f, &lp, rotation.data(), 0, 1, 2, 8, true));
        VIRTEST_CHECK(
            vir::layout_duplicate(&f, &lp, rotation.data(), 0, 3, 1, 0, true));
        f.blocks[1].flags |= vir::VirBlockFlagAddr;
        vir::layout_order(&f, &lp, chase.data(), true, false, order.data(),
                          position.data(), rotation.data());
        VIRTEST_CHECK(order[1] == 1 && rotation[1] == vir::BLOCK_NONE);
        f.blocks[1].flags &= ~vir::VirBlockFlagAddr;
        std::array<uint32_t, 5> soff = {0, 1, 3, 4, 4};
        std::array<uint32_t, 4> eidx = {vir::BLOCK_NONE, vir::BLOCK_NONE,
                                        vir::BLOCK_NONE, vir::BLOCK_NONE};
        std::array<uint32_t, 10> boff{};
        vir::AllocOut o = {.block_offsets = boff.data(),
                           .edge_indices = eidx.data(),
                           .slot_offsets = soff.data()};
        vir::layout_chases_compute(&f, &o, chase.data(), path.data());
        VIRTEST_CHECK(chase[0] == 0 && chase[1] == 1 && chase[2] == 1 &&
                      chase[3] == 3);
        uint32_t branch = f.blocks[2].first;
        f.insns[branch].a = 2;
        vir::layout_chases_compute(&f, &o, chase.data(), path.data());
        VIRTEST_CHECK(chase[2] == 2);
        f.insns[branch].a = 1;
        boff[8] = boff[9] = 1;
        vir::layout_chases_compute(&f, &o, chase.data(), path.data());
        VIRTEST_CHECK(chase[2] == 2);
        boff[8] = boff[9] = 0;
        vir::AllocEdge edge = {.count = 1};
        o.edge = &edge;
        eidx[3] = 0;
        vir::layout_chases_compute(&f, &o, chase.data(), path.data());
        VIRTEST_CHECK(chase[2] == 2);
    }
    /* A loop's step goes in front of the header when a branch of the body skips to it, unless the
	 * source calls the skip unlikely. */
    {
        std::array<vir::Insn, 5> ins = {{{.op = vir::Op::Br, .a = 1},
                                         {.op = vir::Op::Brif, .b = 3, .c = 2},
                                         {.op = vir::Op::Brif, .b = 4, .c = 3},
                                         {.op = vir::Op::Brif, .b = 1, .c = 4},
                                         {.op = vir::Op::Ret}}};
        std::array<vir::Block, 5> blk = {{{.first = 0, .insn_count = 1},
                                          {.first = 1, .insn_count = 1},
                                          {.first = 2, .insn_count = 1},
                                          {.first = 3, .insn_count = 1},
                                          {.first = 4, .insn_count = 1}}};
        vir::Function skipping = {.insns = ins.data(), .blocks = blk.data()};
        skipping.insn_count = skipping.block_count = 5;
        std::array<uint32_t, 5> chase = {0, 1, 2, 3, 4}, order = {},
                                position = {}, rotation = {};
        vir::Loop loop = {
            .head = 1, .end = 3, .parent = vir::BLOCK_NONE, .depth = 1};
        vir::Loops lp = {.loops = &loop, .count = 1};
        vir::layout_order(&skipping, &lp, chase.data(), true, false,
                          order.data(), position.data(), rotation.data());
        VIRTEST_CHECK(order[0] == 0 && order[1] == 3 && order[2] == 1 &&
                      order[3] == 2 && order[4] == 4 && position[3] == 1);
        ins[1].flags = vir::VirInsnFlagUnlikely;
        vir::layout_order(&skipping, &lp, chase.data(), true, false,
                          order.data(), position.data(), rotation.data());
        VIRTEST_CHECK(order[1] == 1 && order[2] == 2 && order[3] == 3);
        ins[1].flags = 0;
        vir::layout_order(&skipping, &lp, chase.data(), false, false,
                          order.data(), position.data(), rotation.data());
        VIRTEST_CHECK(order[1] == 1 && order[2] == 2 && order[3] == 3);
    }
    /* A null pointer's way out stands behind the usual one (b1 and the return it shares, b2), but not
     * without `reorder`, nor where the source says that it is the usual one. */
    {
        std::array<vir::Insn, 7> ins = {
            {{.op = vir::Op::Iconst, .type = vir::Type::Ptr},
             {.op = vir::Op::Param, .type = vir::Type::Ptr},
             {.op = vir::Op::Icmp,
              .type = vir::Type::I32,
              .flags = std::to_underlying(vir::IntCondition::Eq),
              .a = 1,
              .b = 0},
             {.op = vir::Op::Brif, .a = 2, .b = 1, .c = 3},
             {.op = vir::Op::Br, .a = 2},
             {.op = vir::Op::Ret},
             {.op = vir::Op::Ret}}};
        std::array<vir::Block, 4> blk = {{{.first = 1, .insn_count = 3},
                                          {.first = 4, .insn_count = 1},
                                          {.first = 5, .insn_count = 1},
                                          {.first = 6, .insn_count = 1}}};
        std::array<uint32_t, 64> extra = {};
        vir::Function guarded = {
            .insns = ins.data(), .blocks = blk.data(), .extra = extra.data()};
        guarded.insn_count = 7;
        guarded.constant_count = 1;
        guarded.extra_count = 1;
        guarded.block_count = 4;
        std::array<uint32_t, 4> chase = {0, 1, 2, 3}, order = {}, position = {},
                                rotation = {};
        vir::Loops lp = {.loops = nullptr};
        VIRTEST_CHECK(vir::layout_order(&guarded, &lp, chase.data(), true, true,
                                        order.data(), position.data(),
                                        rotation.data()) == 2);
        VIRTEST_CHECK(order[1] == 3 && order[2] == 1 && order[3] == 2 &&
                      position[3] == 1);
        VIRTEST_CHECK(vir::layout_order(&guarded, &lp, chase.data(), true,
                                        false, order.data(), position.data(),
                                        rotation.data()) == 4);
        VIRTEST_CHECK(order[1] == 1 && order[2] == 2 && order[3] == 3);
        ins[3].flags = vir::VirInsnFlagLikely;
        VIRTEST_CHECK(vir::layout_order(&guarded, &lp, chase.data(), true, true,
                                        order.data(), position.data(),
                                        rotation.data()) == 4);
    }
    /* ARM's dispatch-latch rule is shared too: one plain operation and br. */
    {
        std::array<vir::Insn, 3> ins = {
            {{.op = vir::Op::Add}, {.op = vir::Op::Br}, {.op = vir::Op::Ret}}};
        std::array<vir::Block, 3> blk = {{{.first = 2, .insn_count = 1},
                                          {.first = 0, .insn_count = 2},
                                          {.first = 2, .insn_count = 1}}};
        vir::Function g = {.insns = ins.data(),
                           .insn_count = 3,
                           .blocks = blk.data(),
                           .block_count = 3};
        vir::Loops lp = {.loops = nullptr};
        std::array<uint32_t, 3> rotation = {vir::BLOCK_NONE, vir::BLOCK_NONE,
                                            vir::BLOCK_NONE};
        VIRTEST_CHECK(
            vir::layout_duplicate(&g, &lp, rotation.data(), 0, 1, 2, 0, true));
        VIRTEST_CHECK(!vir::layout_duplicate(&g, &lp, rotation.data(), 0, 1, 2,
                                             0, false));
        VIRTEST_CHECK(
            !vir::layout_duplicate(&g, &lp, rotation.data(), 0, 1, 2, 2, true));
        blk[0].flags = vir::VirBlockFlagCold;
        VIRTEST_CHECK(
            !vir::layout_duplicate(&g, &lp, rotation.data(), 0, 1, 2, 0, true));
        blk[0].flags = 0;
        blk[1].flags = vir::VirBlockFlagAddr;
        VIRTEST_CHECK(
            !vir::layout_duplicate(&g, &lp, rotation.data(), 0, 1, 2, 0, true));
        blk[1].flags = 0;
        /* (a computed goto's block, however deep and cold the jump to it) */
        ins[1].op = vir::Op::Ibr;
        blk[1].first = blk[1].insn_count = 1;
        VIRTEST_CHECK(
            vir::layout_duplicate(&g, &lp, rotation.data(), 0, 1, 2, 8, false));
        ins[1].op = vir::Op::Br;
        blk[1] = {.first = 0, .insn_count = 2};
        ins[0].op = vir::Op::Call;
        VIRTEST_CHECK(
            !vir::layout_duplicate(&g, &lp, rotation.data(), 0, 1, 2, 0, true));
    }
    /* No-overflow widening is a shared proof, independent of hardware scales. */
    {
        std::array<vir::Insn, 4> ins = {
            {{.op = vir::Op::Iconst, .type = vir::Type::I32, .b = 1},
             {.op = vir::Op::Param, .type = vir::Type::I32},
             {.op = vir::Op::Shl,
              .type = vir::Type::I32,
              .flags = vir::VirInsnFlagNsw,
              .a = 1,
              .b = 0},
             {.op = vir::Op::Ext,
              .type = vir::Type::I64,
              .flags = 2 | vir::VirInsnFlagMs,
              .a = 2}}};
        vir::Function g = {.insns = ins.data(), .insn_count = 4};
        unsigned shift = 99;
        VIRTEST_CHECK(vir::sign_extend_shift_match(&g, 2, &shift) &&
                      shift == 1);
        ins[2].flags = 0;
        VIRTEST_CHECK(!vir::sign_extend_shift_match(&g, 2, &shift));
        ins[2].flags = vir::VirInsnFlagNsw;
        ins[3].flags = 2;
        VIRTEST_CHECK(!vir::sign_extend_shift_match(&g, 2, &shift));
        ins[3].flags = 2 | vir::VirInsnFlagMs;
        ins[0].b = 32;
        VIRTEST_CHECK(!vir::sign_extend_shift_match(&g, 2, &shift));
        ins[0].b = 0;
        VIRTEST_CHECK(vir::sign_extend_shift_match(&g, 2, &shift) && !shift);
        VIRTEST_CHECK(
            !vir::sign_extend_shift_match(&g, 3, &shift) &&
            !vir::sign_extend_shift_match(&g, vir::BLOCK_NONE, &shift));
    }
    /* vir_function_compact: an instruction a pass made a nop and the constant only it used are dropped, the rest keeps its
	 * order and is renumbered (operands in a list too), the source location runs follow, the analyses stay valid */
    {
        static constexpr std::string_view cwant =
            "func @f %s0 {\n"
            "b0:\n  v0:i64 = param 0.0\n  v1:i64 = add "
            "v0, 5\n  v2:i64 = add v1, 5\n  ret v2\n"
            "}\n";
        uint32_t k5{}, k9{}, pp{}, a1{}, b1{}, c1{}, dropped{};
        vir::PassContext pc = {.budget = vir::VirPassBudget, .checked = true};
        std::array<char, 200> perr{};
        const vir::PassInfo *cp = vir::pass_find("compact", 7);

        vir::function_begin(&f, vir::Target::X8664linux, sym, 0);
        f.signature = vir::extra_add(&f, sg.data(), 5);
        vir::block_add(&f, 0);
        pp = vir::insn_add(&f, vir::Op::Param, vir::Type::I64, 0, 0, 0, 0);
        k5 = vir::constant_add(&f, vir::Op::Iconst, vir::Type::I64, 0, 5, 0);
        k9 = vir::constant_add(&f, vir::Op::Iconst, vir::Type::I64, 0, 9, 0);
        vir::location_add(&f, 10);
        a1 = vir::insn_add(&f, vir::Op::Add, vir::Type::I64, 0, pp, k5, 0);
        vir::location_add(&f, 20);
        b1 = vir::insn_add(&f, vir::Op::Add, vir::Type::I64, 0, a1, k9, 0);
        vir::location_add(&f, 30);
        c1 = vir::insn_add(&f, vir::Op::Add, vir::Type::I64, 0, b1, k5, 0);
        l[0] = 1;
        l[1] = c1;
        vir::insn_add(&f, vir::Op::Ret, vir::Type::Void, 0, 0, 0,
                      vir::extra_add(&f, l.data(), 2));
        VIRTEST_CHECK(vir::canon(&f) && f.constant_count == 3 &&
                      f.insn_count == 8 && f.location_count == 3);
        VIRTEST_CHECK(vir::function_compact(&f) == 0); /* nothing to drop */
        VIRTEST_CHECK(f.insn_count == 8 && f.constant_count == 3 &&
                      f.location_count == 3);
        VIRTEST_CHECK(vir::dominators_build(&f) &&
                      f.valid == (vir::VirValidCfg | vir::VirValidDom));
        /* a pass rewrites c to use a, and b becomes a nop */
        f.insns[6].a = 4;
        memset(&f.insns[5], 0, sizeof(vir::Insn));
        dropped = vir::function_compact(&f);
        VIRTEST_CHECK(dropped == 2 && f.insn_count == 6 &&
                      f.constant_count == 2); /* the nop and the constant 9 */
        VIRTEST_CHECK(f.valid == (vir::VirValidCfg | vir::VirValidDom) &&
                      f.blocks[0].first == 2 && f.blocks[0].insn_count == 4);
        VIRTEST_CHECK(f.insns[1].b == 5 && f.insns[3].a == 2 &&
                      f.insns[3].b == 1 && f.insns[4].a == 3 &&
                      f.insns[4].b == 1);
        VIRTEST_CHECK(f.extra[f.insns[5].c + 1] ==
                      4); /* the return list names the renumbered value */
        VIRTEST_CHECK(f.location_count == 2 && f.locations[0].first == 3 &&
                      f.locations[0].source_location == 10 &&
                      f.locations[1].first == 4 &&
                      f.locations[1].source_location ==
                          30); /* the run of b went with it */
        ver.n = 0;
        VIRTEST_CHECK(vir::verify(&f, &u, &ver, 5) == 0);
        if (ver.n)
            fwrite(ver.p, 1, ver.n, virtest_out);
        out.n = 0;
        vir::print_function(&out, &u, &f);
        VIRTEST_CHECK(out.n >= cwant.size() &&
                      !memcmp((char *)out.p + out.n - (cwant.size()),
                              cwant.data(), cwant.size()));
        VIRTEST_CHECK(vir::function_compact(&f) == 0);
        /* the registry's row, with the check of `keeps` */
        VIRTEST_CHECK(cp && cp->run &&
                      vir::pass_run(&f, cp, &pc, perr.data(), sizeof perr) ==
                          false &&
                      !perr[0]);
        VIRTEST_CHECK(vir::pass_find("no-such-pass", 12) == nullptr);
        /* a pass that claims it keeps the dominators and changes them is reported by name */
        {
            vir::PassInfo lie = {.name = "lie",
                                 .run = cp->run,
                                 .needs = 0,
                                 .keeps = vir::VirValidCfg | vir::VirValidDom,
                                 .flags = 0};

            f.blocks[0].preorder_last +=
                1; /* what a pass that moved a block without invalidating would leave */
            VIRTEST_CHECK(vir::dominators_build(&f) &&
                          f.valid == (vir::VirValidCfg | vir::VirValidDom));
            vir::pass_run(&f, &lie, &pc, perr.data(), sizeof perr);
            VIRTEST_CHECK(perr[0] && strstr(perr.data(), "dom"));
            f.blocks[0].preorder_last -= 1;
        }
    }
    /* the limit of the constant table: the 2^23+1st constant fails, and the next function starts clean */
    vir::function_begin(&f, vir::Target::X8664linux, sym, 0);
    for (uint32_t i = 0; i <= vir::MAX_CONST; i++)
        if (!vir::constant_add(&f, vir::Op::Iconst, vir::Type::I64, 0, i, 0))
            break;
    VIRTEST_CHECK(vir::is_failed());
    /* ... and building goes on as a front end does until it asks is_failed(): an operand that is
       the 0 a full table returned is no builder mistake (insn_add and emit check nothing then) */
    vir::block_add(&f, 0);
    VIRTEST_CHECK(vir::insn_add(&f, vir::Op::Add, vir::Type::I64, 0, 0, 0, 0) !=
                  0);
    VIRTEST_CHECK(vir::emit<vir::Op::Add>(&f, vir::Type::I64, 0,
                                          vir::TypedValue(0, vir::Type::I64),
                                          vir::TypedValue(0, vir::Type::I64))
                      .id == 0);
    vir::function_begin(&f, vir::Target::X8664linux, sym, 0);
    VIRTEST_CHECK(
        !vir::is_failed() &&
        vir::constant_add(&f, vir::Op::Iconst, vir::Type::I64, 0, 0, 0) == 1);
    /* insn_check: a call whose signature offset names no signature breaks A1 */
    vir::function_begin(&f, vir::Target::X8664linux, sym, 0);
    vir::block_add(&f, 0);
    {
        uint32_t none = 0,
                 target = vir::insn_add(&f, vir::Op::Param, vir::Type::Ptr, 0,
                                        0, 0, 0),
                 args = vir::extra_add(&f, &none, 1),
                 call = vir::insn_add(&f, vir::Op::Call, vir::Type::Void, 0,
                                      target, 0, args);
        VIRTEST_CHECK(call && !vir::insn_check(&f, call, nullptr));
    }
    /* a block takes 65 535 parameters; one more fails instead of wrapping the 16-bit count */
    vir::function_begin(&f, vir::Target::X8664linux, sym, 0);
    vir::block_add(&f, 0);
    for (uint32_t i = 0; i < vir::MAX_BPARAM; i++)
        vir::insn_add(&f, vir::Op::Bparam, vir::Type::I64, 0, 0, 0, 0);
    VIRTEST_CHECK(!vir::is_failed() &&
                  f.blocks[0].parameter_count == vir::MAX_BPARAM);
    VIRTEST_CHECK(
        vir::insn_add(&f, vir::Op::Bparam, vir::Type::I64, 0, 0, 0, 0) == 0 &&
        vir::is_failed() && f.blocks[0].parameter_count == vir::MAX_BPARAM);
    vir::function_begin(&f, vir::Target::X8664linux, sym, 0);
    VIRTEST_CHECK(!vir::is_failed());
#undef VIRTEST_CHECK
    vir::unit_free(&u);
    free(out.p);
    free(ver.p);
    vir_alloc_check_failure_add += virtest::binary_selftest();
    vir_alloc_check_failure_add += virtest::edit_selftest();
    vir_alloc_check_failure_add += virtest::gen_selftest();
    vir_alloc_check_failure_add += virtest::prediction_selftest();
    vir_alloc_check_failure_add += virtest::program_selftest();
    if (!vir_alloc_check_failure_add)
        fprintf(virtest_out, "selftest: ok\n");
    if (vir_alloc_check_failure_add) {
        return 1;
    }
    return 0;
}

/* the passes of a run, in order: canon, or a pass of the registry */
constexpr auto MAX_STEPS =
    256; /* (the compiler's order has more than a hundred) */
struct Step {
    const vir::PassInfo *pass; /* NULL: canon */
    bool splits;               /* ... and coroutine_split */
};

/* the names in s[0..n) (separated by commas, spaces or tabs) appended to steps; false (and a message in err) for an unknown one */
static bool add_steps(Step *steps, uint32_t *ns, const char *s, size_t n,
                      const char *path, common::Buffer *err)
{
    for (size_t i = 0; i < n;) {
        size_t e{};

        while (i < n &&
               (s[i] == ',' || s[i] == ' ' || s[i] == '\t' || s[i] == '\r'))
            i++;
        for (e = i; e < n && s[e] != ',' && s[e] != ' ' && s[e] != '\t' &&
                    s[e] != '\r';
             e++)
            ;
        if (e == i)
            break;
        if (*ns >= MAX_STEPS) {
            common::buffer_format_append(err, "%s: more than %d passes\n", path,
                                         MAX_STEPS);
            return false;
        }
        if (e - i == 5 && !memcmp(s + i, "canon", 5)) {
            steps[(*ns)++].pass = nullptr;
        } else if (std::string_view(s + i, e - i) == "coroutine-split") {
            steps[(*ns)++] = {.pass = nullptr, .splits = true};
        } else {
            const vir::PassInfo *p = vir::pass_find(s + i, e - i);
            uint32_t np{};
            const vir::PassInfo *all = vir::pass_list(&np);

            if (!p) {
                common::buffer_format_append(
                    err, "%s: unknown pass `%.*s` (passes: canon", path,
                    static_cast<int>(e - i), s + i);
                for (const auto &info : common::vspan(all, np))
                    common::buffer_format_append(err, " %s", info.name);
                common::buffer_string_append(err, ")\n");
                return false;
            }
            steps[(*ns)++].pass = p;
        }
        i = e;
    }
    return true;
}

namespace
{

/* f, canonical, without its suspends; what its frame is, as a comment */
bool split(const vir::Unit *u, vir::Function *f, common::Buffer *report)
{
    vir::CoroutineFrame frame{.size = 4, .align = 4};
    if (!vir::coroutine_split(f, frame))
        return false;
    common::buffer_format_append(
        report, "; coroutine @%s: a frame of %llu bytes, aligned to %u\n",
        vir::function_name(u, f), static_cast<unsigned long long>(frame.size),
        frame.align);
    return true;
}

} // namespace

/* the lines of a verifier report, each with `after PASS: ` inserted after its location (`@f bN.I: `) */
static void report_after(common::Buffer *dst, const char *pass,
                         const common::Buffer *rep)
{
    for (size_t i = 0; i < rep->n;) {
        size_t e = i, c{};

        while (e < rep->n && (static_cast<const char *>(rep->p))[e] != '\n')
            e++;
        /* the location ends at the first ": " */
        for (c = i;
             c + 1 < e && !((static_cast<const char *>(rep->p))[c] == ':' &&
                            (static_cast<const char *>(rep->p))[c + 1] == ' ');
             c++)
            ;
        if (c + 1 < e) {
            common::buffer_append(dst, rep->p, c + 2 - i);
            common::buffer_format_append(dst, "after %s: ", pass);
            common::buffer_append(
                dst, static_cast<const char *>(rep->p) + c + 2, e - c - 2);
        } else {
            common::buffer_append(dst, static_cast<const char *>(rep->p) + i,
                                  e - i);
        }
        common::buffer_string_append(dst, "\n");
        i = e + 1;
    }
}

static constexpr int OptNoVerify = 1, OptBless = 2, OptSelftest = 3,
                     OptPasses = 4, OptEquiv = 5, OptEquivDump = 6,
                     OptRules = 7, OptLoops = 8, OptDump = 9, OptRun = 10;
static constexpr auto virtest_options = std::to_array<common::CmdlibOption>(
    {{.id = OptNoVerify,
      .spelling = "--no-verify",
      .metavar = nullptr,
      .description = "Skip verification.",
      .attached = false},
     {.id = OptBless,
      .spelling = "--bless",
      .metavar = nullptr,
      .description = "Update the expected output.",
      .attached = false},
     {.id = OptSelftest,
      .spelling = "--selftest",
      .metavar = nullptr,
      .description = "Run the builder self-test.",
      .attached = false},
     {.id = OptPasses,
      .spelling = "--passes",
      .metavar = "A,B,...",
      .description = "Run the listed passes.",
      .attached = false},
     {.id = OptEquiv,
      .spelling = "--equiv",
      .metavar = nullptr,
      .description = "Run each function in the interpreter before and after "
                     "the passes and compare (FILE...; --seeds N).",
      .attached = false},
     {.id = OptEquivDump,
      .spelling = "--equiv-dump",
      .metavar = nullptr,
      .description = "The same from row to row of v++ -fvir-dump-after=all's "
                     "output (FILE...; --seeds N).",
      .attached = false},
     {.id = OptDump,
      .spelling = "--dump",
      .metavar = nullptr,
      .description = "Print each function of FILE... before and after each "
                     "pass its file names, as such a dump.",
      .attached = false},
     {.id = OptLoops,
      .spelling = "--loops",
      .metavar = nullptr,
      .description = "As --rules, small loops for the loop passes.",
      .attached = false},
     {.id = OptRules,
      .spelling = "--rules",
      .metavar = nullptr,
      .description = "Print small functions that the simplifier's rules "
                     "rewrite, before and after, as such a dump.",
      .attached = false},
     {.id = OptRun,
      .spelling = "--run",
      .metavar = nullptr,
      .description = "Run each function in the interpreter and print its log "
                     "(--args X,Y,... the argument pieces; --seed N).",
      .attached = false},
     {.id = 0,
      .spelling = nullptr,
      .metavar = nullptr,
      .description = nullptr,
      .attached = false}});

namespace
{

/* the runs a `; RUN:` or `; EQUIV:` line names: `@f ARG... ; @g ARG...` (ARG an integer,
   decimal or 0x hex, for each argument piece in order; a float piece takes its bits; a
   vector piece LO:HI) */
struct RunItem {
    std::array<char, 128> name;
    std::array<uint64_t, 16> args;
    std::array<uint64_t, 16> args_hi;
    uint32_t arg_count;
};
constexpr auto MAX_RUNS = 128;

/* one integer, the whole of s[0, n): decimal, or hex after 0x, with an optional sign */
bool number_parse(const char *s, size_t n, uint64_t *out)
{
    bool negative = false;
    unsigned base = 10;
    uint64_t x = 0;

    if (n && (s[0] == '-' || s[0] == '+')) {
        negative = s[0] == '-';
        s++;
        n--;
    }
    if (n > 2 && s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
        base = 16;
        s += 2;
        n -= 2;
    }
    if (!n)
        return false;
    for (size_t i = 0; i < n; i++) {
        const auto d = static_cast<unsigned>(common::hex_digit_value(s[i]));
        if (d >= base || x > (UINT64_MAX - d) / base)
            return false;
        x = x * base + d;
    }
    if (negative)
        x = 0 - x;
    *out = x;
    return true;
}

/* a piece, LO or LO:HI */
bool piece_parse(const char *s, size_t n, uint64_t *lo, uint64_t *hi)
{
    const char *colon = static_cast<const char *>(memchr(s, ':', n));

    *hi = 0;
    if (!colon)
        return number_parse(s, n, lo);
    return number_parse(s, static_cast<size_t>(colon - s), lo) &&
           number_parse(colon + 1, n - static_cast<size_t>(colon - s) - 1, hi);
}

/* the items of a line; *bad when an argument is not a number */
uint32_t run_items_parse(const char *s, size_t n, RunItem *items,
                         uint32_t count, bool *bad)
{
    size_t i = 0;

    for (;;) {
        while (i < n && (s[i] == ' ' || s[i] == '\t' || s[i] == ';'))
            i++;
        if (i >= n || s[i] == '\r')
            break;
        /* an item that does not start with @, or one more than the runs a file may name, is
           an error rather than left out */
        if (s[i] != '@' || count == MAX_RUNS) {
            *bad = true;
            break;
        }
        RunItem *it = &items[count];
        size_t e = ++i, k = 0;
        while (e < n && s[e] != ' ' && s[e] != ';' && s[e] != '\r')
            e++;
        for (; i < e && k + 1 < it->name.size(); i++)
            it->name[k++] = s[i];
        it->name[k] = 0;
        it->arg_count = 0;
        i = e;
        while (i < n && s[i] != ';' && s[i] != '\r') {
            if (s[i] == ' ' || s[i] == '\t') {
                i++;
                continue;
            }
            std::array<char, 32> word = {};
            size_t w = 0;
            while (i < n && s[i] != ' ' && s[i] != ';' && s[i] != '\r' &&
                   w + 1 < word.size())
                word[w++] = s[i++];
            if (it->arg_count == it->args.size()) {
                *bad = true;
                continue;
            }
            if (!piece_parse(word.data(), w, &it->args[it->arg_count],
                             &it->args_hi[it->arg_count]))
                *bad = true;
            it->arg_count++;
        }
        count++;
    }
    return count;
}

/* f in canonical form and accepted by the verifier, so that the interpreter runs only valid
   VIR; else why, in report (status Unsupported) */
bool interpretable(vir::Function *f, const vir::Unit *u, vir::RunReport *report)
{
    common::Buffer why = {.p = nullptr};
    bool ok = vir::canon(f);

    if (!ok)
        common::buffer_string_append(&why, "cannot be put in canonical form");
    else if (vir::verify(f, u, &why, 1))
        ok = false;
    if (!ok) {
        *report = {.status = vir::RunStatus::Unsupported};
        snprintf(report->message.data(), report->message.size(),
                 "not valid VIR: %.*s", static_cast<int>(why.n), why.p);
        for (char &ch : report->message)
            if (ch == '\n')
                ch = ' ';
    }
    free(why.p);
    return ok;
}

/* runs item in u's function of that name; false if there is none */
bool run_item(const vir::Unit *u, const RunItem &item, common::Buffer *log,
              vir::RunReport *report)
{
    for (uint32_t i = 0; i < u->functions.size(); i++) {
        vir::Function f{};

        vir::function_load(&f, u, i);
        if (strcmp(vir::function_name(u, &f), item.name.data()))
            continue;
        if (!interpretable(&f, u, report))
            return true;
        vir::RunOptions o;
        if (virtest_steps)
            o.steps = virtest_steps;
        o.args = item.args.data();
        o.args_hi = item.args_hi.data();
        o.arg_count = item.arg_count;
        *report = vir::run(&f, u, o, log);
        return true;
    }
    return false;
}

/* item and its run as comment lines */
void run_item_print(common::Buffer *out, const RunItem &item,
                    const vir::RunReport &r, const common::Buffer &log)
{
    common::buffer_format_append(out, "; run @%s", item.name.data());
    for (uint32_t k = 0; k < item.arg_count; k++) {
        auto x = static_cast<int64_t>(item.args[k]);
        if (x >= -0xffff && x <= 0xffff)
            common::buffer_format_append(out, " %lld",
                                         static_cast<long long>(x));
        else
            common::buffer_format_append(
                out, " 0x%llx", static_cast<unsigned long long>(item.args[k]));
    }
    common::buffer_format_append(out, ": %s", vir::run_status_name(r.status));
    if (r.outside)
        common::buffer_string_append(out, ", outside");
    if (r.addresses)
        common::buffer_string_append(out, ", addresses");
    if (r.unwritten)
        common::buffer_string_append(out, ", unwritten");
    if (r.message[0])
        common::buffer_format_append(out, ": %s", r.message.data());
    common::buffer_string_append(out, "\n");
    for (size_t i = 0; i < log.n;) {
        size_t e = i;
        while (e < log.n && log.p[e] != '\n')
            e++;
        common::buffer_format_append(out, ";   %.*s\n", static_cast<int>(e - i),
                                     log.p + i);
        i = e + 1;
    }
}

constexpr uint32_t RUNS_MAX = 64;

/* the runs of f on seeds 1..n: logs[s] and statuses[s] */
struct Runs {
    std::array<common::Buffer, RUNS_MAX> logs;
    std::array<vir::RunReport, RUNS_MAX> reports;
    /* per seed: a run that read unwritten bytes logged otherwise with other ones */
    std::array<bool, RUNS_MAX> fill_dependent;
    /* ... and had undefined behaviour with them */
    std::array<bool, RUNS_MAX> fill_ub;
    uint32_t n;
};

void runs_make(Runs *r, const vir::Function *f, const vir::Unit *u, uint32_t n,
               const uint32_t *symbol_numbers = nullptr,
               const uint32_t *slot_numbers = nullptr,
               const bool *constant_symbols = nullptr, bool own_calls = false)
{
    r->n = n;
    for (uint32_t s = 0; s < n; s++) {
        vir::RunOptions o;
        if (virtest_steps)
            o.steps = virtest_steps;
        o.seed = s + 1;
        o.symbol_numbers = symbol_numbers;
        o.slot_numbers = slot_numbers;
        o.check_based = !slot_numbers;
        o.any_result_slot = slot_numbers;
        o.constant_symbols = constant_symbols;
        o.runs_itself = virtest_own_calls || own_calls;
        o.one_nan = true;
        /* (a dump's: three runs of four in small numbers, in words of 8, 4 and 8 bytes) */
        if (slot_numbers && s % 4)
            o.small_word = 8;
        if (slot_numbers && s % 4 == 2)
            o.small_word = 4;
        r->logs[s] = {.p = nullptr};
        r->reports[s] = vir::run(f, u, o, &r->logs[s]);
        r->fill_dependent[s] = r->fill_ub[s] = false;
        if (!r->reports[s].unwritten)
            continue;
        for (bool zero : {false, true}) {
            common::Buffer other = {.p = nullptr};
            o.unwritten_seed = ~o.seed;
            o.unwritten_zero = zero;
            vir::RunReport again = vir::run(f, u, o, &other);
            if (again.status == vir::RunStatus::Ub)
                r->fill_ub[s] = true;
            if (again.status != r->reports[s].status ||
                other.n != r->logs[s].n ||
                memcmp(other.p, r->logs[s].p, other.n))
                r->fill_dependent[s] = true;
            free(other.p);
        }
    }
}

void runs_free(Runs *r)
{
    for (uint32_t s = 0; s < r->n; s++)
        free(r->logs[s].p);
}

/* a is how b begins */
bool log_prefix(const common::Buffer &a, const common::Buffer &b)
{
    return !a.n || (a.n <= b.n && !memcmp(a.p, b.p, a.n));
}

/* the calls in a log that a pass may do away with and the interpreter cannot follow: of the library functions
   the simplifier evaluates (codegen/vir/simplify.cpp), which it replaces by the result or by stores where the
   interpreter's stub returns something else, and a dump does not hold the string literals they read; and those
   that allocate, which unused-allocations leaves out with what is written there.  A change in the number of any
   cannot be compared (one gone, the program runs on to another) */
constexpr std::array REPLACEABLE = {"strlen(", "strcpy(", "strcmp(", "memcmp(",
                                    "malloc(", "calloc(", "free(",   "_Znw",
                                    "_Zna",    "_Zdl",    "_Zda"};
using ReplaceableCalls = std::array<uint32_t, REPLACEABLE.size()>;

/* a log's calls of the functions whose name and `(` begin so */
uint32_t calls_count(const common::Buffer &log, const char *begin)
{
    std::array<char, 176> call{};
    const auto length = static_cast<size_t>(
        snprintf(call.data(), call.size(), "call @%s", begin));
    uint32_t count = 0;
    for (size_t i = 0; i + length < log.n; i++)
        if ((!i || log.p[i - 1] == '\n') &&
            !memcmp(log.p + i, call.data(), length))
            count++;
    return count;
}

ReplaceableCalls replaceable_calls(const common::Buffer &log)
{
    ReplaceableCalls count = {};
    for (size_t k = 0; k < count.size(); k++)
        count[k] = calls_count(log, REPLACEABLE[k]);
    return count;
}

/* the verdict on a function's runs before and after, and the seed it is of.  Every seed: a difference on
   any wins; else equal if some seed showed it; else the first seed's reason why none could (UB before,
   unsupported, timeout) */
const char *runs_compare(const Runs &before, const Runs &after, uint32_t seeds,
                         uint32_t *at, bool compiler_data = false,
                         bool of_dump = false)
{
    const char *verdict = nullptr, *inconclusive = nullptr;
    uint32_t first = 0;
    for (uint32_t s = 0; s < seeds; s++) {
        const vir::RunReport &b = before.reports[s], &a = after.reports[s];
        const char *why = nullptr;

        /* (before the pass alone: one that drops a slot still in use differs) */
        if (b.status == vir::RunStatus::Ub || b.past_slots) {
            why = "ub";
        } else if (b.status == vir::RunStatus::Unsupported ||
                   a.status == vir::RunStatus::Unsupported) {
            why = "unsupported";
        } else if (b.status == vir::RunStatus::Timeout ||
                   (a.status == vir::RunStatus::Timeout &&
                    b.steps >= a.steps / 8)) {
            /* (a function that ended in an eighth of the steps and no longer ends: a difference) */
            why = "timeout";
        }
        if (why) {
            if (!inconclusive) {
                inconclusive = why;
                first = s;
            }
            continue;
        }
        if (a.status != b.status || before.logs[s].n != after.logs[s].n ||
            memcmp(before.logs[s].p, after.logs[s].p, before.logs[s].n)) {
            /* (a run whose log depends on bytes nothing wrote saw values a pass may
               choose otherwise, SPEC 6.1: not a difference of the pass's; an unwritten
               read the log does not depend on excuses nothing; nor undefined
               behaviour that comes before any other value was seen) */
            if (before.fill_dependent[s] &&
                (a.status == b.status ||
                 (a.status == vir::RunStatus::Ub &&
                  (before.fill_ub[s] ||
                   !log_prefix(after.logs[s], before.logs[s]))))) {
                if (!inconclusive) {
                    inconclusive = "unwritten";
                    first = s;
                }
                continue;
            }
            /* (compiler_data: the pass rewrote by a constant symbol's contents, which the
               compiler told it and the interpreter does not have) */
            if (b.literal || (compiler_data && b.symbols)) {
                if (!inconclusive) {
                    inconclusive = "unsupported";
                    first = s;
                }
                continue;
            }
            /* (of a dump: such a call left out.  This run does not tell, the others do) */
            if (of_dump && replaceable_calls(before.logs[s]) !=
                               replaceable_calls(after.logs[s])) {
                if (!inconclusive) {
                    inconclusive = "unsupported";
                    first = s;
                }
                continue;
            }
            verdict = "differ";
            *at = s;
            break;
        }
        if (!verdict) {
            verdict = "equal";
            *at = s;
        }
    }
    if (!verdict) {
        verdict = inconclusive;
        *at = first;
    }
    return verdict;
}

void runs_print(const Runs &before, const Runs &after, uint32_t at)
{
    fprintf(virtest_out, "--- before (%s)\n%.*s--- after (%s)\n%.*s",
            vir::run_status_name(before.reports[at].status),
            static_cast<int>(before.logs[at].n), before.logs[at].p,
            vir::run_status_name(after.reports[at].status),
            static_cast<int>(after.logs[at].n), after.logs[at].p);
}

constexpr const char *SLOTS_LINE = "; slots";

/* a function's slots with the numbers its dump gives them */
struct NumberedSlots {
    std::array<vir::Slot, 64> slots;
    std::array<uint32_t, 64> numbers;
    uint32_t count, next;
};

/* The `; slots N...` line of f, whose slots were `known` before the pass: it keeps their order when it drops some, and one
   it made gets a number of its own.  False: too many. */
bool slots_line_append(common::Buffer *out, const vir::Function *f,
                       NumberedSlots *known)
{
    const NumberedSlots were = *known;
    uint32_t at = 0;

    if (f->slot_count > known->slots.size())
        return false;
    known->count = f->slot_count;
    common::buffer_string_append(out, SLOTS_LINE);
    for (uint32_t i = 0; i < f->slot_count; i++) {
        const vir::Slot &slot = f->slot[i];
        uint32_t k = at;
        while (k < were.count && (were.slots[k].size != slot.size ||
                                  were.slots[k].hint != slot.hint))
            k++;
        known->slots[i] = slot;
        if (k < were.count) {
            known->numbers[i] = were.numbers[k];
            at = k + 1;
        } else {
            known->numbers[i] = ++known->next;
        }
        common::buffer_format_append(out, " %u", known->numbers[i]);
    }
    common::buffer_string_append(out, "\n");
    return true;
}

/* function i of the unit printed as a unit of its own */
void print_one_function(common::Buffer *out, const vir::Unit &unit, uint32_t i)
{
    common::Owned<common::vector<vir::Function>> function;
    common::Owned<common::vector<uint32_t>> symbol;
    function.push_back(unit.functions[i]);
    symbol.push_back(unit.function_symbols[i]);
    vir::Unit one = unit;
    one.functions = function;
    one.function_symbols = symbol;
    vir::print_unit(out, &one);
}

/* one file of --dump: each function before and after each pass of the file's `; PASSES:` that changes it, in the form of
   `v++ -fvir-dump-after=all`.  False: it cannot be read, or a pass fails. */
bool virtest_dump_file(const char *path)
{
    size_t n{};
    char *src = virtest_file_read(path, &n);
    vir::Unit u = {.version = 0};
    vir::ParseError err{};
    std::array<Step, MAX_STEPS> steps{};
    uint32_t nsteps = 0;
    common::Buffer message = {.p = nullptr};
    const char *name = path;
    bool ok = src != nullptr;

    for (const char *slash = path; (slash = strchr(slash, '/')) != nullptr;)
        name = ++slash;
    vir::unit_init(&u);
    if (ok) {
        const size_t end = virtest_separator_find(src, n);
        const char *passes = strstr(src, "; PASSES:");
        if (passes && passes < src + end)
            ok = add_steps(steps.data(), &nsteps, passes + 9,
                           strcspn(passes + 9, "\r\n"), path, &message);
        ok = ok && vir::parse(&u, src, end, &err);
    }
    if (!ok)
        fprintf(virtest_err, "virtest: %s: cannot be read %.*s\n", path,
                static_cast<int>(message.n), message.p);
    for (uint32_t i = 0; ok && i < u.functions.size(); i++) {
        vir::Function f{};
        NumberedSlots slots = {};

        vir::function_load(&f, &u, i);
        for (const auto &step : common::vspan(steps.data(), nsteps)) {
            common::Buffer before = {.p = nullptr}, after = {.p = nullptr};
            vir::PassContext context = {.unit = &u,
                                        .budget = vir::VirPassBudget,
                                        .checked = true,
                                        .vector_bytes = 32,
                                        .simplifies_after = true};
            std::array<char, 200> why = {};
            if (!step.pass) {
                ok = vir::canon(&f);
                vir::function_store(&u, i, &f);
                if (ok)
                    continue;
                break;
            }
            ok = slots_line_append(&before, &f, &slots);
            print_one_function(&before, u, i);
            vir::function_load(&f, &u, i);
            const bool changed =
                vir::pass_run(&f, step.pass, &context, why.data(), why.size());
            ok = ok && !why[0];
            vir::function_store(&u, i, &f);
            ok = ok && slots_line_append(&after, &f, &slots);
            print_one_function(&after, u, i);
            vir::function_load(&f, &u, i);
            if (ok && changed) {
                const char *function = vir::function_name(&u, &f);
                fprintf(virtest_out,
                        "; function %s.%s after canon\n%.*s\n"
                        "; function %s.%s after %s\n%.*s\n",
                        name, function, static_cast<int>(before.n), before.p,
                        name, function, step.pass->name,
                        static_cast<int>(after.n), after.p);
            }
            free(before.p);
            free(after.p);
            if (!ok)
                break;
        }
        if (!ok)
            fprintf(virtest_err, "virtest: %s: a pass failed\n", path);
    }
    free(message.p);
    vir::unit_free(&u);
    free(src);
    return ok;
}

struct EquivCounts {
    uint32_t functions, equal, differ, unwritten, ub, unsupported, timeout,
        failed;
};

/* the first difference between f's runs as given and those after some of the passes, printed; whether there is one */
bool step_differs(const char *path, const vir::Function *f, const vir::Unit *u,
                  const char *step_name, const Runs &before, uint32_t seeds)
{
    Runs after{};
    uint32_t at = 0;
    runs_make(&after, f, u, seeds);
    const bool differs =
        !strcmp(runs_compare(before, after, seeds, &at), "differ");
    if (differs) {
        fprintf(virtest_out, "%s: @%s: after %s: differs (seed %u) %s\n", path,
                vir::function_name(u, f), step_name, at + 1,
                after.reports[at].message.data());
        runs_print(before, after, at);
    }
    runs_free(&after);
    return differs;
}

/* one file of --equiv; `each`: compared after each pass that changes a function (changes: how many it did, by
   place in the list), so that a difference names its pass */
void virtest_equiv_file(const char *path, const char *passes, uint32_t seeds,
                        bool verbose, bool each, uint32_t *changes,
                        EquivCounts *k)
{
    size_t n{};
    char *src = virtest_file_read(path, &n);
    vir::Unit u = {.version = 0};
    vir::ParseError err{};
    std::array<Step, MAX_STEPS> steps{};
    uint32_t nsteps = 0;
    common::Buffer msg = {.p = nullptr};

    if (!src) {
        fprintf(virtest_out, "%s: cannot read\n", path);
        k->failed++;
        return;
    }
    if (!add_steps(steps.data(), &nsteps, passes, strlen(passes), "--passes",
                   &msg)) {
        fprintf(virtest_out, "%.*s", static_cast<int>(msg.n), msg.p);
        k->failed++;
        free(msg.p);
        free(src);
        return;
    }
    vir::unit_init(&u);
    if (!vir::parse(&u, src, virtest_separator_find(src, n), &err)) {
        fprintf(virtest_out, "%s:%u:%u: %s\n", path, err.line, err.col,
                err.message.data());
        k->failed++;
        vir::unit_free(&u);
        free(src);
        return;
    }
    /* The passes on every function first, alone: one the passes leave as it was runs the same before and
       after (the interpreter is deterministic), so there is nothing to compare.  The unit is parsed again
       for the functions that did change. */
    bool *unchanged = static_cast<bool *>(calloc(u.functions.size() + 1, 1));
    for (uint32_t i = 0; i < u.functions.size(); i++) {
        vir::Function g{};
        vir::function_load(&g, &u, i);
        vir::RunReport invalid{};
        if (!interpretable(&g, &u, &invalid))
            continue;
        common::Buffer was = {.p = nullptr}, now = {.p = nullptr};
        bool quiet = true;
        vir::print_function(&was, &u, &g);
        for (const auto &entry : common::vspan(steps.data(), nsteps)) {
            if (!entry.pass) {
                quiet = vir::canon(&g);
            } else {
                vir::PassContext ctx = {.unit = &u,
                                        .budget = vir::VirPassBudget,
                                        .checked = true,
                                        .vector_bytes = 32,
                                        .simplifies_after = true};
                std::array<char, 200> why = {};
                vir::pass_run(&g, entry.pass, &ctx, why.data(), why.size());
                quiet = !why[0];
            }
            if (!quiet)
                break;
        }
        if (quiet)
            vir::print_function(&now, &u, &g);
        unchanged[i] = quiet && was.n == now.n && !memcmp(was.p, now.p, was.n);
        free(was.p);
        free(now.p);
    }
    vir::unit_free(&u);
    vir::unit_init(&u);
    if (!vir::parse(&u, src, virtest_separator_find(src, n), &err)) {
        fprintf(virtest_out, "%s:%u:%u: %s\n", path, err.line, err.col,
                err.message.data());
        k->failed++;
        vir::unit_free(&u);
        free(unchanged);
        free(src);
        return;
    }
    for (uint32_t i = 0; i < u.functions.size(); i++) {
        vir::Function f{};
        Runs before{}, after{};
        bool ok = true, step_failed = false;
        std::array<bool, MAX_STEPS> changed_by = {};
        uint32_t place = 0;

        k->functions++;
        vir::function_load(&f, &u, i);
        vir::RunReport invalid{};
        if (!interpretable(&f, &u, &invalid)) {
            fprintf(virtest_out, "%s: @%s: %s\n", path,
                    vir::function_name(&u, &f), invalid.message.data());
            k->failed++;
            continue;
        }
        if (unchanged[i]) {
            k->equal++;
            continue;
        }
        runs_make(&before, &f, &u, seeds);
        for (const auto &entry : common::vspan(steps.data(), nsteps)) {
            bool changed = false;
            if (!entry.pass) {
                ok = vir::canon(&f);
            } else {
                vir::PassContext ctx = {.unit = &u,
                                        .budget = vir::VirPassBudget,
                                        .checked = true,
                                        .vector_bytes = 32,
                                        .simplifies_after = true};
                std::array<char, 200> why = {};
                changed =
                    vir::pass_run(&f, entry.pass, &ctx, why.data(), why.size());
                ok = !why[0];
            }
            /* each pass's output as it is, for the verifier: equal runs of invalid VIR prove
               nothing */
            common::Buffer rep = {.p = nullptr};
            if (ok && vir::verify(&f, &u, &rep, 1))
                ok = false;
            const char *step_name = "canon";
            if (entry.pass)
                step_name = entry.pass->name;
            if (rep.n)
                fprintf(virtest_out, "%s: @%s: after %s: %.*s", path,
                        vir::function_name(&u, &f), step_name,
                        static_cast<int>(rep.n), rep.p);
            free(rep.p);
            changed_by[place++] = changed;
            if (ok && each && changed)
                step_failed =
                    step_differs(path, &f, &u, step_name, before, seeds);
            if (!ok || step_failed)
                break;
        }
        if (step_failed) {
            k->differ++;
            runs_free(&before);
            continue;
        }
        if (!ok) {
            fprintf(virtest_out, "%s: @%s: a pass failed\n", path,
                    vir::function_name(&u, &f));
            k->failed++;
            runs_free(&before);
            continue;
        }
        runs_make(&after, &f, &u, seeds);
        uint32_t at = 0;
        const char *verdict = runs_compare(before, after, seeds, &at);
        if (!strcmp(verdict, "equal")) {
            k->equal++;
            for (uint32_t p = 0; p < place; p++)
                if (changed_by[p])
                    changes[p]++;
        } else if (!strcmp(verdict, "unwritten")) {
            k->unwritten++;
        } else if (!strcmp(verdict, "ub")) {
            k->ub++;
        } else if (!strcmp(verdict, "unsupported")) {
            k->unsupported++;
        } else if (!strcmp(verdict, "timeout")) {
            k->timeout++;
        } else {
            k->differ++;
        }
        bool differs = !strcmp(verdict, "differ");
        if (differs || verbose) {
            const vir::RunReport &b = before.reports[at],
                                 &a = after.reports[at];
            fprintf(virtest_out, "%s: @%s: %s (seed %u)", path,
                    vir::function_name(&u, &f), verdict, at + 1);
            if (b.message[0])
                fprintf(virtest_out, ": before: %s", b.message.data());
            if (a.message[0])
                fprintf(virtest_out, ": after: %s", a.message.data());
            fprintf(virtest_out, "\n");
        }
        if (differs)
            runs_print(before, after, at);
        runs_free(&before);
        runs_free(&after);
    }
    free(unchanged);
    vir::unit_free(&u);
    free(msg.p);
    free(src);
}

/* --equiv-dump: one function on its way through the compiler's passes */
/* a run's limit: the loops of the suites' programs that need more are timeouts, not compared */
constexpr uint64_t EQUIV_DUMP_STEPS = 50000;
struct Chain {
    std::array<char, 160> name = {};
    const char *text = nullptr; /* its unit after the last row seen */
    size_t length = 0;
    bool have_runs = false;
    Runs runs = {};
    /* its symbols' names, by their numbers (vir::RunOptions): the units after two rows may list them
       otherwise */
    common::vector<char *> symbols;
    Chain *next = nullptr;
};

void chain_reset(Chain *c)
{
    if (c->have_runs)
        runs_free(&c->runs);
    c->have_runs = false;
    for (char *symbol : c->symbols)
        free(symbol);
    c->symbols.clear();
    c->text = nullptr;
}

uint32_t *numbers_make(uint32_t count)
{
    auto *numbers = static_cast<uint32_t *>(
        malloc((static_cast<size_t>(count) + 1) * sizeof(uint32_t)));
    if (!numbers)
        common::out_of_memory();
    return numbers;
}

/* a symbol's number is that of its name */
uint32_t *chain_symbols_number(Chain *c, const vir::Unit &u)
{
    uint32_t *numbers = numbers_make(u.symbols.size());
    for (uint32_t i = 0; i < u.symbols.size(); i++) {
        uint32_t k = 0;
        while (k < c->symbols.size() &&
               strcmp(c->symbols[k], u.symbols[i].name))
            k++;
        if (k == c->symbols.size())
            c->symbols.push_back(strdup(u.symbols[i].name));
        numbers[i] = k;
    }
    return numbers;
}

/* the numbers of f's slots, from the `; slots N...` line before the unit (the compiler's: a slot keeps its
   number whatever slots the passes drop); null: not a number for each slot */
uint32_t *chain_slots_number(const char *line, const vir::Function &f)
{
    uint32_t *numbers = numbers_make(f.slot_count);
    for (uint32_t i = 0; i < f.slot_count; i++) {
        if (*line != ' ') {
            free(numbers);
            return nullptr;
        }
        char *end = nullptr;
        numbers[i] = static_cast<uint32_t>(strtoul(line + 1, &end, 10)) - 1;
        line = end;
    }
    return numbers;
}

constexpr const char *CONSTANTS_LINE = "; constants";

/* by symbol of u: the `; constants NAME...` line behind the slots' names it (the compiler's: objects whose
   data it knows and may fold a load of) */
bool *chain_constants(const char *text, size_t length, const vir::Unit &u)
{
    auto *constants =
        static_cast<bool *>(calloc(u.symbols.size() + size_t{1}, sizeof(bool)));
    if (!constants)
        common::out_of_memory();
    const char *end = text + length;
    const auto *line = static_cast<const char *>(memchr(text, '\n', length));
    const size_t mark = strlen(CONSTANTS_LINE);
    if (!line || static_cast<size_t>(end - ++line) < mark ||
        memcmp(line, CONSTANTS_LINE, mark) != 0)
        return constants;
    for (line += mark; line < end && *line == ' ';) {
        const char *name = ++line;
        while (line < end && *line != ' ' && *line != '\n')
            line++;
        const auto n = static_cast<size_t>(line - name);
        for (uint32_t i = 0; i < u.symbols.size(); i++)
            if (strlen(u.symbols[i].name) == n &&
                !memcmp(u.symbols[i].name, name, n))
                constants[i] = true;
    }
    return constants;
}

/* the runs of the chain's function in text, a unit; own_calls: its calls of itself are run.  False: it is no
   valid VIR, the message printed */
bool chain_run(Chain *c, const char *pass, const char *text, size_t length,
               uint32_t seeds, bool own_calls, Runs *r)
{
    vir::Unit u = {.version = 0};
    vir::ParseError err{};
    vir::RunReport invalid{};
    bool ok = true;

    vir::unit_init(&u);
    if (!vir::parse(&u, text, length, &err)) {
        fprintf(virtest_out, "@%s: after %s: %u:%u: %s\n", c->name.data(), pass,
                err.line, err.col, err.message.data());
        ok = false;
    }
    if (ok && u.functions.size() != 1) {
        fprintf(virtest_out, "@%s: after %s: %u functions in its unit\n",
                c->name.data(), pass, u.functions.size());
        ok = false;
    }
    if (ok) {
        vir::Function f{};
        vir::function_load(&f, &u, 0);
        /* (what the compiler takes for granted: null-checks removes the tests behind an access) */
        f.flags |= vir::VirFunctionFlagNullinvalid;
        uint32_t *symbols = chain_symbols_number(c, u);
        uint32_t *slots = chain_slots_number(text + strlen(SLOTS_LINE), f);
        if (!slots) {
            fprintf(virtest_out, "@%s: after %s: no `; slots` line\n",
                    c->name.data(), pass);
            ok = false;
        } else if (interpretable(&f, &u, &invalid)) {
            bool *constants = chain_constants(text, length, u);
            runs_make(r, &f, &u, seeds, symbols, slots, constants, own_calls);
            free(constants);
        } else {
            fprintf(virtest_out, "@%s: after %s: %s\n", c->name.data(), pass,
                    invalid.message.data());
            ok = false;
        }
        free(symbols);
        free(slots);
    }
    vir::unit_free(&u);
    return ok;
}

virtest::PassResult *pass_result(virtest::PassResults *results,
                                 const char *name)
{
    for (uint32_t i = 0; i < results->count; i++)
        if (!strcmp(results->pass[i].name.data(), name))
            return &results->pass[i];
    if (results->count == results->pass.size())
        common::job_fail("virtest: more passes than PassResults holds");
    virtest::PassResult *r = &results->pass[results->count++];
    *r = {};
    snprintf(r->name.data(), r->name.size(), "%s", name);
    return r;
}

/* a log has calls of the function of the unit in text */
bool calls_itself(const common::Buffer &log, const char *text, size_t length)
{
    constexpr std::string_view definition = "\nfunc @";
    std::string_view unit(text, length);
    const size_t at = unit.find(definition);
    if (at == std::string_view::npos)
        return false;
    unit.remove_prefix(at + definition.size());
    std::array<char, 176> name{};
    snprintf(name.data(), name.size(), "%.*s(",
             static_cast<int>(std::min(unit.find(' '), unit.size())),
             unit.data());
    return calls_count(log, name.data()) != 0;
}

/* a dump cut off at `at`: a failure, not the end of what there is to compare */
void dump_malformed(virtest::PassResults *results, const char *at)
{
    pass_result(results, "(dump)")->failed++;
    fprintf(virtest_out, "incomplete dump: %.60s\n", at);
}

/* c's function after a row: text, of length bytes, is its unit */
void chain_step(Chain *c, const char *pass, const char *text, size_t length,
                bool verify, uint32_t seeds, virtest::PassResults *results)
{
    virtest::PassResult *k = pass_result(results, pass);

    k->functions++;
    if (!strcmp(pass, "canon"))
        chain_reset(c);
    if (c->text && c->length == length && !memcmp(c->text, text, length))
        return; /* (as it was: the interpreter is deterministic) */
    bool first = !c->text;
    const char *previous = c->text;
    const size_t previous_length = c->length;
    c->text = text;
    c->length = length;
    if (!first)
        k->changed++;
    if (!verify) /* (asm statements: the compiler's descriptors are not the unit's) */
        return;
    Runs now{};
    if (!chain_run(c, pass, text, length, seeds, false, &now)) {
        k->failed++;
        if (c->have_runs)
            runs_free(&c->runs);
        c->have_runs = false;
        return;
    }
    /* (inline-found puts bodies in place of calls, which a stub in place of each cannot follow) */
    if (c->have_runs && !strcmp(pass, "inline-found")) {
        runs_free(&c->runs);
    } else if (c->have_runs) {
        uint32_t at = 0;
        const bool compiler_data = !strcmp(pass, "sorted-table");
        const char *verdict =
            runs_compare(c->runs, now, seeds, &at, compiler_data, true);
        /* (a loop in place of its calls of itself, which the stub gives another result: with these run,
           in both.  More seeds: few arguments are neither where the recursion ends nor too deep) */
        const uint32_t own_seeds = std::min(4 * seeds, RUNS_MAX);
        const bool own_calls = !strcmp(verdict, "differ") &&
                               calls_itself(c->runs.logs[at], text, length);
        Runs own_before{}, own_now{};
        const Runs *before = &c->runs, *after = &now;
        if (own_calls &&
            chain_run(c, pass, previous, previous_length, own_seeds, true,
                      &own_before) &&
            chain_run(c, pass, text, length, own_seeds, true, &own_now)) {
            before = &own_before;
            after = &own_now;
            verdict = runs_compare(own_before, own_now, own_seeds, &at,
                                   compiler_data, true);
        }
        if (!strcmp(verdict, "equal"))
            k->equal++;
        if (!strcmp(verdict, "differ")) {
            k->failed++;
            fprintf(virtest_out, "@%s: after %s: differs (seed %u)",
                    c->name.data(), pass, at + 1);
            if (after->reports[at].message[0])
                fprintf(virtest_out, ": %s", after->reports[at].message.data());
            fprintf(virtest_out, "\n");
            runs_print(*before, *after, at);
        }
        runs_free(&own_before);
        runs_free(&own_now);
        runs_free(&c->runs);
    }
    c->runs = now;
    c->have_runs = true;
}

/* --equiv, --equiv-dump and --run: argv[i] is that option */
int virtest_interpret(int argc, char **argv, int i)
{
    bool equiv = !strcmp(argv[i], "--equiv"), verbose = false;
    bool equiv_dump = !strcmp(argv[i], "--equiv-dump");
    virtest::PassResults results = {};
    const char *passes = "compact";
    uint32_t seeds = 4;
    uint64_t seed = 1;
    std::array<uint64_t, 64> args{}, args_hi{};
    uint32_t arg_count = 0;
    bool have_args = false;
    EquivCounts k = {};
    int files = 0;
    bool each = false;
    std::array<uint32_t, MAX_STEPS> changes = {};

    for (i++; i < argc; i++) {
        if (!strcmp(argv[i], "--passes") && i + 1 < argc) {
            passes = argv[++i];
        } else if (!strcmp(argv[i], "--each")) {
            each = true;
        } else if (!strcmp(argv[i], "--own-calls")) {
            virtest_own_calls = true;
        } else if (!strcmp(argv[i], "--seeds") && i + 1 < argc) {
            seeds = static_cast<uint32_t>(strtoul(argv[++i], nullptr, 0));
            seeds = std::max<uint32_t>(seeds, 1);
            seeds = std::min(seeds, RUNS_MAX);
        } else if (!strcmp(argv[i], "--steps") && i + 1 < argc) {
            virtest_steps = strtoull(argv[++i], nullptr, 0);
        } else if (!strcmp(argv[i], "--seed") && i + 1 < argc) {
            seed = strtoull(argv[++i], nullptr, 0);
        } else if (!strcmp(argv[i], "--args") && i + 1 < argc) {
            have_args = true;
            for (const char *s = argv[++i]; *s && arg_count < args.size();) {
                const char *e = strchr(s, ',');
                size_t len = strlen(s);

                if (e)
                    len = static_cast<size_t>(e - s);
                if (!piece_parse(s, len, &args[arg_count],
                                 &args_hi[arg_count])) {
                    fprintf(virtest_err,
                            "virtest: --args: `%.*s` is not a number\n",
                            static_cast<int>(len), s);
                    return 2;
                }
                arg_count++;
                if (!e)
                    break;
                s = e + 1;
            }
        } else if (!strcmp(argv[i], "-v")) {
            verbose = true;
        } else if (argv[i][0] == '-') {
            fprintf(virtest_err, "virtest: unknown option %s\n", argv[i]);
            return 2;
        } else if (equiv) {
            files++;
            virtest_equiv_file(argv[i], passes, seeds, verbose, each,
                               changes.data(), &k);
        } else if (equiv_dump) {
            size_t n{};
            char *text = virtest_file_read(argv[i], &n);

            files++;
            if (!text) {
                fprintf(virtest_err, "virtest: cannot read %s\n", argv[i]);
                return 2;
            }
            virtest::equiv_dump(text, n, seeds, &results, virtest_out);
            free(text);
        } else {
            size_t n{};
            char *src = virtest_file_read(argv[i], &n);
            vir::Unit u = {.version = 0};
            vir::ParseError err{};

            files++;
            if (!src) {
                fprintf(virtest_err, "virtest: cannot read %s\n", argv[i]);
                return 2;
            }
            vir::unit_init(&u);
            if (!vir::parse(&u, src, virtest_separator_find(src, n), &err)) {
                fprintf(virtest_out, "%s:%u:%u: %s\n", argv[i], err.line,
                        err.col, err.message.data());
                vir::unit_free(&u);
                free(src);
                return 1;
            }
            for (uint32_t fi = 0; fi < u.functions.size(); fi++) {
                vir::Function f{};
                vir::RunOptions o;
                if (virtest_steps)
                    o.steps = virtest_steps;
                if (virtest_steps)
                    o.steps = virtest_steps;
                common::Buffer log = {.p = nullptr};

                o.seed = seed;
                if (have_args) {
                    o.args = args.data();
                    o.args_hi = args_hi.data();
                    o.arg_count = arg_count;
                }
                vir::function_load(&f, &u, fi);
                vir::RunReport r{};
                if (interpretable(&f, &u, &r))
                    r = vir::run(&f, &u, o, &log);
                fprintf(virtest_out, "; @%s: %s", vir::function_name(&u, &f),
                        vir::run_status_name(r.status));
                if (r.outside)
                    fprintf(virtest_out, ", outside");
                if (r.addresses)
                    fprintf(virtest_out, ", addresses");
                if (r.unwritten)
                    fprintf(virtest_out, ", unwritten");
                if (r.message[0])
                    fprintf(virtest_out, ": %s", r.message.data());
                fprintf(virtest_out, "\n%.*s", static_cast<int>(log.n), log.p);
                free(log.p);
            }
            vir::unit_free(&u);
            free(src);
        }
    }
    if (!files) {
        fprintf(virtest_err,
                "usage: virtest --equiv [--passes A,B] [--each] [--own-calls] "
                "[--seeds N] "
                "FILE... | --run [--seed N] [--args X,Y] FILE...\n");
        return 2;
    }
    if (equiv_dump) {
        bool failed = false;
        for (const auto &pass :
             common::vspan(results.pass.data(), results.count)) {
            fprintf(virtest_out,
                    "equiv: %s: %u functions, %u changed, %u equal, %u "
                    "not compared, %u failed\n",
                    pass.name.data(), pass.functions, pass.changed, pass.equal,
                    pass.changed -
                        std::min(pass.changed, pass.equal + pass.failed),
                    pass.failed);
            failed = failed || pass.failed;
        }
        if (failed || !results.count)
            return 1;
        return 0;
    }
    if (!equiv)
        return 0;
    if (each) {
        std::array<Step, MAX_STEPS> steps{};
        uint32_t count = 0;
        common::Buffer message = {.p = nullptr};
        add_steps(steps.data(), &count, passes, strlen(passes), "--passes",
                  &message);
        free(message.p);
        for (uint32_t step = 0; step < count; step++)
            if (steps[step].pass)
                fprintf(virtest_out, "equiv: %s: %u changed\n",
                        steps[step].pass->name, changes[step]);
    }
    fprintf(virtest_out,
            "equiv: %u functions: %u equal, %u differ, %u unwritten before, "
            "%u ub before, %u unsupported, %u timeout, %u failed\n",
            k.functions, k.equal, k.differ, k.unwritten, k.ub, k.unsupported,
            k.timeout, k.failed);
    if (k.differ || k.failed)
        return 1;
    return 0;
}

} // namespace

int run(int argc, char **argv)
{
    return run_to(argc, argv, stdout, stderr);
}

void equiv_dump(const char *text, size_t size, uint32_t seeds,
                PassResults *results, FILE *out_stream)
{
    constexpr const char *head = "; function ";
    const char *end = text + size;
    Chain *chains = nullptr;

    virtest_out = out_stream;
    virtest_steps = EQUIV_DUMP_STEPS;
    for (const char *at = strstr(text, head); at && at < end;) {
        /* ; function NAME after PASS, then the unit, up to the next one or its closing brace */
        const char *name = at + strlen(head);
        const char *line_end = strchr(name, '\n');
        const char *after = strstr(name, " after ");
        if (!line_end || !after || after > line_end) {
            dump_malformed(results, at);
            break;
        }
        const char *body = line_end + 1;
        const char *next = strstr(body, "\n; function ");
        const char *close = strstr(body, "\n}\n");
        const char *stop = end;
        if (next)
            stop = ++next;
        if (close && close < stop)
            stop = close + 3;
        auto length = static_cast<size_t>(stop - body);
        std::array<char, 160> function = {};
        std::array<char, 48> pass = {};
        snprintf(function.data(), function.size(), "%.*s",
                 static_cast<int>(after - name), name);
        snprintf(pass.data(), pass.size(), "%.*s",
                 static_cast<int>(line_end - after - 7), after + 7);
        const char *unit = body;
        if (!strncmp(body, SLOTS_LINE, strlen(SLOTS_LINE)))
            unit = strchr(body, '\n');
        if (!unit) {
            dump_malformed(results, at);
            break;
        }
        if (unit != body)
            unit++;
        Chain *c = chains;
        while (c && strcmp(c->name.data(), function.data()) != 0)
            c = c->next;
        if (!c) {
            c = static_cast<Chain *>(malloc(sizeof *c));
            if (!c)
                common::out_of_memory();
            *c = Chain{};
            c->name = function;
            c->next = chains;
            chains = c;
        }
        chain_step(c, pass.data(), body, length,
                   strncmp(unit, "; VERIFY: no", 12) != 0, seeds, results);
        at = next;
    }
    while (chains) {
        Chain *next = chains->next;
        chain_reset(chains);
        chains->symbols.release();
        free(chains);
        chains = next;
    }
}

int run_text(int argc, char **argv, const char *text, size_t size,
             FILE *out_stream, FILE *err_stream)
{
    virtest_text = text;
    virtest_text_size = size;
    int status = run_to(argc, argv, out_stream, err_stream);
    virtest_text = nullptr;
    return status;
}

int run_to(int argc, char **argv, FILE *out_stream, FILE *err_stream)
{
    virtest_steps = 0;
    virtest_out = out_stream;
    virtest_err = err_stream;
    if (common::cmdlib_wants_help(argc, argv)) {
        port::cmdlib_print_help("Usage: virtest [OPTIONS] FILE",
                                virtest_options.data());
        return 0;
    }

    bool verify = true, bless = false, dom = false, changes = false,
         keeps = false;
    const char *path = nullptr, *cli_passes = nullptr;
    std::array<Step, MAX_STEPS> steps{};
    uint32_t nsteps = 0;
    common::Buffer chg = {
        .p = nullptr}; /* the `; pass ...` lines of CHANGES: yes */
    char *src{};
    size_t n{}, sep{};
    vir::Unit u = {.version = 0}, u2{};
    vir::ParseError err{};
    common::Buffer
        out = {.p = nullptr},
        out2 = {.p = nullptr},
        ver = {
            .p =
                nullptr}; /* the unit printed, again, and what is reported instead */
    uint32_t nbad = 0;
    int rc = 1;
    /* `; RUN:` and `; EQUIV:` (the interpreter, vir/interpret.h) */
    std::array<RunItem, MAX_RUNS> runs{}, equivs{};
    uint32_t nruns = 0, nequivs = 0;
    bool bad_args = false;
    std::array<common::Buffer, MAX_RUNS> equiv_logs = {};
    std::array<vir::RunReport, MAX_RUNS> equiv_reports{};

    for (int i = 1; i < argc; i++) {
        int option = common::cmdlib_match(virtest_options.data(), argc - i,
                                          argv + i, nullptr);
        if (option == OptNoVerify)
            verify = false;
        else if (option == OptBless)
            bless = true;
        else if (option == OptSelftest)
            return virtest_selftest();
        else if (option == OptLoops)
            return loop_units_write(virtest_out, virtest_err) != 0;
        else if (option == OptRules)
            return rule_units_write(virtest_out, virtest_err) != 0;
        else if (option == OptDump) {
            bool ok = i + 1 < argc;
            for (i++; i < argc; i++)
                ok = virtest_dump_file(argv[i]) && ok;
            return !ok;
        } else if (option == OptPasses)
            cli_passes = argv[++i];
        else if (option == OptEquiv || option == OptEquivDump ||
                 option == OptRun)
            return virtest_interpret(argc, argv, i);
        else if ((argv[i][0] == '-' && argv[i][1]) || path) {
            fprintf(virtest_err,
                    "usage: virtest [--no-verify] [--bless] [--passes "
                    "A,B,...] FILE\n");
            return 2;
        } else {
            path = argv[i];
        }
    }
    if (!path) {
        fprintf(
            virtest_err,
            "usage: virtest [--no-verify] [--bless] [--passes A,B,...] FILE\n");
        return 2;
    }
    src = virtest_file_read(path, &n);
    if (!src) {
        fprintf(virtest_err, "virtest: cannot read %s\n", path);
        return 2;
    }
    sep = virtest_separator_find(src, n);
    /* directives: the comment lines at the top */
    for (size_t i = 0; i < sep;) {
        size_t e = i;
        const char *l{};

        while (e < sep && src[e] != '\n')
            e++;
        l = src + i;
        if (e - i > 0 && l[0] != ';' && l[0] != '\r')
            break;
        if (e - i >= 10 && !memcmp(l, "; PASSES:", 9)) {
            if (!add_steps(steps.data(), &nsteps, l + 9, e - i - 9, path, &ver))
                goto done;
        } else if (e - i >= 11 && !memcmp(l, "; CHANGES:", 10)) {
            changes =
                strstr(l, "yes") &&
                strstr(l, "yes") <
                    l + (e -
                         i); /* a report of what each pass did, as comments */
            keeps = e - i >= 13 && !memcmp(l, "; CHANGES: no", 13);
        } else if (e - i >= 12 && !memcmp(l, "; VERIFY: no", 12)) {
            verify =
                false; /* as --no-verify (a unit that is not valid on purpose) */
        } else if (e - i >= 6 && !memcmp(l, "; DOM:", 6)) {
            dom =
                true; /* append the dominator tree of each function as comments */
        } else if (e - i >= 6 && !memcmp(l, "; RUN:", 6)) {
            uint32_t was = nruns;
            nruns = run_items_parse(l + 6, e - i - 6, runs.data(), nruns,
                                    &bad_args);
            bad_args = bad_args || nruns == was;
        } else if (e - i >= 8 && !memcmp(l, "; EQUIV:", 8)) {
            uint32_t was = nequivs;
            nequivs = run_items_parse(l + 8, e - i - 8, equivs.data(), nequivs,
                                      &bad_args);
            bad_args = bad_args || nequivs == was;
        }
        i = e + 1;
    }
    if (bad_args) {
        common::buffer_format_append(&ver,
                                     "%s: RUN/EQUIV: an item is not `@name` "
                                     "followed by numbers, or there are "
                                     "too many (128 runs, 16 pieces each)\n",
                                     path);
        goto done;
    }
    if (cli_passes) { /* overrides the file's list */
        nsteps = 0;
        if (!add_steps(steps.data(), &nsteps, cli_passes, strlen(cli_passes),
                       "--passes", &ver))
            goto done;
    }
    vir::unit_init(&u);
    if (!vir::parse(&u, src, sep, &err)) {
        common::buffer_format_append(&ver, "%s:%u:%u: %s\n", path, err.line,
                                     err.col, err.message.data());
        goto done;
    }
    /* (every test goes through the binary form too: what is printed below was read from it) */
    if (const char *wrong = virtest::binary_round_trip(&u)) {
        common::buffer_format_append(&ver, "%s: binary form: %s\n", path,
                                     wrong);
        goto done;
    }
    for (uint32_t k = 0; k < nequivs; k++)
        if (!run_item(&u, equivs[k], &equiv_logs[k], &equiv_reports[k])) {
            common::buffer_format_append(&ver, "%s: EQUIV: no function @%s\n",
                                         path, equivs[k].name.data());
            goto done;
        }
    for (uint32_t i = 0; i < u.functions.size(); i++) {
        vir::Function f{};
        bool known = false; /* f has been verified as it is now */
        uint32_t before = nbad;

        vir::function_load(&f, &u, i);
        for (const auto &entry : common::vspan(steps.data(), nsteps)) {
            const vir::PassInfo *p = entry.pass;

            if (!p) {
                if (!vir::canon(&f)) {
                    common::buffer_format_append(
                        &ver,
                        "%s: @%s: the function cannot be put "
                        "in canonical form\n",
                        path, vir::function_name(&u, &f));
                    nbad++;
                    break;
                }
                /* (always: what it is given has to be right) */
                if (entry.splits) {
                    const uint32_t nb = vir::verify(&f, &u, &ver, 20, true);
                    nbad += nb;
                    if (nb)
                        break;
                }
                if (entry.splits && !split(&u, &f, &chg)) {
                    common::buffer_format_append(
                        &ver, "@%s: coroutine_split failed\n",
                        vir::function_name(&u, &f));
                    nbad++;
                    break;
                }
                vir::function_store(&u, i, &f);
                known = false;
            } else {
                vir::PassContext ctx = {.unit = &u,
                                        .budget = vir::VirPassBudget,
                                        .checked = true,
                                        .vector_bytes = 32,
                                        .fused_addend_waits = true,
                                        .simplifies_after = true};
                std::array<char, 200> msg{};
                bool changed{};
                common::Buffer rep = {.p = nullptr};
                uint32_t nv = 0;

                if (verify && !known) { /* a pass gets a verified function */
                    uint32_t nb = vir::verify(&f, &u, &ver, 20);

                    nbad += nb;
                    if (nb)
                        break;
                    known = true;
                }
                changed = vir::pass_run(&f, p, &ctx, msg.data(), sizeof msg);
                vir::function_store(&u, i, &f);
                if (changes)
                    common::buffer_format_append(
                        &chg,
                        changed ? "; pass %s @%s: changed, %llu instructions\n"
                                : "; pass %s @%s: unchanged\n",
                        p->name, vir::function_name(&u, &f),
                        static_cast<unsigned long long>(ctx.changes));
                if (keeps && changed && &entry == &steps[nsteps - 1]) {
                    common::buffer_format_append(
                        &ver, "@%s: CHANGES: no, but %s changed it\n",
                        vir::function_name(&u, &f), p->name);
                    nbad++;
                }
                if (msg[0]) {
                    common::buffer_format_append(&ver, "@%s: after %s: %s\n",
                                                 vir::function_name(&u, &f),
                                                 p->name, msg.data());
                    nbad++;
                    free(rep.p);
                    break;
                }
                if (verify) {
                    nv = vir::verify(&f, &u, &rep, 20);
                    nbad += nv;
                    known = true;
                    if (nv)
                        report_after(&ver, p->name, &rep);
                }
                free(rep.p);
                if (verify && nv)
                    break;
            }
            if (verify && !p) { /* after canon */
                uint32_t nb = vir::verify(&f, &u, &ver, 20);

                nbad += nb;
                known = true;
                if (nb)
                    break;
            }
        }
        if (nbad == before && verify &&
            !known) /* no step ran (or only a failed one): the unit as it is */
            nbad += vir::verify(&f, &u, &ver, 20);
    }
    if (nbad)
        goto done;
    vir::print_unit(&out, &u);
    /* print, parse, print */
    vir::unit_init(&u2);
    if (!vir::parse(&u2, out.p, out.n, &err)) {
        common::buffer_format_append(
            &ver, "%s: the printed text does not parse: %u:%u: %s\n", path,
            err.line, err.col, err.message.data());
        common::buffer_append(&ver, out.p, out.n);
        vir::unit_free(&u2);
        goto done;
    }
    vir::print_unit(&out2, &u2);
    vir::unit_free(&u2);
    if (out.n != out2.n || memcmp(out.p, out2.p, out.n)) {
        common::buffer_format_append(
            &ver, "%s: print-parse-print is not identical\n--- first\n", path);
        common::buffer_append(&ver, out.p, out.n);
        common::buffer_string_append(&ver, "--- second\n");
        common::buffer_append(&ver, out2.p, out2.n);
        goto done;
    }
    for (uint32_t k = 0; k < nequivs; k++) {
        common::Buffer log = {.p = nullptr};
        vir::RunReport r{};
        const vir::RunReport &before = equiv_reports[k];

        run_item(&u, equivs[k], &log, &r);
        /* a timeout or an unsupported instruction on either side shows nothing (13.9): the
           directive fails rather than pass on it */
        if (before.status != vir::RunStatus::Ub &&
            (before.status == vir::RunStatus::Timeout ||
             before.status == vir::RunStatus::Unsupported ||
             r.status == vir::RunStatus::Timeout ||
             r.status == vir::RunStatus::Unsupported)) {
            common::buffer_format_append(&ver, "%s: EQUIV: inconclusive\n",
                                         path);
            run_item_print(&ver, equivs[k], before, equiv_logs[k]);
            run_item_print(&ver, equivs[k], r, log);
            free(log.p);
            goto done;
        }
        /* (UB before the passes allows anything after them, 13.9) */
        if (before.status != vir::RunStatus::Ub &&
            (r.status != before.status || log.n != equiv_logs[k].n ||
             memcmp(log.p, equiv_logs[k].p, log.n))) {
            common::buffer_format_append(&ver, "%s: EQUIV: differs\n", path);
            common::buffer_string_append(&ver, "; before the passes\n");
            run_item_print(&ver, equivs[k], before, equiv_logs[k]);
            common::buffer_string_append(&ver, "; after them\n");
            run_item_print(&ver, equivs[k], r, log);
            free(log.p);
            goto done;
        }
        free(log.p);
    }
    for (uint32_t k = 0; k < nruns; k++) {
        common::Buffer log = {.p = nullptr};
        vir::RunReport r{};

        if (!run_item(&u, runs[k], &log, &r)) {
            common::buffer_format_append(&ver, "%s: RUN: no function @%s\n",
                                         path, runs[k].name.data());
            free(log.p);
            goto done;
        }
        run_item_print(&chg, runs[k], r, log);
        free(log.p);
    }
    rc = 0;
    if (chg.n)
        common::buffer_append(&out, chg.p, chg.n);
    if (dom)
        for (uint32_t i = 0; i < u.functions.size(); i++) {
            vir::Function f{};

            vir::function_load(&f, &u, i);
            if (!vir::dominators_build(&f)) {
                common::buffer_format_append(&out, "; dom @%s: no graph\n",
                                             vir::function_name(&u, &f));
                continue;
            }
            for (uint32_t b = 0; b < f.block_count; b++)
                if (f.blocks[b].immediate_dominator == vir::BLOCK_NONE)
                    common::buffer_format_append(&out,
                                                 "; dom @%s b%u unreachable\n",
                                                 vir::function_name(&u, &f), b);
                else
                    common::buffer_format_append(
                        &out, "; dom @%s b%u idom b%u pre %u post %u\n",
                        vir::function_name(&u, &f), b,
                        f.blocks[b].immediate_dominator, f.blocks[b].preorder,
                        f.blocks[b].preorder_last);
        }
done:
    {
        const char *text{};
        if (rc == 0) {
            text = out.p;
        } else if (ver.p) {
            text = ver.p;
        } else {
            text = "";
        }
        size_t tn{};
        if (rc == 0) {
            tn = out.n;
        } else {
            tn = ver.n;
        }

        fwrite(text, 1, tn, virtest_out);
        if (bless && virtest_diff_form) {
            fprintf(virtest_err,
                    "virtest: %s is in diff form: edit its + lines\n", path);
            rc = 2;
        } else if (bless) {
            FILE *fp = fopen(path, "wb");

            if (!fp) {
                fprintf(virtest_err, "virtest: cannot write %s\n", path);
                rc = 2;
            } else {
                fwrite(src, 1, sep, fp);
                if (sep && src[sep - 1] != '\n')
                    fputc('\n', fp);
                fputs("; ---\n", fp);
                fwrite(text, 1, tn, fp);
                fclose(fp);
            }
        }
    }
    vir::unit_free(&u);
    free(out.p);
    free(out2.p);
    free(ver.p);
    free(chg.p);
    for (auto &b : equiv_logs)
        free(b.p);
    free(src);
    return rc;
}

} // namespace virtest
