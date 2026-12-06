/*
 * virtest: parse a VIR unit, run the passes the file names (`canon` and the
 * registry's, vir/pass.h), verify after each, print (SPEC-vir.md 16, 17.1).
 *
 *   virtest [--no-verify] [--bless] [--passes A,B,...] FILE
 *   virtest --selftest		the builder API (construction, canon, uses, compact), not a file
 *
 * A test file is a unit with directives in comments at the top
 * (`; PASSES: canon,compact`), a line `; ---`, and the expected printed output.
 * --passes overrides the file's list (ad hoc runs, not for the suite).  After each pass the
 * function is verified (`@f bN.I: after PASS: RULE: message`) and the analyses its `keeps`
 * names are checked against a fresh computation; the first failure stops the function.
 * `; CHANGES: yes` appends `; pass NAME @f: changed, N instructions` (or `unchanged`) for each
 * pass of the registry and function, so that a test can state that nothing changed.
 * The unit is the text before that line.  Prints the unit (or the errors:
 * `file:line:col: message` for syntax, `@f bN.I: RULE: message` for the
 * verifier) on standard output and exits 0, or 1 on any error.  The printed
 * text is parsed and printed again and must be identical (11.1).
 * `; VERIFY: no` is --no-verify.  `; DOM:` appends each function's dominator tree (idom, preorder, subtree end) as comments.
 * --bless rewrites the part after `; ---` with what was printed.
 * --equiv (interpreter, step V1's second half) is not implemented.
 */
#include <array>
#include "common/cmdlib.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "vir/vir.h"
#include "vir/layout.h"
#include "vir/pass.h"
#include "common/span.h"

