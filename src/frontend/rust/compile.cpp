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

/* the sources of Rust's library in the sysroot (rustup's rust-src) */
struct Sources {
    bool has_core = false; /* and alloc */
    bool has_standard = false;
    /* where `library/core` and the like are, ended by a slash */
    const char *directory = "";
};

/* the crates that std is made of, beside core and alloc: rust-src leaves them
   out (src/scripts/fetch-testsuites.sh rust-src) */
struct Vendored {
    const char *name;
    std::string_view path;
    uint32_t edition = 2018;
};
static constexpr auto vendored = std::to_array<Vendored>({
    {.name = "cfg_if", .path = "vendor/cfg-if/src/lib.rs"},
    {.name = "libc", .path = "vendor/libc/src/lib.rs", .edition = 2015},
    {.name = "hashbrown", .path = "vendor/hashbrown/src/lib.rs"},
});

static const char *file_of(Unit &unit, const Sources &sources,
                           std::string_view path)
{
    return unit.pool.text(sources.directory, strlen(sources.directory),
                          path.data(), path.size(), "");
}

static Sources find_library(Unit &unit, const CompileOptions &options)
{
    constexpr std::string_view directory = "/lib/rustlib/src/rust/";
    Sources found;
    if (!options.sysroot)
        return found;
    found.directory = unit.pool.text(options.sysroot, strlen(options.sysroot),
                                     directory.data(), directory.size(), "");
    found.has_core =
        unit.is_readable(file_of(unit, found, "library/core/src/lib.rs"));
    found.has_standard = found.has_core;
    for (const Vendored &crate : vendored)
        found.has_standard = found.has_standard &&
                             unit.is_readable(file_of(unit, found, crate.path));
    return found;
}

static Module *library_crate(Unit &unit)
{
    auto *root = unit.pool.make<Module>();
    root->in_core = true;
    root->edition = 2018;
    return root;
}

/* a crate's name, which only `in` knows unless that is null */
static void define_crate(Unit &unit, const char *name, Module *root, Module *in)
{
    Definitions *d = unit.define(unit.externs, unit.intern(name));
    d->submodule = root;
    d->type.visibility.in = in;
}

static bool parse_file(Unit &unit, const CompileOptions &options,
                       const char *path, Module *root, uint32_t &source)
{
    if (!unit.load(path, source)) {
        dprintf(options.errfd, "error: couldn't read `%s`: %s\n", path,
                strerror(errno));
        return false;
    }
    parse_crate(unit, source, root);
    return true;
}

/* alloc, std and the crates std needs */
static bool read_library(Unit &unit, const CompileOptions &options,
                         const Sources &sources)
{
    uint32_t source = 0;
    if (!parse_file(unit, options,
                    file_of(unit, sources, "library/alloc/src/lib.rs"),
                    unit.alloc, source))
        return false;
    if (sources.has_standard)
        for (const Vendored &crate : vendored) {
            Module *root = library_crate(unit);
            root->edition = crate.edition;
            define_crate(unit, crate.name, root, unit.standard);
            if (!parse_file(unit, options, file_of(unit, sources, crate.path),
                            root, source))
                return false;
        }
    const std::string_view text = standard_source(sources.has_standard);
    parse_crate(unit,
                unit.add_source(file_of(unit, sources, "library/std/src/<std>"),
                                text.data(), text.size()),
                unit.standard);
    return true;
}

/* the words of --cfg, each read as Rust: an identifier, which = and a string
   may follow */
static bool read_conditions(Unit &unit, std::string_view words)
{
    while (!words.empty()) {
        const size_t length = words.find('\0');
        const uint32_t source = unit.add_source("--cfg", words.data(), length);
        words.remove_prefix(length + 1);
        OwnedArray<Token> tokens;
        const SourceText text = unit.sources[source];
        tokenize(unit, text, tokens);
        /* (the last is End) */
        const bool has_value = tokens.size() == 4;
        if ((tokens.size() != 2 && !has_value) ||
            tokens[0].kind != TokenKind::Identifier ||
            (has_value && (tokens[1].kind != TokenKind::Equal ||
                           tokens[2].kind != TokenKind::String))) {
            unit.error({.at = text.base}, nullptr,
                       "invalid `--cfg` argument: `%s` (expected `key` or "
                       "`key=\"value\"`)",
                       text.text);
            continue;
        }
        Condition made{.name = tokens[0].name, .has_value = has_value};
        if (has_value)
            made.value = tokens[2].text;
        unit.configuration.append(made);
    }
    return !unit.errors;
}

/* core and the crate as modules, parsed, and their names bound */
static bool read_crates(Unit &unit, const CompileOptions &options)
{
    intern_keywords(unit);
    if (!read_conditions(unit, options.configuration))
        return false;
    unit.core = library_crate(unit);
    unit.root = unit.pool.make<Module>();
    unit.root->edition = options.edition;
    unit.externs = unit.pool.make<Module>();
    const Sources sources = find_library(unit, options);
    Module *standard = unit.core;
    const char *path = "<core>";
    if (sources.has_core) {
        unit.alloc = library_crate(unit);
        standard = unit.standard = library_crate(unit);
        define_crate(unit, "alloc", unit.alloc, nullptr);
        define_crate(unit, "alloc_crate", unit.alloc, unit.standard);
        path = file_of(unit, sources, "library/core/src/<core>");
    }
    define_crate(unit, "core", unit.core, nullptr);
    define_crate(unit, "std", standard, nullptr);
    const std::string_view text = prelude_source(sources.has_core);
    parse_crate(unit, unit.add_source(path, text.data(), text.size()),
                unit.core);
    if (sources.has_core && !read_library(unit, options, sources))
        return false;
    if (unit.errors)
        return false;
    for (Module *m : unit.modules) {
        if (m->parent == standard && unit.is_named(m->name, "prelude"))
            unit.std_prelude = m;
        /* (std's own files) */
        if (m->parent == standard && unit.is_named(m->name, "__prelude"))
            unit.std_prelude = m;
        if (m->parent == unit.core && unit.is_named(m->name, "__library"))
            unit.library = m;
    }
    VCHECK(unit.std_prelude && unit.library);
    uint32_t &source = unit.main_source;
    if (options.text) {
        source =
            unit.add_source(options.path, options.text, options.text_length);
        parse_crate(unit, source, unit.root);
    } else if (!parse_file(unit, options, options.path, unit.root, source)) {
        return false;
    }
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
    unit.is_library = options.is_library;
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
