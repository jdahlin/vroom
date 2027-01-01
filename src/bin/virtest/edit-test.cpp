/*
 * virtest --selftest's tests of the editing layer (vir/edit.h): each builds its function from
 * text, edits it through vir::Editor as a pass would, and checks the canonical result, the
 * verifier and, where the edit keeps the meaning, the interpreter's log before and after.
 */
#include <array>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "common/buffer.h"
#include "common/span.h"
#include "edit-test.h"

import vir;

namespace
{

/* one function under edit */
struct Case {
    const char *name;
    vir::Unit unit = {.version = 0};
    vir::Function f = {};
    common::Buffer before = {.p = nullptr};
    int failures = 0;

    Case(const char *case_name, const char *body) : name(case_name)
    {
        common::Buffer src = {.p = nullptr};
        vir::ParseError error{};

        common::buffer_format_append(&src,
                                     "vir 1\ntarget arm64-linux\n"
                                     "sig %%i = (int) -> int\n"
                                     "func @f %%i {\n%s}\n",
                                     body);
        vir::unit_init(&unit);
        if (!vir::parse(&unit, src.p, src.n, &error)) {
            printf("selftest: %s: %u:%u: %s\n", name, error.line, error.col,
                   error.message.data());
            exit(1);
        }
        free(src.p);
        vir::function_load(&f, &unit, 0);
        check(vir::canon(&f) && verified(), "the input is not valid");
        run_all(&before);
    }

    ~Case()
    {
        free(before.p);
        vir::unit_free(&unit);
    }

    void check(bool ok, const char *what)
    {
        if (!ok) {
            printf("selftest: %s: %s\n", name, what);
            failures++;
        }
    }

    /* instruction i of block b */
    uint32_t at(uint32_t b, uint32_t i) const
    {
        return f.blocks[b].first + i;
    }

    bool verified()
    {
        common::Buffer why = {.p = nullptr};
        bool ok = !vir::verify(&f, &unit, &why, 5);

        if (why.n)
            printf("selftest: %s: %.*s", name, static_cast<int>(why.n), why.p);
        free(why.p);
        return ok;
    }

    void run_all(common::Buffer *log)
    {
        for (uint64_t x : {0ull, 1ull, 7ull, ~0ull}) {
            vir::RunOptions options;

            options.args = &x;
            options.arg_count = 1;
            vir::RunReport report = vir::run(&f, &unit, options, log);
            check(report.status == vir::RunStatus::Ok, "a run is not ok");
        }
    }

