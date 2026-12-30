/*
 * v++ --lint, the naming check: a file-scope function or object defined in a file named on the
 * command line must carry its module's prefix (doc/STYLE.md, "Module prefixes").
 *
 * Runs once at the end of the TU (cc_translation_unit_run), on the symbol table the parse built anyway: no AST is
 * kept for it and nothing runs unless cc_options.lint is set (only `v++ --lint`, driver/cmdline.cpp).
 * The module is the file's path after its last "src/": the longest directory in the table below
 * decides.  A file outside the table (bin/, test/, tools/, headers/, a file not under
 * src/ at all) is not checked: no finding.  Names in headers the file includes are not checked,
 * and neither are declarations without a definition (a prototype of a library function).
 * `main` and names starting with two underscores are exempt.  Each finding is a warning
 * [-Wvcc-lint-naming] whose text names the expected prefix; no fix-it, since the new name is
 * not unambiguous.
 */
module;

#include <array>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

module cc;

import :internal;

extern "C++" {

namespace cc
{

struct LintModule {
    const char *dir; /* after src/, with the trailing slash */
    const char *prefix
        [3]; /* any of these (NULL ends); "v" is the common/ rule: v + facility + _ */
};

/* longest directory first within one parent (codegen/walk/ before codegen/) */
static const auto lint_modules = std::to_array<const LintModule>({
    {.dir = "common/", .prefix = {"v"}},
    {.dir = "port/", .prefix = {"v"}},
    {.dir = "frontend/lex/", .prefix = {"lex_"}},
    {.dir = "frontend/pp/", .prefix = {"pp_"}},
    {.dir = "frontend/cplusplus/c/", .prefix = {"cc_", "ast_"}},
    {.dir = "diag/", .prefix = {"diag_"}},
    {.dir = "codegen/walk/", .prefix = {"walk_"}},
    {.dir = "codegen/rec/", .prefix = {"record_"}},
    {.dir = "codegen/vir/", .prefix = {"virbuild_"}},
    {.dir = "codegen/", .prefix = {"codegen_"}},
    {.dir = "vir/", .prefix = {"vir_"}},
    {.dir = "as/", .prefix = {"as_"}},
    {.dir = "obj/", .prefix = {"obj_"}},
    {.dir = "ld/", .prefix = {"ld_"}},
    {.dir = "driver/", .prefix = {"driver_"}},
    {.dir = "arch/a64/", .prefix = {"a64_"}},
    {.dir = "arch/x64/", .prefix = {"x64_"}},
    {.dir = "platform/linux/", .prefix = {"elf_"}},
    {.dir = "platform/darwin/", .prefix = {"macho_"}},
});

/* the module of a path (name, len), NULL for a file the table does not cover */
static const LintModule *lint_module_of(const char *path, uint32_t len)
{
    const char *rest = nullptr;

    for (const char *s = path; s + 4 <= path + len; s++)
        if (!memcmp(s, "src/", 4) && (s == path || s[-1] == '/'))
            rest = s + 4;
    if (!rest)
        return nullptr;
    for (const auto &lint_module : lint_modules) {
        size_t n = strlen(lint_module.dir);

        if (static_cast<size_t>(path + len - rest) > n &&
            !memcmp(rest, lint_module.dir, n))
            return &lint_module;
    }
    return nullptr;
}

static bool lint_name_ok(const LintModule *m, const char *name, uint32_t len)
{
    if ((len == 4 && !memcmp(name, "main", 4)) ||
        (len >= 2 && name[0] == '_' && name[1] == '_'))
        return true;
    for (int k = 0; k < 3 && m->prefix[k]; k++) {
        size_t n = strlen(m->prefix[k]);

        if (n == 1) { /* v + facility + _ */
            const void *selected = nullptr;
            if (len > 2) {
                selected = memchr(name + 1, '_', len - 1);
            } else {
                selected = nullptr;
            }
            const char *u = static_cast<const char *>(selected);

            if (name[0] == 'v' && u && u > name + 1)
                return true;
        } else if (len > n && !memcmp(name, m->prefix[k], n))
            return true;
    }
    return false;
}

void lint_naming_report(cc::Context *c)
{
    static constexpr const char *const g[] = {"vcc-lint", nullptr};

    for (uint32_t i = 1; i < c->nsym; i++) {
        const cc::Sym *y = &c->syms[i];
        const LintModule *m = nullptr;
        const char *file = nullptr, *name = nullptr;
        uint32_t flen = 0, line = 0, col = 0, nlen = 0, at = 0;
        bool fn = y->kind == cc::AstSymbolFunction, defined = false;

        if ((y->kind != cc::AstSymbolVariable && !fn) || y->depth || !y->name ||
            cc::symbol_lookup(c, y->name) != i ||
            (y->flags & cc::AstSymbolFlagOverload))
            continue;
        for (uint32_t s = i; s; s = c->syms[s].next)
            defined |=
                (c->syms[s].flags & (fn ? cc::AstSymbolFlagDefined
                                        : (cc::AstSymbolFlagDefined |
                                           cc::AstSymbolFlagTentative))) != 0;
        if (y->defloc) {
            at = y->defloc;
        } else {
            at = y->loc;
        }
        if (!defined || !pp::location_is_in_main_file(c->p, at))
            continue;
        pp::location_describe(c->p, at, &file, &flen, &line, &col);
        m = lint_module_of(file, flen);
        name = cc::identifier_string(y->name);
        nlen = static_cast<uint32_t>(cc::identifier_length(y->name));
        if (!m || lint_name_ok(m, name, nlen))
            continue;
        {
            diag::Span r = {.b = at, .e = pp::token_end_find(c->p, at)};
            diag::Info d = {.what = "warning",
                            .loc = at,
                            .r = &r,
                            .nr = 1,
                            .fx = nullptr,
                            .nfx = 0,
                            .ms = name,
                            .mlen = nlen};
            char want[64] = "";

            for (int k = 0; k < 3 && m->prefix[k]; k++)
                snprintf(want + strlen(want), sizeof want - strlen(want),
                         "%s%s", k ? "' or '" : "",
                         m->prefix[k][1] ? m->prefix[k] : "v<facility>_");
            if (fn)
                diag::warning_report(
                    pp::diagnostics(c->p), "vcc-lint-naming", true, g, &d,
                    "function '%.*s' should be named '%s...' (module src/%s)",
                    static_cast<int>(nlen), name, want, m->dir);
            else
                diag::warning_report(
                    pp::diagnostics(c->p), "vcc-lint-naming", true, g, &d,
                    "global variable '%.*s' should be named "
                    "'%s...' (module src/%s)",
                    static_cast<int>(nlen), name, want, m->dir);
        }
    }
}

} // namespace cc

} // extern "C++"