static char *virtest_file_read(const char *path, size_t *n)
{
    FILE *fp = fopen(path, "rb");
    char *b;
    long sz;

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
    static const char want[] =
        "func @f %s0 {\n"
        "b0:\n  v0:i64 = param 0.0\n  v1:i64 = add v0, 9 nsw\n  v2:i64 = add "
        "v1, 5\n  v3:i32 = icmp.slt v2, 7\n"
        "  brif v3, b2, b1\n"
        "b1:\n  ret v2\n"
        "b2:\n  ret v0\n"
        "}\n";
    int vir_alloc_check_failure_add = 0;
    vir::Unit u;
    vir::Function f;
    common::Buffer out = {.p = nullptr}, ver = {.p = nullptr};
    std::array<uint32_t, 5> sg = {
        VIR_SIGNATURE_HEADER(1, 0),
        VIR_GROUP_WORD0(vir::VIR_GROUP_REG, 1, vir::VIR_CLASS_INT, 0, 0, 0, 0),
        0,
        VIR_GROUP_WORD0(vir::VIR_GROUP_REG, 1, vir::VIR_CLASS_INT, 0, 0, 0, 0),
        0};
    uint32_t sym;
    uint32_t p;
    uint32_t c5;
    uint32_t c9;
    uint32_t c7;
    uint32_t a;
    uint32_t b;
    uint32_t cond;
    std::array<uint32_t, 2> l;
    std::array<uint8_t, 64> cnt;

#define VIRTEST_CHECK(c)                                                       \
    do {                                                                       \
        if (!(c)) {                                                            \
            printf("selftest: line %d: %s\n", __LINE__, #c);                   \
            vir_alloc_check_failure_add++;                                     \
        }                                                                      \
    } while (0)
    vir::unit_init(&u);
    u.version = 1;
    u.target = vir::Target::X86_64Linux;
    sym = vir::unit_symbol_intern(&u, "f", 1);
    u.symbols[sym].kind = vir::SymbolKind::Function;
    vir::unit_signature_words_intern(&u, sg.data(), 5);
    vir::function_begin(&f, vir::Target::X86_64Linux, sym, 0);
    VIRTEST_CHECK(!vir::is_failed());
    f.signature = vir::extra_add(&f, sg.data(), 5);
    VIRTEST_CHECK(
        vir::insn_add(&f, vir::Op::Nop, vir::Type::Void, 0, 0, 0, 0) == 0 &&
        vir::is_failed()); /* no block is open */
    vir::function_begin(&f, vir::Target::X86_64Linux, sym, 0);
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
    a = vir::insn_add(&f, vir::Op::Add, vir::Type::I64, vir::VIR_INSN_FLAG_NSW,
                      p, c9, 0);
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
        fwrite(ver.p, 1, ver.n, stdout);
    vir::print_function(&out, &u, &f);
    VIRTEST_CHECK(out.n == sizeof(want) - 1 && !memcmp(out.p, want, out.n));
    if (out.n != sizeof(want) - 1 || memcmp(out.p, want, out.n))
        printf("selftest: printed\n%.*s", static_cast<int>(out.n), out.p);
    VIRTEST_CHECK(f.insns[1].b == 9 && f.insns[2].b == 5 && f.insns[3].b == 7);
    VIRTEST_CHECK(
        vir::block_dominates(&f, 0, 1) && vir::block_dominates(&f, 0, 2) &&
        !vir::block_dominates(&f, 1, 2) && vir::block_dominates(&f, 1, 1));
    vir::uses_count(&f, cnt.data());
    VIRTEST_CHECK(cnt[4] == 2 && cnt[5] == 1 && cnt[6] == 2 && cnt[7] == 1 &&
                  cnt[1] == 1 && cnt[2] == 1 && cnt[3] == 1);
    /* Target-independent demand facts: a return's width must propagate through
	 * a loop parameter and its back edge. Constants/shift masks have no ABI. */
    vir::function_begin(&f, vir::Target::X86_64Linux, sym, 0);
    f.signature = vir::extra_add(&f, sg.data(), 5);
    vir::block_add(&f, 0);
    p = vir::insn_add(&f, vir::Op::Param, vir::Type::I64, 0, 0, 0, 0);
    a = vir::insn_add(&f, vir::Op::Trunc, vir::Type::I32, 0, p, 0, 0);
    b = vir::insn_add(&f, vir::Op::Ext, vir::Type::I64,
                      2 | vir::VIR_INSN_FLAG_MS, a, 0, 0);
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
        uint32_t chase[4] = {0, 1, 2, 3}, order[4], position[4], rotation[4],
                 path[4];
        vir::Loop loop = {
            .head = 1, .end = 2, .parent = VIR_BLOCK_NONE, .depth = 1};
        vir::Loops lp = {.loops = &loop, .count = 1};
        vir::layout_order(&f, &lp, chase, false, order, position, rotation);
        VIRTEST_CHECK(order[0] == 0 && order[1] == 1 && order[2] == 2 &&
                      order[3] == 3);
        vir::layout_order(&f, &lp, chase, true, order, position, rotation);
        VIRTEST_CHECK(order[0] == 0 && order[1] == 2 && order[2] == 1 &&
                      order[3] == 3 && position[1] == 2);
        VIRTEST_CHECK(
            rotation[1] == 0 &&
            vir::layout_duplicate(&f, &lp, rotation, 0, 1, 2, 0, true));
        VIRTEST_CHECK(
            !vir::layout_duplicate(&f, &lp, rotation, 2, 1, 1, 0, true));
        VIRTEST_CHECK(
            !vir::layout_duplicate(&f, &lp, rotation, 1, 1, 2, 0, true));
        VIRTEST_CHECK(
            !vir::layout_duplicate(&f, &lp, rotation, 0, 1, 2, 8, true));
        VIRTEST_CHECK(
            vir::layout_duplicate(&f, &lp, rotation, 0, 3, 1, 0, true));
        f.blocks[1].flags |= vir::VIR_BLOCK_FLAG_ADDR;
        vir::layout_order(&f, &lp, chase, true, order, position, rotation);
        VIRTEST_CHECK(order[1] == 1 && rotation[1] == VIR_BLOCK_NONE);
        f.blocks[1].flags &= ~vir::VIR_BLOCK_FLAG_ADDR;
        uint32_t soff[5] = {0, 1, 3, 4, 4},
                 eidx[4] = {VIR_BLOCK_NONE, VIR_BLOCK_NONE, VIR_BLOCK_NONE,
                            VIR_BLOCK_NONE},
                 boff[10] = {0};
        vir::AllocOut o = {
            .block_offsets = boff, .edge_indices = eidx, .slot_offsets = soff};
        vir::layout_chases_compute(&f, &o, chase, path);
        VIRTEST_CHECK(chase[0] == 0 && chase[1] == 1 && chase[2] == 1 &&
                      chase[3] == 3);
        uint32_t branch = f.blocks[2].first;
        f.insns[branch].a = 2;
        vir::layout_chases_compute(&f, &o, chase, path);
        VIRTEST_CHECK(chase[2] == 2);
        f.insns[branch].a = 1;
        boff[8] = boff[9] = 1;
        vir::layout_chases_compute(&f, &o, chase, path);
        VIRTEST_CHECK(chase[2] == 2);
        boff[8] = boff[9] = 0;
        vir::AllocEdge edge = {.count = 1};
        o.edge = &edge;
        eidx[3] = 0;
        vir::layout_chases_compute(&f, &o, chase, path);
        VIRTEST_CHECK(chase[2] == 2);
    }
    /* ARM's dispatch-latch rule is shared too: one plain operation and br. */
    {
        vir::Insn ins[3] = {
            {.op = vir::Op::Add}, {.op = vir::Op::Br}, {.op = vir::Op::Ret}};
        vir::Block blk[3] = {{.first = 2, .insn_count = 1},
                             {.first = 0, .insn_count = 2},
                             {.first = 2, .insn_count = 1}};
        vir::Function g = {
            .insns = ins, .insn_count = 3, .blocks = blk, .block_count = 3};
        vir::Loops lp = {.loops = nullptr};
        std::array<uint32_t, 3> rotation = {VIR_BLOCK_NONE, VIR_BLOCK_NONE,
                                            VIR_BLOCK_NONE};
        VIRTEST_CHECK(
            vir::layout_duplicate(&g, &lp, rotation.data(), 0, 1, 2, 0, true));
        VIRTEST_CHECK(!vir::layout_duplicate(&g, &lp, rotation.data(), 0, 1, 2,
                                             0, false));
        VIRTEST_CHECK(
            !vir::layout_duplicate(&g, &lp, rotation.data(), 0, 1, 2, 2, true));
        blk[0].flags = vir::VIR_BLOCK_FLAG_COLD;
        VIRTEST_CHECK(
            !vir::layout_duplicate(&g, &lp, rotation.data(), 0, 1, 2, 0, true));
        blk[0].flags = 0;
        blk[1].flags = vir::VIR_BLOCK_FLAG_ADDR;
        VIRTEST_CHECK(
            !vir::layout_duplicate(&g, &lp, rotation.data(), 0, 1, 2, 0, true));
        blk[1].flags = 0;
        ins[0].op = vir::Op::Call;
        VIRTEST_CHECK(
            !vir::layout_duplicate(&g, &lp, rotation.data(), 0, 1, 2, 0, true));
    }
    /* No-overflow widening is a shared proof, independent of hardware scales. */
    {
        vir::Insn ins[4] = {
            {.op = vir::Op::Iconst, .type = vir::Type::I32, .b = 1},
            {.op = vir::Op::Param, .type = vir::Type::I32},
            {.op = vir::Op::Shl,
             .type = vir::Type::I32,
             .flags = vir::VIR_INSN_FLAG_NSW,
             .a = 1,
             .b = 0},
            {.op = vir::Op::Ext,
             .type = vir::Type::I64,
             .flags = 2 | vir::VIR_INSN_FLAG_MS,
             .a = 2}};
        vir::Function g = {.insns = ins, .insn_count = 4};
        unsigned shift = 99;
        VIRTEST_CHECK(vir::sign_extend_shift_match(&g, 2, &shift) &&
                      shift == 1);
        ins[2].flags = 0;
        VIRTEST_CHECK(!vir::sign_extend_shift_match(&g, 2, &shift));
        ins[2].flags = vir::VIR_INSN_FLAG_NSW;
        ins[3].flags = 2;
        VIRTEST_CHECK(!vir::sign_extend_shift_match(&g, 2, &shift));
        ins[3].flags = 2 | vir::VIR_INSN_FLAG_MS;
        ins[0].b = 32;
        VIRTEST_CHECK(!vir::sign_extend_shift_match(&g, 2, &shift));
        ins[0].b = 0;
        VIRTEST_CHECK(vir::sign_extend_shift_match(&g, 2, &shift) && !shift);
        VIRTEST_CHECK(
            !vir::sign_extend_shift_match(&g, 3, &shift) &&
            !vir::sign_extend_shift_match(&g, VIR_BLOCK_NONE, &shift));
    }
    /* vir_function_compact: an instruction a pass made a nop and the constant only it used are dropped, the rest keeps its
	 * order and is renumbered (operands in a list too), the source location runs follow, the analyses stay valid */
    {
        static const char cwant[] = "func @f %s0 {\n"
                                    "b0:\n  v0:i64 = param 0.0\n  v1:i64 = add "
                                    "v0, 5\n  v2:i64 = add v1, 5\n  ret v2\n"
                                    "}\n";
        uint32_t k5, k9, pp, a1, b1, c1, dropped;
        vir::PassContext pc = {.budget = vir::VIR_PASS_BUDGET, .checked = true};
        std::array<char, 200> perr;
        const vir::PassInfo *cp = vir::pass_find("compact", 7);

        vir::function_begin(&f, vir::Target::X86_64Linux, sym, 0);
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
                      f.valid == (vir::VIR_VALID_CFG | vir::VIR_VALID_DOM));
        /* a pass rewrites c to use a, and b becomes a nop */
        f.insns[6].a = 4;
        memset(&f.insns[5], 0, sizeof(vir::Insn));
        dropped = vir::function_compact(&f);
        VIRTEST_CHECK(dropped == 2 && f.insn_count == 6 &&
                      f.constant_count == 2); /* the nop and the constant 9 */
        VIRTEST_CHECK(f.valid == (vir::VIR_VALID_CFG | vir::VIR_VALID_DOM) &&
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
            fwrite(ver.p, 1, ver.n, stdout);
        out.n = 0;
        vir::print_function(&out, &u, &f);
        VIRTEST_CHECK(out.n >= sizeof(cwant) - 1 &&
                      !memcmp((char *)out.p + out.n - (sizeof(cwant) - 1),
                              cwant, sizeof(cwant) - 1));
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
                                 .keeps =
                                     vir::VIR_VALID_CFG | vir::VIR_VALID_DOM,
                                 .flags = 0};

            f.blocks[0].preorder_last +=
                1; /* what a pass that moved a block without invalidating would leave */
            VIRTEST_CHECK(vir::dominators_build(&f) &&
                          f.valid == (vir::VIR_VALID_CFG | vir::VIR_VALID_DOM));
            vir::pass_run(&f, &lie, &pc, perr.data(), sizeof perr);
            VIRTEST_CHECK(perr[0] && strstr(perr.data(), "dom"));
            f.blocks[0].preorder_last -= 1;
        }
    }
    /* the limit of the constant table: the 2^23+1st constant fails, and the next function starts clean */
    vir::function_begin(&f, vir::Target::X86_64Linux, sym, 0);
    for (uint32_t i = 0; i <= VIR_MAX_CONST; i++)
        if (!vir::constant_add(&f, vir::Op::Iconst, vir::Type::I64, 0, i, 0))
            break;
    VIRTEST_CHECK(vir::is_failed());
    vir::function_begin(&f, vir::Target::X86_64Linux, sym, 0);
    VIRTEST_CHECK(
        !vir::is_failed() &&
        vir::constant_add(&f, vir::Op::Iconst, vir::Type::I64, 0, 0, 0) == 1);
    /* a block takes 65 535 parameters; one more fails instead of wrapping the 16-bit count */
    vir::function_begin(&f, vir::Target::X86_64Linux, sym, 0);
    vir::block_add(&f, 0);
    for (uint32_t i = 0; i < VIR_MAX_BPARAM; i++)
        vir::insn_add(&f, vir::Op::Bparam, vir::Type::I64, 0, 0, 0, 0);
    VIRTEST_CHECK(!vir::is_failed() &&
                  f.blocks[0].parameter_count == VIR_MAX_BPARAM);
    VIRTEST_CHECK(
        vir::insn_add(&f, vir::Op::Bparam, vir::Type::I64, 0, 0, 0, 0) == 0 &&
        vir::is_failed() && f.blocks[0].parameter_count == VIR_MAX_BPARAM);
    vir::function_begin(&f, vir::Target::X86_64Linux, sym, 0);
    VIRTEST_CHECK(!vir::is_failed());
