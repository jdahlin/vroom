/*
 * The gcc-directives suite: the DejaGnu subset the GCC suites are collected with (gcc-directives.cpp),
 * one case per rule of the old src/scripts/test-torture-directives.py, which tested the Python copy of it.
 * A case is a directive text and what `dg_configure` makes of it ("ACTION FLAGS", or "refused"); the
 * legacy `.x` scripts and the default-options rule are cases too.  Selectors name x86-64 triples, so
 * the cases that depend on the target are dropped on another host at collection.
 */
#include "check.h"
#include "collector.h"
#include "port/tree.h"
#include "gcc-directives.h"
#include <array>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace vtest_suite
{

namespace
{

enum class Kind { Configure, Legacy };

struct DirectiveCase {
    const char *name;
    Kind kind;
    bool x86_only;
    bool torture; /* no suite default flags */
    const char *source;
    const char *expected;
};

constexpr std::array<DirectiveCase, 40> cases = {{
    {.name = "triple-x86",
     .kind = Kind::Configure,
     .x86_only = true,
     .torture = true,
     .source = "{ dg-options \"-A\" { target x86_64-*-linux* } }",
     .expected = "compile -A"},
    {.name = "triple-aarch64",
     .kind = Kind::Configure,
     .x86_only = true,
     .torture = true,
     .source = "{ dg-options \"-A\" { target aarch64*-*-* } }",
     .expected = "compile"},
    {.name = "triple-arm",
     .kind = Kind::Configure,
     .x86_only = true,
     .torture = true,
     .source = "{ dg-options \"-A\" { target arm*-*-* } }",
     .expected = "compile"},
    {.name = "capability-int32",
     .kind = Kind::Configure,
     .x86_only = false,
     .torture = true,
     .source = "{ dg-options \"-A\" { target int32 } }",
     .expected = "compile -A"},
    {.name = "capability-stdint-types",
     .kind = Kind::Configure,
     .x86_only = false,
     .torture = true,
     .source = "{ dg-options \"-A\" { target stdint_types } }",
     .expected = "compile -A"},
    {.name = "capability-inf",
     .kind = Kind::Configure,
     .x86_only = false,
     .torture = true,
     .source = "{ dg-options \"-A\" { target inf } }",
     .expected = "compile -A"},
    {.name = "capability-inff",
     .kind = Kind::Configure,
     .x86_only = false,
     .torture = true,
     .source = "{ dg-options \"-A\" { target inff } }",
     .expected = "compile -A"},
    {.name = "unknown-not",
     .kind = Kind::Configure,
     .x86_only = false,
     .torture = true,
     .source = "{ dg-options \"-A\" { target { ! mystery } } }",
     .expected = "refused"},
    {.name = "known-false-and",
     .kind = Kind::Configure,
     .x86_only = true,
     .torture = true,
     .source = "{ dg-options \"-A\" { target { m68k-*-* && coldfire_fpu } } }",
     .expected = "compile"},
    {.name = "unknown-and",
     .kind = Kind::Configure,
     .x86_only = true,
     .torture = true,
     .source = "{ dg-options \"-A\" { target { x86_64-*-* && mystery } } }",
     .expected = "refused"},
    {.name = "unknown-or-known-true",
     .kind = Kind::Configure,
     .x86_only = true,
     .torture = true,
     .source = "{ dg-options \"-A\" { target { mystery || x86_64-*-* } } }",
     .expected = "compile -A"},
    {.name = "conditional-flags",
     .kind = Kind::Configure,
     .x86_only = true,
     .torture = true,
     .source =
         "/* { dg-options \"-msse\" { target { i?86-*-* x86_64-*-* } } } */",
     .expected = "compile -msse"},
    {.name = "conditional-flags-unknown",
     .kind = Kind::Configure,
     .x86_only = false,
     .torture = true,
     .source = "/* { dg-options \"-msse\" { target { ! mystery } } } */",
     .expected = "refused"},
    {.name = "options-replace-defaults",
     .kind = Kind::Configure,
     .x86_only = true,
     .torture = false,
     .source = "{ dg-options \"-msse\" { target { i?86-*-* x86_64-*-* } } }",
     .expected = "compile -msse"},
    {.name = "options-keep-defaults",
     .kind = Kind::Configure,
     .x86_only = true,
     .torture = false,
     .source = "{ dg-additional-options \"-g\" }",
     .expected = "compile -ansi -pedantic-errors -g"},
    {.name = "options-not-applicable-keep-defaults",
     .kind = Kind::Configure,
     .x86_only = true,
     .torture = false,
     .source = "{ dg-options \"-msse\" { target { i?86-*-* } } }",
     .expected = "compile -ansi -pedantic-errors"},
    {.name = "skip-other-target",
     .kind = Kind::Configure,
     .x86_only = false,
     .torture = true,
     .source = "{ dg-skip-if \"bpf only\" { bpf-*-* } }",
     .expected = "compile"},
    {.name = "skip-all",
     .kind = Kind::Configure,
     .x86_only = false,
     .torture = true,
     .source = "{ dg-skip-if \"all\" { *-*-* } }",
     .expected = "refused"},
    {.name = "xfail-all",
     .kind = Kind::Configure,
     .x86_only = false,
     .torture = true,
     .source = "{ dg-xfail-if \"known bug\" { *-*-* } }",
     .expected = "compile"},
    {.name = "skip-all-with-flags",
     .kind = Kind::Configure,
     .x86_only = false,
     .torture = true,
     .source = R"({ dg-skip-if "flags" { *-*-* } { "-O2" } })",
     .expected = "refused"},
    {.name = "skip-other-target-with-flags",
     .kind = Kind::Configure,
     .x86_only = false,
     .torture = true,
     .source = R"({ dg-skip-if "flags" { bpf-*-* } { "-O2" } })",
     .expected = "compile"},
    {.name = "do-run",
     .kind = Kind::Configure,
     .x86_only = false,
     .torture = true,
     .source = "{ dg-do run }",
     .expected = "run"},
    {.name = "do-unsupported-action",
     .kind = Kind::Configure,
     .x86_only = false,
     .torture = true,
     .source = "{ dg-do preprocess }",
     .expected = "refused"},
    {.name = "do-unknown-selector",
     .kind = Kind::Configure,
     .x86_only = false,
     .torture = true,
     .source = "{ dg-do run { target mystery } }",
     .expected = "refused"},
    {.name = "do-other-target",
     .kind = Kind::Configure,
     .x86_only = false,
     .torture = true,
     .source = "{ dg-do run { target m68k-*-* } }",
     .expected = "refused"},
    {.name = "do-twice",
     .kind = Kind::Configure,
     .x86_only = false,
     .torture = true,
     .source = "{ dg-do run }\n{ dg-do run }",
     .expected = "refused"},
    {.name = "error-directive",
     .kind = Kind::Configure,
     .x86_only = false,
     .torture = true,
     .source = "{ dg-error \"message\" }",
     .expected = "refused"},
    {.name = "require-unknown-target",
     .kind = Kind::Configure,
     .x86_only = false,
     .torture = true,
     .source = "{ dg-require-effective-target mystery }",
     .expected = "refused"},
    {.name = "require-int128",
     .kind = Kind::Configure,
     .x86_only = false,
     .torture = true,
     .source = "{ dg-require-effective-target int128 }",
     .expected = "compile"},
    {.name = "malformed-unterminated-string",
     .kind = Kind::Configure,
     .x86_only = false,
     .torture = true,
     .source = "{ dg-options \"unterminated }",
     .expected = "refused"},
    {.name = "malformed-unterminated-brace",
     .kind = Kind::Configure,
     .x86_only = false,
     .torture = true,
     .source = "{ dg-options \"-g\"",
     .expected = "refused"},
    {.name = "malformed-two-on-a-line",
     .kind = Kind::Configure,
     .x86_only = false,
     .torture = true,
     .source = "{ dg-do compile } { dg-options \"-g\" }",
     .expected = "refused"},
    {.name = "nested-list-selector",
     .kind = Kind::Configure,
     .x86_only = true,
     .torture = true,
     .source = "{ dg-options \"-A\" { target { ia32 && sse2_runtime } } }",
     .expected = "compile"},
    {.name = "target-changing-options",
     .kind = Kind::Configure,
     .x86_only = false,
     .torture = true,
     .source = "{ dg-options \"-m32\" }",
     .expected = "refused"},
    {.name = "legacy-flags",
     .kind = Kind::Legacy,
     .x86_only = false,
     .torture = true,
     .source = "set additional_flags -fno-builtin-abs\nreturn 0\n",
     .expected = "flags -fno-builtin-abs"},
    {.name = "legacy-false-guard",
     .kind = Kind::Legacy,
     .x86_only = false,
     .torture = true,
     .source =
         "load_lib target-supports.exp\nif [istarget \"nvptx-*-*\"] {\nreturn "
         "1\n}\nreturn 0\n",
     .expected = "no flags"},
    {.name = "legacy-unknown",
     .kind = Kind::Legacy,
     .x86_only = false,
     .torture = true,
     .source = "set unknown_flag 1\nreturn 0\n",
     .expected = "refused"},
    {.name = "legacy-return-only",
     .kind = Kind::Legacy,
     .x86_only = false,
     .torture = true,
     .source = "return 0\n",
     .expected = "no flags"},
    {.name = "legacy-comments",
     .kind = Kind::Legacy,
     .x86_only = false,
     .torture = true,
     .source = "# a comment\n\nset additional_flags \"-a -b\"\nreturn 0\n",
     .expected = "flags -a -b"},
    {.name = "legacy-extra-tcl",
     .kind = Kind::Legacy,
     .x86_only = false,
     .torture = true,
     .source = "set additional_flags -a\nputs hello\nreturn 0\n",
     .expected = "refused"},
}};

/* the fixture: the scratch directory, made empty */
struct DirectiveContext {
    char *directory = nullptr;
};

Options suite_options;
FixtureRef<DirectiveContext> workspace;

const char *workspace_up(FixtureFrame &, DirectiveContext &c)
{
    c.directory = text_format("%s/gcc-directives", suite_options.out_directory);
    if (!port::tree_remove(c.directory) || !port::tree_make(c.directory))
        return "cannot make the scratch directory";
    return nullptr;
}

char *joined(const char *head, common::vector<char *> &flags)
{
    char *text = text_dup(head);
    for (int i = 0; i < std::ssize(flags); i++)
        text = text_format("%s %s", text, flags[i]);
    return text;
}

char *judge_directives(void *, const Instance &instance)
{
    const DirectiveContext &context = instance.get(workspace);
    const char *name = instance.test;
    const DirectiveCase *c = nullptr;
    for (const DirectiveCase &k : cases)
        if (!strcmp(k.name, name))
            c = &k;
    if (!c)
        return text_format("%s: no such case", name);
    char *actual = nullptr;
    if (c->kind == Kind::Configure) {
        DgConfiguration out;
        dg_configure(c->source, c->torture, &out);
        if (!out.action)
            actual = text_dup("refused");
        else
            actual = joined(out.action, out.flags);
    } else {
        char *path = text_format("%s/%s.x", context.directory, c->name);
        FILE *f = fopen(path, "w");
        if (!f)
            return text_format("%s: cannot write %s", c->name, path);
        fputs(c->source, f);
        fclose(f);
        common::vector<char *> flags;
        bool present = false;
        const char *why = dg_legacy_options(path, "0", &flags, &present);
        if (why)
            actual = text_dup("refused");
        else if (!flags.empty())
            actual = joined("flags", flags);
        else
            actual = text_dup("no flags");
    }
    if (strcmp(actual, c->expected))
        return text_format(R"(%s: expected "%s", got "%s")", c->name,
                           c->expected, actual);
    return nullptr;
}

int run_directives(const Host &h, const Options &o)
{
    suite_options = o;
    Collector collector;
    workspace = collector.fixtures().add<DirectiveContext, workspace_up>(
        "workspace", FixtureSuite);
    bool x86 = !strncmp(h.triple, "x86_64", 6);
    for (const DirectiveCase &c : cases) {
        if (c.x86_only && !x86)
            collector.drop(text_format("%s: names x86-64 triples", c.name));
        else
            collector.test(c.name).uses({workspace});
    }
    return collector_run("gcc-directives", collector, judge_directives, nullptr,
                         o, false);
}

Suite directives_suite = {.name = "gcc-directives",
                          .about = "the DejaGnu subset the GCC suites use "
                                   "(gcc-directives.cpp)",
                          .run = run_directives};
SuiteRegistration directives_registration(&directives_suite);

} // namespace

} // namespace vtest_suite
