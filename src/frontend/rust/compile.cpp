/*
 * compile.cpp: one crate through the front end: read, parsed, checked and
 * lowered (lower.h), then compiled (frontend/c/ast-builder.h).
 */
#include "frontend/rust/compile.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "lower.h"

namespace rust
{

/* whether the sysroot has core's sources (rustup's rust-src).  path: the
   stand-in's, as if it were next to them */
static bool find_core(Unit &unit, const CompileOptions &options,
                      const char *&path)
{
    constexpr std::string_view sources =
        "/lib/rustlib/src/rust/library/core/src/";
    if (!options.sysroot)
        return false;
    const char *directory =
        unit.pool.text(options.sysroot, strlen(options.sysroot), sources.data(),
                       sources.size(), "");
    size_t length = strlen(directory);
    if (!unit.is_readable(unit.pool.text(directory, length, "", 0, "lib.rs")))
        return false;
    path = unit.pool.text(directory, length, "", 0, "<core>");
    return true;
}

/* core and the crate as modules, parsed, and their names bound */
static bool read_crates(Unit &unit, const CompileOptions &options)
{
    intern_keywords(unit);
    unit.core = unit.pool.make<Module>();
    unit.core->in_core = true;
    unit.root = unit.pool.make<Module>();
    unit.externs = unit.pool.make<Module>();
    /* (alloc's part of the library is not there yet) */
    for (const char *name : {"core", "std"})
        unit.define(unit.externs, unit.intern(name))->submodule = unit.core;
    const char *path = "<core>";
    bool has_core = find_core(unit, options, path);
    std::string_view library = prelude_source(has_core);
    parse_crate(unit, unit.add_source(path, library.data(), library.size()),
                unit.core);
    if (unit.errors)
        return false;
    for (Module *m : unit.modules) {
        if (m->parent != unit.core)
            continue;
        if (unit.is_named(m->name, "prelude"))
            unit.std_prelude = m;
        else if (unit.is_named(m->name, "__library"))
            unit.library = m;
    }
    VCHECK(unit.std_prelude && unit.library);
    uint32_t &source = unit.main_source;
    if (options.text) {
        source =
            unit.add_source(options.path, options.text, options.text_length);
    } else if (!unit.load(options.path, source)) {
        dprintf(options.errfd, "error: couldn't read `%s`: %s\n", options.path,
                strerror(errno));
        return false;
    }
    parse_crate(unit, source, unit.root);
    if (unit.errors)
        return false;
    collect_items(unit);
    return !unit.errors;
}

int compile(const CompileOptions &options, pp::Context *p,
            const cc::Options *code)
{
    Unit unit;
    unit.directory = options.directory;
    unit.target = code->target;
    unit.is_msvc = options.is_msvc;
    unit.has_debug_assertions = !code->opt;
    unit.errfd = options.errfd;
    bool is_read = read_crates(unit, options);
    /* (-MD: its modules' files; the root is the job's main file) */
    for (size_t i = unit.main_source + 1; i < unit.sources.size(); i++)
        pp::dependency_note(p, unit.sources[i].path, 0);
    if (!is_read)
        return 1;
    Program program(unit);
    cc::Context *c = cc::ast_builder_open(p, code);
    ObjectUnit object(*c);
    bool is_lowered = CrateLowering(program, object).run();
    int failed = 1;
    if (is_lowered) {
        failed = 0;
        /* (-fsyntax-only: checked as it was lowered) */
        if (code->emit && cc::ast_builder_emit(c))
            failed = 1;
    }
    cc::ast_builder_close(c);
    return failed;
}

} // namespace rust