#undef VIRTEST_CHECK
    vir::unit_free(&u);
    free(out.p);
    free(ver.p);
    if (!vir_alloc_check_failure_add)
        printf("selftest: ok\n");
    if (vir_alloc_check_failure_add) {
        return 1;
    } else {
        return 0;
    }
}

/* the passes of a run, in order: canon, or a pass of the registry */
constexpr auto MAX_STEPS = 32;
struct step {
    const vir::PassInfo *pass; /* NULL: canon */
};

/* the names in s[0..n) (separated by commas, spaces or tabs) appended to steps; false (and a message in err) for an unknown one */
static bool add_steps(step *steps, uint32_t *ns, const char *s, size_t n,
                      const char *path, common::Buffer *err)
{
    for (size_t i = 0; i < n;) {
        size_t e;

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
        } else {
            const vir::PassInfo *p = vir::pass_find(s + i, e - i);
            uint32_t np;
            const vir::PassInfo *all = vir::pass_list(&np);

            if (!p) {
                common::buffer_format_append(
                    err, "%s: unknown pass `%.*s` (passes: canon", path,
                    static_cast<int>(e - i), s + i);
                for (auto &info : common::vspan(all, np))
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

/* the lines of a verifier report, each with `after PASS: ` inserted after its location (`@f bN.I: `) */
static void report_after(common::Buffer *dst, const char *pass,
                         const common::Buffer *rep)
{
    for (size_t i = 0; i < rep->n;) {
        size_t e = i, c;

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

enum { OPT_NO_VERIFY = 1, OPT_BLESS, OPT_SELFTEST, OPT_PASSES, OPT_EQUIV };
static const common::cmdlib_option virtest_options[] = {
    {.id = OPT_NO_VERIFY,
     .spelling = "--no-verify",
     .metavar = nullptr,
     .description = "Skip verification.",
     .attached = false},
    {.id = OPT_BLESS,
     .spelling = "--bless",
     .metavar = nullptr,
     .description = "Update the expected output.",
     .attached = false},
    {.id = OPT_SELFTEST,
     .spelling = "--selftest",
     .metavar = nullptr,
     .description = "Run the builder self-test.",
     .attached = false},
    {.id = OPT_PASSES,
     .spelling = "--passes",
     .metavar = "A,B,...",
     .description = "Run the listed passes.",
     .attached = false},
    {.id = OPT_EQUIV,
     .spelling = "--equiv",
     .metavar = nullptr,
     .description = "Reserved for interpreter equivalence checks.",
     .attached = false},
    {.id = 0,
     .spelling = nullptr,
     .metavar = nullptr,
     .description = nullptr,
     .attached = false}};

int main(int argc, char **argv)
{
    if (common::cmdlib_wants_help(argc, argv)) {
        common::cmdlib_print_help("Usage: virtest [OPTIONS] FILE",
                                  virtest_options);
        return 0;
    }

    bool verify = true, bless = false, dom = false, changes = false;
    const char *path = nullptr, *cli_passes = nullptr;
    std::array<step, MAX_STEPS> steps;
    uint32_t nsteps = 0;
    common::Buffer chg = {
        .p = nullptr}; /* the `; pass ...` lines of CHANGES: yes */
    char *src;
    size_t n, sep;
    vir::Unit u = {.version = 0}, u2;
    vir::ParseError err;
    common::Buffer
        out = {.p = nullptr},
        out2 = {.p = nullptr},
        ver = {
            .p =
                nullptr}; /* the unit printed, again, and what is reported instead */
    uint32_t nbad = 0;
    int rc = 1;

    for (int i = 1; i < argc; i++) {
        int option =
            common::cmdlib_match(virtest_options, argc - i, argv + i, nullptr);
        if (option == OPT_NO_VERIFY)
            verify = false;
        else if (option == OPT_BLESS)
            bless = true;
        else if (option == OPT_SELFTEST)
            return virtest_selftest();
        else if (option == OPT_PASSES)
            cli_passes = argv[++i];
        else if (option == OPT_EQUIV) {
            fprintf(stderr, "virtest: --equiv needs the interpreter (virrun), "
                            "which is not implemented yet\n");
            return 2;
        } else if (argv[i][0] == '-' && argv[i][1]) {
            fprintf(stderr, "usage: virtest [--no-verify] [--bless] [--passes "
                            "A,B,...] FILE\n");
            return 2;
        } else if (path) {
            fprintf(stderr, "usage: virtest [--no-verify] [--bless] [--passes "
                            "A,B,...] FILE\n");
            return 2;
        } else {
            path = argv[i];
        }
    }
    if (!path) {
        fprintf(
            stderr,
            "usage: virtest [--no-verify] [--bless] [--passes A,B,...] FILE\n");
        return 2;
    }
    src = virtest_file_read(path, &n);
    if (!src) {
        fprintf(stderr, "virtest: cannot read %s\n", path);
        return 2;
    }
    sep = virtest_separator_find(src, n);
    /* directives: the comment lines at the top */
    for (size_t i = 0; i < sep;) {
        size_t e = i;
        const char *l;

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
        } else if (e - i >= 12 && !memcmp(l, "; VERIFY: no", 12)) {
            verify =
                false; /* as --no-verify (a unit that is not valid on purpose) */
        } else if (e - i >= 6 && !memcmp(l, "; DOM:", 6)) {
            dom =
                true; /* append the dominator tree of each function as comments */
        } else if (!strncmp(l, "; EQUIV:", 8) ||
                   !strncmp(l, "; EXPECT-UB:", 12)) {
            int selected;
            if (e - i > 12) {
                selected = 8;
            } else {
                selected = static_cast<int>(e - i);
            }
            common::buffer_format_append(
                &ver,
                "%s: %.*s needs the interpreter (virrun), "
                "which is not implemented yet\n",
                path, static_cast<int>(selected), l + 2);
            goto done;
        }
        i = e + 1;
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
                                     err.col, err.message);
        goto done;
    }
    for (uint32_t i = 0; i < u.function_count; i++) {
        vir::Function f;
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
                vir::function_store(&u, i, &f);
                known = false;
            } else {
                vir::PassContext ctx = {.unit = &u,
                                        .budget = vir::VIR_PASS_BUDGET,
                                        .checked = true};
                std::array<char, 200> msg;
                bool changed;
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
            err.line, err.col, err.message);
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
    rc = 0;
    if (chg.n)
        common::buffer_append(&out, chg.p, chg.n);
    if (dom)
        for (uint32_t i = 0; i < u.function_count; i++) {
            vir::Function f;

            vir::function_load(&f, &u, i);
            if (!vir::dominators_build(&f)) {
                common::buffer_format_append(&out, "; dom @%s: no graph\n",
                                             vir::function_name(&u, &f));
                continue;
            }
            for (uint32_t b = 0; b < f.block_count; b++)
                if (f.blocks[b].immediate_dominator == VIR_BLOCK_NONE)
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
        const char *text;
        if (rc == 0) {
            text = out.p;
        } else if (ver.p) {
            text = ver.p;
        } else {
            text = "";
        }
        size_t tn;
        if (rc == 0) {
            tn = out.n;
        } else {
            tn = ver.n;
        }

        fwrite(text, 1, tn, stdout);
        if (bless) {
            FILE *fp = fopen(path, "wb");

            if (!fp) {
                fprintf(stderr, "virtest: cannot write %s\n", path);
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
    free(src);
    return rc;
}