    /* finish, then the printed function is `body`; same: the runs are as before */
    void finish(vir::Editor &editor, const char *body, bool same = true)
    {
        common::Buffer out = {.p = nullptr}, after = {.p = nullptr};

        if (!editor.finish()) {
            check(false, "finish failed");
            return;
        }
        if (!verified()) {
            check(false, "the result is not valid");
            return;
        }
        vir::print_function(&out, &unit, &f);
        const char *open = static_cast<const char *>(memchr(out.p, '{', out.n));
        size_t head = static_cast<size_t>(open - out.p) + 2;
        if (out.n < head + 2 || out.n - head - 2 != strlen(body) ||
            memcmp(out.p + head, body, strlen(body))) {
            check(false, "printed");
            printf("%.*s", static_cast<int>(out.n), out.p);
        }
        if (same) {
            run_all(&after);
            check(after.n == before.n && !memcmp(after.p, before.p, after.n),
                  "the runs differ after the edit");
        }
        free(out.p);
        free(after.p);
    }
};

vir::Insn constant(uint32_t value)
{
    return {.op = vir::Op::Iconst, .type = vir::Type::I64, .b = value};
}

vir::Insn binary(vir::Op op, uint32_t a, uint32_t b)
{
    return {.op = op, .type = vir::Type::I64, .a = a, .b = b};
}

vir::Insn parameter()
{
    return {.op = vir::Op::Bparam, .type = vir::Type::I64};
}

/* br to target with the arguments args[0, n) (n: the target's parameter count) */
vir::Insn branch(vir::Function *f, uint32_t target, const uint32_t *args,
                 uint32_t n)
{
    return {.op = vir::Op::Br,
            .type = vir::Type::Void,
            .a = target,
            .c = vir::extra_add(f, args, n)};
}

/* a block split in two: the new block, appended last, dominates the ones after it, so canon
   moves it up and renumbers blocks and values */
int split_block()
{
    Case t("split-block", "b0:\n  v0:i64 = param 0.0\n  v1:i64 = add v0, 1\n"
                          "  v2:i64 = mul v1, 3\n  br b1\n"
                          "b1:\n  ret v2\n");
    vir::Editor ed(&t.f);
    uint32_t first = t.f.blocks[0].first, mul = t.at(0, 2), br = t.at(0, 3);
    uint32_t tail = ed.block_add(0);

    ed.copy(mul);
    ed.copy(br);
    ed.block_restart(0);
    ed.copy(first);
    ed.copy(first + 1);
    ed.insert(branch(&t.f, tail, nullptr, 0), br);
    t.finish(ed, "b0:\n  v0:i64 = param 0.0\n  v1:i64 = add v0, 1\n  br b1\n"
                 "b1:\n  v2:i64 = mul v1, 3\n  br b2\n"
                 "b2:\n  ret v2\n");
    return t.failures;
}

/* one edge of a brif goes elsewhere: the block nothing reaches then is dropped */
int redirect_edge()
{
    Case t("redirect-edge", "b0:\n  v0:i64 = param 0.0\n  brif v0, b1, b2\n"
                            "b1:\n  ret 10:i64\n"
                            "b2:\n  ret 20:i64\n");
    vir::Editor ed(&t.f);
    uint32_t parameter_at = t.at(0, 0), brif = t.at(0, 1);

    t.f.insns[brif].c = t.f.insns[brif].b;
    vir::analyses_invalidate(&t.f); /* (an edge changed in place) */
    ed.block_restart(0);
    ed.copy(parameter_at);
    ed.copy(brif);
    t.finish(ed,
             "b0:\n  v0:i64 = param 0.0\n  brif v0, b1, b1\n"
             "b1:\n  ret 10:i64\n",
             false);
    return t.failures;
}

/* a parameter added to a join and passed by both predecessors; its value replaces an add */
int add_parameter()
{
    Case t("add-parameter", "b0:\n  v0:i64 = param 0.0\n  brif v0, b1, b2\n"
                            "b1:\n  br b3(v0)\n"
                            "b2:\n  br b3(5)\n"
                            "b3(v1:i64):\n  v2:i64 = add v1, 1\n  ret v2\n");
    uint32_t p0 = t.at(3, 0), add = t.at(3, 1), ret = t.at(3, 2);
    uint32_t one = t.f.insns[add].b;
    vir::Editor ed(&t.f);

    ed.block_restart(3);
    ed.copy(p0);
    uint32_t p1 = ed.insert(parameter(), add);
    ed.copy(add);
    ed.copy(ret);
    ed.replace(add, p1);
    for (uint32_t b = 1; b <= 2; b++) {
        uint32_t br = t.at(b, 0), arg = t.f.extra[t.f.insns[br].c];
        ed.block_restart(b);
        uint32_t sum = ed.insert(binary(vir::Op::Add, arg, one), br);
        std::array<uint32_t, 2> args = {arg, sum};
        ed.insert(branch(&t.f, 3, args.data(), 2), br);
    }
    t.finish(ed, "b0:\n  v0:i64 = param 0.0\n  brif v0, b1, b2\n"
                 "b1:\n  v1:i64 = add v0, 1\n  br b3(v0, v1)\n"
                 "b2:\n  v2:i64 = add 5, 1\n  br b3(5, v2)\n"
                 "b3(v3:i64, v4:i64):\n  v5:i64 = add v3, 1\n  ret v4\n");
    return t.failures;
}

/* the first of two parameters removed, with its arguments */
int remove_parameter()
{
    Case t("remove-parameter",
           "b0:\n  v0:i64 = param 0.0\n  br b1(7, v0)\n"
           "b1(v1:i64, v2:i64):\n  v3:i64 = add v2, 2\n  ret v3\n");
    uint32_t param0 = t.at(0, 0), br = t.at(0, 1);
    uint32_t p1 = t.at(1, 1), add = t.at(1, 2), ret = t.at(1, 3);
    uint32_t arg = t.f.extra[t.f.insns[br].c + 1];
    vir::Editor ed(&t.f);

    ed.block_restart(1);
    ed.copy(p1);
    ed.copy(add);
    ed.copy(ret);
    ed.block_restart(0);
    ed.copy(param0);
    ed.insert(branch(&t.f, 1, &arg, 1), br);
    t.finish(ed, "b0:\n  v0:i64 = param 0.0\n  br b1(v0)\n"
                 "b1(v1:i64):\n  v2:i64 = add v1, 2\n  ret v2\n");
    return t.failures;
}

/* a block made unreachable still branches to a block that gains a parameter: its br has too
   few arguments, and finish must not rename the words after its list (here a call's) */
int unreachable_branch()
{
    Case t("unreachable-branch",
           "b0:\n  v0:i64 = param 0.0\n  brif v0, b1, b2\n"
           "b1:\n  br b3\n"
           "b2:\n  br b3\n"
           "b3:\n  ret v0\n");
    uint32_t param0 = t.at(0, 0), brif = t.at(0, 1), ret = t.at(3, 0);
    uint32_t br1 = t.at(1, 0);
    vir::Editor ed(&t.f);

    /* b2's br keeps its empty list; the word after it is a value that is replaced below */
    t.f.insns[t.at(2, 0)].c = t.f.extra_count;
    uint32_t word = vir::extra_add(&t.f, &param0, 1);
    t.f.insns[brif].c = t.f.insns[brif].b;
    vir::analyses_invalidate(&t.f); /* (an edge changed in place) */
    ed.block_restart(0);
    uint32_t entry = ed.copy(param0);
    uint32_t nine = ed.insert(constant(9), brif);
    ed.copy(brif);
    ed.block_restart(3);
    uint32_t p = ed.insert(parameter(), ret);
    ed.copy(ret);
    ed.block_restart(1);
    ed.insert(branch(&t.f, 3, &nine, 1), br1);
    t.finish(ed, "b0:\n  v0:i64 = param 0.0\n  brif v0, b1, b1\n"
                 "b1:\n  br b2(9)\n"
                 "b2(v1:i64):\n  ret v0\n");
    t.check(t.f.extra[word] == param0 && entry != param0 && p,
            "finish renamed a word that is no operand");
    return t.failures;
}

/* instructions inserted and dropped, constants made in a block merged with the ones the
   function has, an unused one gone */
int insert_and_drop()
{
    Case t("insert-and-drop",
           "b0:\n  v0:i64 = param 0.0\n  v1:i64 = add v0, 4\n"
           "  v2:i64 = mul v1, 1\n  ret v2\n");
    uint32_t param0 = t.at(0, 0), add = t.at(0, 1), mul = t.at(0, 2),
             ret = t.at(0, 3);
    vir::Editor ed(&t.f);

    ed.block_restart(0);
    ed.copy(param0);
    uint32_t four = ed.insert(constant(4), add);
    ed.insert(constant(123), add);
    uint32_t sum = ed.insert(binary(vir::Op::Add, param0, four), add);
    ed.copy(ret);
    ed.replace(add, sum);
    ed.replace(mul, add);
    t.check(ed.resolve(mul) == sum, "resolve does not follow a chain");
    /* a replacement made after a resolve still reaches what led to it */
    ed.replace(add, four);
    t.check(ed.resolve(mul) == four, "resolve kept a shortcut");
    ed.replace(add, sum);
    t.finish(ed, "b0:\n  v0:i64 = param 0.0\n  v1:i64 = add v0, 4\n"
                 "  ret v1\n");
    t.check(t.f.constant_count == 2, "the constants are not merged");
    return t.failures;
}

/* a long chain of replacements: every use reads its end */
int long_chain()
{
    constexpr uint32_t LENGTH = 200;
    common::Buffer body = {.p = nullptr};

    common::buffer_string_append(&body, "b0:\n  v0:i64 = param 0.0\n");
    for (uint32_t i = 1; i <= LENGTH; i++)
        common::buffer_format_append(&body, "  v%u:i64 = add v%u, 0\n", i,
                                     i - 1);
    common::buffer_format_append(&body, "  ret v%u\n%c", LENGTH, 0);
    Case t("long-chain", body.p);
    uint32_t param0 = t.at(0, 0), ret = t.at(0, LENGTH + 1);
    vir::Editor ed(&t.f);

    ed.block_restart(0);
    ed.copy(param0);
    ed.copy(ret);
    for (uint32_t i = LENGTH; i; i--)
        ed.replace(param0 + i, param0 + i - 1);
    t.finish(ed, "b0:\n  v0:i64 = param 0.0\n  ret v0\n");
    free(body.p);
    return t.failures;
}

/* a copy keeps its original's source location, a new instruction takes the named one's */
int source_locations()
{
    Case t("source-locations",
           "b0:\n  v0:i64 = param 0.0\n  v1:i64 = add v0, 1\n"
           "  v2:i64 = add v1, 2\n  ret v2\n");
    uint32_t param0 = t.at(0, 0), a = t.at(0, 1), b = t.at(0, 2),
             ret = t.at(0, 3);

    t.f.location_count = 0;
    for (uint32_t i = 0; i < 4; i++)
        t.f.locations[t.f.location_count++] = {.first = param0 + i,
                                               .source_location = 10 * (i + 1)};
    vir::Editor ed(&t.f);

    ed.block_restart(0);
    ed.copy(param0);
    ed.copy(b);
    uint32_t first = ed.copy(a);
    ed.insert(binary(vir::Op::Sub, first, first), param0);
    ed.copy(ret);
    /* b before a is not valid VIR; put b after, as a pass that reorders would */
    ed.block_restart(0);
    ed.copy(ed.resolve(param0));
    uint32_t a2 = ed.copy(ed.resolve(a));
    ed.insert(binary(vir::Op::Sub, a2, a2), param0);
    ed.copy(ed.resolve(b));
    ed.copy(ed.resolve(ret));
    t.finish(ed, "b0:\n  v0:i64 = param 0.0\n  v1:i64 = add v0, 1\n"
                 "  v2:i64 = sub v1, v1\n  v3:i64 = add v1, 2\n  ret v3\n");
    constexpr std::array<uint32_t, 5> want = {10, 20, 10, 30, 40};
    uint32_t run = 0;
    for (uint32_t i = 0; i < 5; i++) {
        while (run + 1 < t.f.location_count &&
               t.f.locations[run + 1].first <= t.at(0, i))
            run++;
        t.check(t.f.location_count &&
                    t.f.locations[run].source_location == want[i],
                "a source location");
    }
    return t.failures;
}

/* the limits: nothing is appended without an open block, and a block takes no more
   parameters than its count holds; finish then fails */
int limits()
{
    int failures = 0;
    {
        Case t("no-open-block", "b0:\n  v0:i64 = param 0.0\n  ret v0\n");
        vir::Editor ed(&t.f);

        ed.insert(constant(1), t.at(0, 0));
        t.check(ed.failed && !ed.finish() && vir::is_failed(),
                "an append with no block open did not fail");
        failures += t.failures;
    }
    {
        Case t("too-many-parameters", "b0:\n  v0:i64 = param 0.0\n  ret v0\n");
        vir::Editor ed(&t.f);

        ed.block_add(0);
        for (uint32_t i = 0; i < vir::MAX_BPARAM; i++)
            ed.insert(parameter(), t.at(0, 0));
        t.check(!ed.failed, "the last parameter failed");
        ed.insert(parameter(), t.at(0, 0));
        t.check(ed.failed && !ed.finish(),
                "one parameter too many did not fail");
        failures += t.failures;
    }
    return failures;
}

/* vir::inline_calls over a unit whose last function calls the others */
struct Inlining {
    vir::Unit unit = {.version = 0};
    vir::Function f = {};

    Inlining(const char *body, size_t size)
    {
        vir::ParseError error{};

        vir::unit_init(&unit);
        if (!vir::parse(&unit, body, size, &error)) {
            printf("selftest: inline: %u:%u: %s\n", error.line, error.col,
                   error.message.data());
            exit(1);
        }
        vir::function_load(&f, &unit, unit.functions.size() - 1);
    }

    ~Inlining()
    {
        vir::unit_free(&unit);
    }

    static const vir::Function *callee(void *context, uint32_t symbol,
                                       const vir::CallSite * /*site*/)
    {
        const vir::Unit &u = static_cast<Inlining *>(context)->unit;

        for (uint32_t i = 0; i + 1 < u.functions.size(); i++)
            if (u.function_symbols[i] == symbol)
                return &u.functions[i];
        return nullptr;
    }

    static bool never_returns(void *context, uint32_t symbol)
    {
        const vir::Function *g = callee(context, symbol, nullptr);
        return g && vir::never_returns(g);
    }

    uint32_t run(uint32_t caller_max = 1000)
    {
        vir::InlineHost host = {.context = this,
                                .callee = callee,
                                .never_returns = never_returns,
                                .caller_max = caller_max,
                                .caller_always_max = caller_max,
                                .rounds = 1};
        return vir::inline_calls(&f, host);
    }
};

constexpr const char *INLINE_HEAD =
    "vir 1\ntarget arm64-linux\nextern @g\nextern @p1\nextern @p2\n"
    "sig %i = (int) -> int\n";
constexpr const char *INLINE_EH_BODY =
    "b0:\n  v0:i64 = param 0.0\n"
    "  v1:i64 = invoke @g %i (v0) -> b1 unwind b2\n"
    "b1:\n  ret v1\n"
    "b2 lpad:\n  v2:multi = landingpad cleanup\n"
    "  v3:ptr = proj v2, 0\n  resume v3\n}\n";

int inline_calls()
{
    int failures = 0;
    {
        /* two personalities: the callee with the second stays a call */
        common::Buffer text = {.p = nullptr};

        common::buffer_format_append(&text,
                                     "%sfunc @a %%i personality @p1 {\n%s"
                                     "func @b %%i personality @p2 {\n%s",
                                     INLINE_HEAD, INLINE_EH_BODY,
                                     INLINE_EH_BODY);
        common::buffer_string_append(
            &text, "func @f %i {\nb0:\n  v0:i64 = param 0.0\n"
                   "  v1:i64 = call @a %i (v0)\n  v2:i64 = call @b %i (v1)\n"
                   "  ret v2\n}\n");
        Inlining t(text.p, text.n);
        free(text.p);
        if (t.run() != 1 ||
            t.f.personality != t.unit.functions[0].personality) {
            printf("selftest: inline: two personalities in one function\n");
            failures++;
        }
    }
    {
        /* a pointer passed for an i64, and an i64 returned for a pointer, have the same bits */
        common::Buffer text = {.p = nullptr};

        common::buffer_string_append(&text, INLINE_HEAD);
        common::buffer_string_append(
            &text, "func @a %i {\nb0:\n  v0:i64 = param 0.0\n"
                   "  v1:i64 = add v0, 8\n  ret v1\n}\n"
                   "func @f %i {\nb0:\n  v0:ptr = param 0.0\n"
                   "  v1:ptr = call @a %i (v0)\n  v2:i64 = load.8u v1\n"
                   "  ret v2\n}\n");
        Inlining t(text.p, text.n);
        free(text.p);
        common::Buffer why = {.p = nullptr};
        if (t.run() != 1 || vir::verify(&t.f, &t.unit, &why, 5)) {
            printf("selftest: inline: a pointer for an i64\n");
            failures++;
        }
        free(why.p);
    }
    {
        /* a callee without a `ret`: what is behind its call goes, the block it led to as well */
        common::Buffer text = {.p = nullptr};

        common::buffer_string_append(&text, INLINE_HEAD);
        common::buffer_string_append(
            &text, "func @a %i {\nb0:\n  v0:i64 = param 0.0\n"
                   "  v1:i64 = call @g %i (v0)\n  trap\n}\n"
                   "func @f %i {\nb0:\n  v0:i64 = param 0.0\n"
                   "  v1:i64 = call @a %i (v0)\n  v2:i64 = call @g %i (v1)\n"
                   "  br b1\nb1:\n  ret v2\n}\n");
        Inlining t(text.p, text.n);
        free(text.p);
        t.run(0);
        if (t.f.block_count != 1 || !vir::never_returns(&t.f)) {
            printf("selftest: inline: code behind a call that never returns\n");
            failures++;
        }
    }
    {
        /* no room for the copy's extra words: a failure, and the words
           there are stay as they were */
        common::Buffer text = {.p = nullptr};

        common::buffer_string_append(&text, INLINE_HEAD);
        common::buffer_string_append(
            &text, "func @a %i {\nb0:\n  v0:i64 = param 0.0\n"
                   "  v1:i64 = call @g %i (v0)\n  ret v1\n}\n"
                   "func @f %i {\nb0:\n  v0:i64 = param 0.0\n"
                   "  v1:i64 = call @a %i (v0)\n  ret v1\n}\n");
        Inlining t(text.p, text.n);
        free(text.p);
        common::Buffer words = {.p = nullptr};
        size_t n = static_cast<size_t>(t.f.extra_count) * 4;

        common::buffer_append(&words, t.f.extra, n);
        t.f.extra_count = vir::MAX_EXTRA;
        t.run();
        if (!vir::is_failed() || memcmp(words.p, t.f.extra, n)) {
            printf("selftest: inline: extra words changed after a failure\n");
            failures++;
        }
        free(words.p);
    }
    {
        /* a callee brings the callees it inlines in turn: @a is 3 instructions, but with @c's 40
           it does not fit a caller that holds 40 (@f stays a call to @a, which is not copied) */
        common::Buffer text = {.p = nullptr};

        common::buffer_string_append(&text, INLINE_HEAD);
        common::buffer_string_append(
            &text, "func @c %i {\nb0:\n  v0:i64 = param 0.0\n");
        for (uint32_t i = 1; i <= 40; i++)
            common::buffer_format_append(&text, "  v%u:i64 = add v%u, 1\n", i,
                                         i - 1);
        common::buffer_string_append(&text, "  ret v40\n}\n");
        common::buffer_string_append(
            &text, "func @a %i {\nb0:\n  v0:i64 = param 0.0\n"
                   "  v1:i64 = call @c %i (v0)\n  ret v1\n}\n"
                   "func @f %i {\nb0:\n  v0:i64 = param 0.0\n"
                   "  v1:i64 = call @a %i (v0)\n  ret v1\n}\n");
        Inlining t(text.p, text.n);
        free(text.p);
        if (t.run(40) != 0) {
            printf("selftest: inline: a callee's own callees count against the "
                   "caller's room\n");
            failures++;
        }
    }
    {
        /* a caller with no room still takes a callee about the size of its call, as nothing may
           be left of it, but not one of 40 instructions */
        common::Buffer text = {.p = nullptr};

        common::buffer_string_append(&text, INLINE_HEAD);
        common::buffer_string_append(
            &text, "func @c %i {\nb0:\n  v0:i64 = param 0.0\n");
        for (uint32_t i = 1; i <= 40; i++)
            common::buffer_format_append(&text, "  v%u:i64 = add v%u, 1\n", i,
                                         i - 1);
        common::buffer_string_append(&text, "  ret v40\n}\n");
        common::buffer_string_append(
            &text, "func @a %i {\nb0:\n  v0:i64 = param 0.0\n"
                   "  v1:i64 = add v0, 1\n  ret v1\n}\n"
                   "func @f %i {\nb0:\n  v0:i64 = param 0.0\n"
                   "  v1:i64 = call @c %i (v0)\n  v2:i64 = call @a %i (v1)\n"
                   "  v3:i64 = call @a %i (v2)\n  ret v3\n}\n");
        Inlining t(text.p, text.n);
        free(text.p);
        if (t.run(4) != 2) {
            printf(
                "selftest: inline: a full caller takes small leaves alone\n");
            failures++;
        }
    }
    {
        /* a call through a slot written once is a call of what was written; written twice, or with
           its address handed on, it is not */
        struct Case {
            const char *body;
            uint32_t inlined;
        };
        constexpr auto cases = std::to_array<Case>({
            {.body = "  store.8 $0, @a align 8\n", .inlined = 1},
            {.body = "  store.8 $1, @a align 8\n  v1:ptr = load.8 $1 align 8\n"
                     "  store.8 $0, v1 align 8\n",
             .inlined = 1},
            {.body = "  store.8 $0, @g align 8\n  store.8 $0, @a align 8\n",
             .inlined = 0},
            {.body = "  store.8 $0, @a align 8\n  store.8 $1, $0 align 8\n",
             .inlined = 0},
            {.body = "  store.8 $0, @a align 8 volatile\n", .inlined = 0},
            {.body =
                 "  store.8 $0, @a align 8\n  store.4 $0 + 4, 0:i32 align 4\n",
             .inlined = 0},
        });
        for (const auto &test : cases) {
            common::Buffer text = {.p = nullptr};
            uint32_t next = 1;

            if (strstr(test.body, "v1"))
                next = 2;
            common::buffer_format_append(
                &text,
                "%sfunc @a %%i {\nb0:\n  v0:i64 = param 0.0\n"
                "  v1:i64 = add v0, 1\n  ret v1\n}\n"
                "func @f %%i {\n  slot $0 size 8 align 8\n"
                "  slot $1 size 8 align 8\nb0:\n  v0:i64 = param 0.0\n%s"
                "  v%u:ptr = load.8 $0 align 8\n"
                "  v%u:i64 = call v%u %%i (v0)\n  ret v%u\n}\n",
                INLINE_HEAD, test.body, next, next + 1, next, next + 1);
            Inlining t(text.p, text.n);
            free(text.p);
            if (t.run() != test.inlined) {
                printf("selftest: inline: a call through a slot after\n%s",
                       test.body);
                failures++;
            }
        }
    }
    return failures;
}

/* what finish keeps of the analyses, through vir::pass_run's check of it: block 0 rebuilt, with
   its branch as it was, to b2 on both ways through the editor, or so in place and not said */
enum class EdgeEdit { None, Rebuilt, InPlace, InPlaceSaid };
EdgeEdit edge_edit;

bool edge_edit_run(vir::Function *f, vir::PassContext *ctx)
{
    if (!vir::cfg_build(f) || !vir::dominators_build(f))
        return false;
    const uint32_t first = f->blocks[0].first,
                   last = first + f->blocks[0].insn_count - 1;
    vir::Insn branch = f->insns[last];
    vir::Editor ed(f);

    branch.b = branch.c;
    if (edge_edit == EdgeEdit::InPlace || edge_edit == EdgeEdit::InPlaceSaid)
        f->insns[last] = branch;
    if (edge_edit == EdgeEdit::InPlaceSaid)
        vir::analyses_invalidate(f);
    ed.block_restart(0);
    for (uint32_t v = first; v < last; v++)
        ed.copy(v);
    if (edge_edit == EdgeEdit::Rebuilt)
        ed.insert(branch, last);
    else
        ed.copy(last);
    ctx->changes += ed.changes;
    return ed.finish();
}

int analyses_kept()
{
    int failures = 0;

    for (EdgeEdit edit : {EdgeEdit::None, EdgeEdit::Rebuilt, EdgeEdit::InPlace,
                          EdgeEdit::InPlaceSaid}) {
        Case t("analyses-kept", "b0:\n  v0:i64 = param 0.0\n  brif v0, b1, b2\n"
                                "b1:\n  br b3\n"
                                "b2:\n  br b3\n"
                                "b3:\n  ret v0\n");
        const vir::PassInfo pass = {.name = "edge-edit", .run = edge_edit_run};
        vir::PassContext context = {.budget = 1, .checked = true};
        std::array<char, 200> error = {};

        edge_edit = edit;
        t.check(
            vir::pass_run(&t.f, &pass, &context, error.data(), error.size()),
            "the edit did not finish");
        /* (finish's own check found it: a later edit in the pass could hide it from the one after
           the pass) */
        t.check(static_cast<bool>(strstr(error.data(), "an edit changed")) ==
                    (edit == EdgeEdit::InPlace),
                "the check of the kept analyses is wrong");
        t.check(t.verified(), "the result is not valid");
        t.check(t.f.block_count == (3u + (edit == EdgeEdit::None)),
                "the block that lost its last edge");
        failures += t.failures;
    }
    return failures;
}

/* a full table of debug values: the function stays, without the values of its variables */
int debug_values_full()
{
    Case t("debug values full",
           "b0:\n  v0:i64 = param 0.0\n  v1:i64 = add v0, 1\n  ret v1\n");
    vir::Function *f = &t.f;

    while (f->debug_value_count < vir::MAX_DEBUG_VALUE)
        vir::debug_value_add(f, 1, 2); /* (2: the parameter) */
    t.check(f->debug_values[7].value == 2, "a record has no value");
    t.check(!vir::debug_value_add(f, 2, 2), "a record past the end");
    t.check(!vir::is_failed(), "the function failed");
    bool without = true;
    for (const auto &d : common::vspan(f->debug_values, f->debug_value_count))
        without = without && !d.value;
    t.check(without, "a variable kept an old value");
    f->debug_value_count = 1; /* (as after a pass that drops records) */
    t.check(!vir::debug_value_add(f, 2, 2), "a value after some were lost");
    f->debug_value_count = 0;
    return t.failures;
}

} // namespace

int virtest::edit_selftest()
{
    return split_block() + redirect_edge() + add_parameter() +
           remove_parameter() + unreachable_branch() + insert_and_drop() +
           long_chain() + source_locations() + limits() + inline_calls() +
           debug_values_full() + analyses_kept();
}
