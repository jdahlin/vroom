/*
 * compile.cpp: one crate through the front end: read, parsed, checked and
 * lowered (lower.h), then compiled (frontend/cplusplus/c/ast-builder.h).
 */
module;

#include <algorithm>
#include <array>
#include <errno.h>
#include <limits>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string_view>
#include "common/fail.h"

module rust;

import :internal;
import :check;
import :lower;

extern "C++" {

namespace rust
{

/* the sources of Rust's library in the sysroot (rustup's rust-src) */
struct Sources {
    bool has_core = false; /* and alloc */
    bool has_standard = false;
    bool is_newer = false; /* 1.101's, not 1.49's */
    /* where `library/core` and the like are, ended by a slash */
    const char *directory = "";
    std::string_view lock; /* the newer one's Cargo.lock */
};

/* the crates that std is made of, beside core and alloc: rust-src leaves them
   out (src/scripts/fetch-testsuites.sh rust-src) */
struct Vendored {
    const char *name;
    std::string_view path; /* `*`: the version that Cargo.lock has */
    uint32_t edition = 2018;
    const char *needs = nullptr; /* another one that is read on demand */
};
static constexpr auto vendored = std::to_array<Vendored>({
    {.name = "cfg_if", .path = "vendor/cfg-if/src/lib.rs"},
    {.name = "libc", .path = "vendor/libc/src/lib.rs", .edition = 2015},
    {.name = "hashbrown", .path = "vendor/hashbrown/src/lib.rs"},
});

static constexpr const char *unwinding = "panic_unwind";
static constexpr auto newer_vendored = std::to_array<Vendored>({
    {.name = "libc",
     .path = "library/vendor/libc-*/src/lib.rs",
     .edition = 2021},
    {.name = "hashbrown",
     .path = "library/vendor/hashbrown-*/src/lib.rs",
     .edition = 2024},
    {.name = "unwind", .path = "library/unwind/src/lib.rs", .edition = 2021},
    {.name = unwinding,
     .path = "library/panic_unwind/src/lib.rs",
     .edition = 2021},
});
/* ... in its place with -Cpanic=abort */
static constexpr Vendored aborting = {.name = "panic_abort",
                                      .path = "library/panic_abort/src/lib.rs",
                                      .edition = 2021};
/* those that are read if the program names them */
static constexpr auto on_demand = std::to_array<Vendored>({
    {.name = "getopts",
     .path = "library/vendor/getopts-*/src/lib.rs",
     .edition = 2021},
    {.name = "test",
     .path = "library/test/src/lib.rs",
     .edition = 2024,
     .needs = "getopts"},
    {.name = "rustc_literal_escaper",
     .path = "library/vendor/rustc-literal-escaper-*/src/lib.rs",
     .edition = 2021},
    {.name = "proc_macro",
     .path = "library/proc_macro/src/lib.rs",
     .edition = 2024,
     .needs = "rustc_literal_escaper"},
});

static common::VspanRange<const Vendored> crates_of(const Sources &sources)
{
    if (sources.is_newer)
        return newer_vendored;
    return vendored;
}

static const char *file_of(Unit &unit, const Sources &sources,
                           std::string_view path)
{
    return unit.pool.text(sources.directory, strlen(sources.directory),
                          path.data(), path.size(), "");
}

/* what sources.lock says behind `version = ` of the package */
static std::string_view version_of(const Sources &sources,
                                   std::string_view package)
{
    constexpr std::string_view of_name = "name = \"",
                               of_version = "\"\nversion = \"";
    std::string_view rest = sources.lock;
    size_t at = 0;
    while ((at = rest.find(of_name)) != std::string_view::npos) {
        rest.remove_prefix(at + of_name.size());
        if (!rest.starts_with(package))
            continue;
        rest.remove_prefix(package.size());
        if (!rest.starts_with(of_version))
            continue;
        rest.remove_prefix(of_version.size());
        return {rest.data(), rest.find('"')};
    }
    return {};
}

static const char *file_of(Unit &unit, const Sources &sources,
                           const Vendored &crate)
{
    const size_t star = crate.path.find('*');
    if (star == std::string_view::npos)
        return file_of(unit, sources, crate.path);
    /* (library/vendor/NAME-*) */
    std::string_view before{crate.path.data(), star}, behind = crate.path;
    behind.remove_prefix(star + 1);
    std::string_view package = before;
    package.remove_prefix(before.rfind('/') + 1);
    package.remove_suffix(1);
    const std::string_view version = version_of(sources, package);
    const std::string_view path = unit.pool.text(
        before.data(), before.size(), version.data(), version.size(), "");
    return file_of(unit, sources,
                   unit.pool.text(path.data(), path.size(), behind.data(),
                                  behind.size(), ""));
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
    found.is_newer =
        unit.is_readable(file_of(unit, found, "library/core/src/range.rs"));
    found.has_standard = found.has_core;
    uint32_t lock = 0;
    if (found.is_newer &&
        unit.load(file_of(unit, found, "library/Cargo.lock"), lock))
        found.lock = {unit.sources[lock].text, unit.sources[lock].length};
    for (const Vendored &crate : crates_of(found))
        found.has_standard =
            found.has_standard && unit.is_readable(file_of(unit, found, crate));
    return found;
}

/* the library's own */
static uint32_t edition_of(const Sources &sources)
{
    if (sources.is_newer)
        return 2024;
    return 2018;
}

static Module *library_crate(Unit &unit, uint32_t edition)
{
    auto *root = unit.pool.make<Module>();
    root->in_core = true;
    root->edition = edition;
    return root;
}

/* a crate's name, known to the library's crates or to all others */
static void define_crate(Unit &unit, Module *among, const char *name,
                         Module *root)
{
    unit.define(among, unit.intern(name))->submodule = root;
}

/* the k#fn that the crate's text has */
static void gate_keywords(Unit &unit, const Module &crate)
{
    for (const Location at : unit.forced_keywords)
        unit.gate(crate, at, "forced_keywords",
                  "forced keywords are experimental");
    unit.forced_keywords.clear();
}

static bool parse_file(Unit &unit, const CompileOptions &options,
                       const char *path, Module *root, uint32_t &source)
{
    if (!unit.load(path, source)) {
        unit.say("couldn't read `%s`: %s", path, strerror(errno));
        return false;
    }
    parse_crate(unit, source, root);
    gate_keywords(unit, *root);
    return true;
}

/* the methods called name of the types' own that the module has */
static void leave_out(Unit &unit, const Module *of, const char *name)
{
    for (Impl *i : unit.impls) {
        if (i->module != of || i->trait_path)
            continue;
        OwnedArray<Function *> kept;
        for (Function *f : i->functions)
            if (!unit.is_named(f->name, name))
                kept.push_back(f);
        i->functions = unit.pool.list(kept);
    }
}

/* what the modules of core or alloc that are there have in later versions */
static void read_newer(Unit &unit, const Sources &sources, Module *crate)
{
    if (sources.is_newer)
        return;
    for (const NewerSource &newer : newer_sources(crate == unit.alloc)) {
        if (newer.needs_library && !sources.has_core)
            continue;
        Module *into = nullptr;
        for (Module *m : unit.modules)
            if (m->parent == crate && unit.is_named(m->name, newer.module))
                into = m;
        if (into && newer.replaced)
            leave_out(unit, into, newer.replaced);
        if (into)
            parse_crate(unit,
                        unit.add_source(
                            file_of(unit, sources, "library/core/src/<newer>"),
                            newer.text.data(), newer.text.size()),
                        into);
    }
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
    read_newer(unit, sources, unit.alloc);
    if (sources.has_standard)
        for (Vendored crate : crates_of(sources)) {
            if (options.panic_aborts && crate.name == unwinding)
                crate = aborting;
            Module *root = library_crate(unit, crate.edition);
            define_crate(unit, unit.library_externs, crate.name, root);
            if (!parse_file(unit, options, file_of(unit, sources, crate), root,
                            source))
                return false;
        }
    const StandardSource standard =
        standard_source(sources.has_standard, sources.is_newer);
    for (const std::string_view text : standard)
        if (!text.empty())
            parse_crate(
                unit,
                unit.add_source(file_of(unit, sources, "library/std/src/<std>"),
                                text.data(), text.size()),
                unit.standard);
    return true;
}

Module *crate_on_demand(Unit &unit, Name name)
{
    const Definitions *known = unit.definitions(unit.library_externs, name);
    if (known)
        return known->submodule;
    const Vendored *wanted = nullptr;
    for (const Vendored &crate : on_demand)
        if (unit.is_named(name, crate.name))
            wanted = &crate;
    if (!wanted || !unit.library_directory)
        return nullptr;
    if (wanted->needs && !crate_on_demand(unit, unit.intern(wanted->needs)))
        return nullptr;
    const Sources sources{.directory = unit.library_directory,
                          .lock = unit.library_lock};
    Module *root = library_crate(unit, wanted->edition);
    define_crate(unit, unit.library_externs, wanted->name, root);
    uint32_t source = 0;
    if (!unit.load(file_of(unit, sources, *wanted), source))
        return nullptr;
    parse_crate(unit, source, root);
    const SourceText &last = unit.sources[unit.sources.size() - 1];
    unit.late_crates.push_back(
        {.first = unit.sources[source].base, .last = last.base + last.length});
    return root;
}

void read_portable_simd(Unit &unit)
{
    if (unit.has_portable_simd || !unit.library_directory)
        return;
    unit.has_portable_simd = true;
    const Sources sources{.directory = unit.library_directory};
    const PortableSimd text = portable_simd_source();
    const uint32_t source =
        unit.add_source(file_of(unit, sources, "library/core/src/<simd>"),
                        text.of_core.data(), text.of_core.size());
    parse_crate(unit, source, unit.core);
    if (unit.has_standard_files)
        parse_crate(
            unit,
            unit.add_source(file_of(unit, sources, "library/std/src/<simd>"),
                            text.of_standard.data(), text.of_standard.size()),
            unit.standard);
    const SourceText &last = unit.sources[unit.sources.size() - 1];
    unit.late_crates.push_back(
        {.first = unit.sources[source].base, .last = last.base + last.length});
}

/* the crate's macros as a program */
static bool make_macro_program(Unit &unit)
{
    Module *own = crate_on_demand(unit, unit.intern("proc_macro"));
    if (!own) {
        unit.error({.at = unit.sources[unit.main_source].base}, nullptr,
                   "a crate of procedural macros needs Rust's library "
                   "(--sysroot)");
        return false;
    }
    Module *bridge = nullptr;
    for (Module *m = own->first_inner; m; m = m->next_inner)
        if (unit.is_named(m->name, "bridge"))
            bridge = m;
    VCHECK(bridge);
    const std::string_view serving = macro_serving_source();
    const uint32_t source =
        unit.add_source("<serving>", serving.data(), serving.size());
    unit.own_source_end = unit.sources[source].base;
    parse_crate(unit, source, bridge);
    auto *program = unit.pool.make<Module>();
    program->name = unit.intern("__macros");
    program->parent = unit.root;
    program->in_core = true;
    program->edition = 2024;
    unit.add(program);
    const std::string_view main = macro_program_source(unit);
    parse_crate(unit, unit.add_source("<macros>", main.data(), main.size()),
                program);
    for (Function *f : unit.functions)
        if (f->module == program)
            unit.main = f;
    return !unit.errors;
}

/* the words of one --cfg, read as Rust: an identifier, which = and a string may
   follow */
static void read_condition(Unit &unit, std::string_view words,
                           OwnedArray<Condition> &out)
{
    const uint32_t source =
        unit.add_source("--cfg", words.data(), words.size());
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
        return;
    }
    Condition made{.name = tokens[0].name, .has_value = has_value};
    if (has_value)
        made.value = tokens[2].literal->text;
    out.push_back(made);
}

/* the next of texts that each end in a NUL */
static std::string_view next_text(std::string_view &from)
{
    const std::string_view text(from.data(), from.find('\0'));
    from.remove_prefix(text.size() + 1);
    return text;
}

std::string_view library_condition(std::string_view words)
{
    while (!words.empty()) {
        const std::string_view one = next_text(words);
        if (one.starts_with("__on_broken_pipe"))
            return one;
    }
    return {};
}

static bool read_conditions(Unit &unit, std::string_view words)
{
    OwnedArray<Condition> found;
    while (!words.empty())
        read_condition(unit, next_text(words), found);
    if (unit.is_test)
        found.push_back({.name = unit.intern("test")});
    unit.root->conditions = unit.pool.list(found);
    return !unit.errors;
}

/* a crate that --extern names */
struct External {
    Name name;
    const char *path = nullptr;
    Module *root = nullptr;
    SaidChecks checks;
};

/* --crate-name=NAME, --remap-path-prefix=FROM=TO and --remap-path-scope=SCOPES;
   what is wrong with it, or null */
static const char *read_own_option(Unit &unit, std::string_view text,
                                   Module &root)
{
    constexpr std::string_view prefix = "--remap-path-prefix=",
                               scope = "--remap-path-scope=",
                               given = "--crate-name=", apart = "--crate-id=";
    if (text.starts_with(apart)) {
        text.remove_prefix(apart.size());
        if (!is_crate_name(text))
            return "that is not a name for a crate";
        root.name =
            unit.intern(unit.pool.text(text.data(), text.size(), "", 0, ""));
        return nullptr;
    }
    if (text.starts_with(given)) {
        text.remove_prefix(given.size());
        if (!is_crate_name(text))
            return "that is not a name for a crate";
        root.crate_name =
            unit.intern(unit.pool.text(text.data(), text.size(), "", 0, ""));
        return nullptr;
    }
    if (text.starts_with(prefix)) {
        text.remove_prefix(prefix.size());
        const size_t end = text.rfind('=');
        if (end == std::string_view::npos)
            return "--remap-path-prefix must contain '=' between FROM and TO";
        OwnedArray<Remapping> all;
        for (const Remapping &r : root.remappings)
            all.push_back(r);
        const std::string_view from = text.substr(0, end);
        text.remove_prefix(end + 1);
        all.push_back({.from = from, .to = text});
        root.remappings = unit.pool.list(all);
        return nullptr;
    }
    if (!text.starts_with(scope))
        return "expected `NAME=OPTION`, one that a crate may have of its own";
    text.remove_prefix(scope.size());
    root.remaps_messages = root.remaps_program = false;
    while (!text.empty()) {
        const size_t end = std::min(text.find(','), text.size());
        const std::string_view name = text.substr(0, end);
        text.remove_prefix(end);
        if (!text.empty())
            text.remove_prefix(1);
        const bool is_all = name == "all";
        if (is_all || name == "macro" || name == "object")
            root.remaps_program = true;
        if (is_all || name == "diagnostics")
            root.remaps_messages = true;
        if (!is_all && name != "macro" && name != "object" &&
            name != "diagnostics" && name != "documentation" &&
            name != "debuginfo" && name != "coverage")
            return "argument for `--remap-path-scope` must be a comma "
                   "separated list of scopes: `macro`, `diagnostics`, "
                   "`documentation`, `debuginfo`, `coverage`, `object`, `all`";
    }
    return nullptr;
}

/* what the program's functions check, but for what the crate's options say */
static void use_checks(Unit &unit, const SaidChecks &said, Module &root)
{
    Checks own = unit.checks[0];
    if (said.debug_assertions)
        own.has_debug_assertions = own.overflow = own.misuse =
            *said.debug_assertions;
    own.overflow = said.overflow.value_or(own.overflow);
    own.contracts = said.contracts.value_or(own.contracts);
    own.misuse = said.misuse.value_or(own.misuse);
    root.checks = 0;
    while (root.checks < unit.checks.size() &&
           !(unit.checks[root.checks] == own))
        root.checks++;
    if (root.checks == unit.checks.size())
        unit.checks.push_back(own);
}

bool is_crate_name(std::string_view text)
{
    bool is_name = !text.empty() && (text[0] < '0' || text[0] > '9');
    for (const char c : text)
        is_name =
            is_name && ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                        (c >= '0' && c <= '9') || c == '_');
    return is_name;
}

/* --allow, --warn, --deny, --forbid and --cap-lints, in their order */
static bool read_levels(Unit &unit, std::string_view rest)
{
    while (!rest.empty()) {
        const auto kind = static_cast<LevelOption>(rest.front());
        std::string_view names = next_text(rest);
        names.remove_prefix(1);
        LintLevel level = LintLevel::Allow;
        if (kind == LevelOption::Warn || kind == LevelOption::Always)
            level = LintLevel::Warn;
        else if (kind == LevelOption::Deny)
            level = LintLevel::Deny;
        else if (kind == LevelOption::Forbid)
            level = LintLevel::Forbid;
        if (kind == LevelOption::Highest) {
            unit.highest_level = LintLevel::Forbid;
            if (names == "allow")
                unit.highest_level = LintLevel::Allow;
            else if (names == "warn")
                unit.highest_level = LintLevel::Warn;
            else if (names != "deny" && names != "forbid") {
                unit.say("unknown lint level: `%s`", names.data());
                return false;
            }
            continue;
        }
        /* (a name is also written with `-` for each `_`) */
        const char *text =
            unit.pool.text(names.data(), names.size(), "", 0, "");
        OwnedArray<char> name;
        for (; *text; text++) {
            char c = *text;
            if (c == '-')
                c = '_';
            name.push_back(c);
        }
        OwnedArray<Lint> found;
        lints_named({name.data(), name.size()}, found);
        for (const Lint lint : found)
            unit.command_levels.push_back(
                {.lint = lint,
                 .level = level,
                 .is_final =
                     kind == LevelOption::Always || kind == LevelOption::Forbid,
                 .is_group = !is_lint({name.data(), name.size()})});
        unit.has_levels = true;
    }
    return true;
}

/* --extern-use: `NAME=CRATE`, the name that `user` has for a crate given
   before; nothing: it uses none.  What is wrong, or null */
static const char *read_use(Unit &unit, std::string_view text,
                            const OwnedArray<External> &found, Module &user)
{
    if (!user.externs)
        user.externs = unit.pool.make<Module>();
    if (text.empty())
        return nullptr;
    const size_t end = std::min(text.find('='), text.size());
    const std::string_view name = text.substr(0, end);
    text.remove_prefix(end);
    if (!is_crate_name(name) || text.size() < 2)
        return "expected `USER=NAME=CRATE`";
    text.remove_prefix(1);
    for (const External &e : found)
        if (e.name ==
            unit.intern(unit.pool.text(text.data(), text.size(), "", 0, ""))) {
            const Name known = unit.intern(
                unit.pool.text(name.data(), name.size(), "", 0, ""));
            unit.define(user.externs, known)->submodule = e.root;
            unit.entry(known).is_crate = true;
            return nullptr;
        }
    return "no `--extern` before it names the crate that is used";
}

/* --extern-env: `VARIABLE=VALUE` */
static const char *read_variable(Unit &unit, const char *text, Module &of)
{
    const std::string_view all = text;
    const size_t end = all.find('=');
    if (!end || end == std::string_view::npos)
        return "expected `NAME=VARIABLE=VALUE`";
    OwnedArray<Variable> variables;
    for (const Variable &v : of.variables)
        variables.push_back(v);
    variables.push_back({.name = all.substr(0, end), .value = text + end + 1});
    of.variables = unit.pool.list(variables);
    return nullptr;
}

/* the crates of --extern, and what --extern-edition and --extern-cfg say of
   them; the caller reads them */
static bool find_externals(Unit &unit, const CompileOptions &options,
                           OwnedArray<External> &found)
{
    std::string_view rest = options.externals;
    while (!rest.empty()) {
        const char *option = rest.data();
        const auto kind = static_cast<ExternalOption>(*option);
        std::string_view text = next_text(rest);
        text.remove_prefix(1);
        std::string_view name = text;
        if (const size_t end = text.find('='); end != std::string_view::npos)
            name.remove_suffix(text.size() - end);
        const char *value = text.data() + name.size();
        if (*value)
            value++;
        const Name id =
            unit.intern(unit.pool.text(name.data(), name.size(), "", 0, ""));
        External *known = nullptr;
        for (External &e : found)
            if (e.name == id)
                known = &e;
        const char *problem = nullptr;
        OwnedArray<Condition> conditions;
        switch (kind) {
        case ExternalOption::Path:
            if (!is_crate_name(name) || !*value)
                problem = "expected `NAME=FILE.rs`, a crate's root file, or "
                          "`NAME=PROGRAM`, its macros";
            else if (known)
                problem = "the crate is given twice";
            else
                found.push_back({.name = id,
                                 .path = value,
                                 .root = unit.pool.make<Module>()});
            if (problem)
                break;
            known = &found[found.size() - 1];
            known->root->name = id;
            known->root->order = found.size();
            known->root->edition = options.edition;
            /* (what cargo asks for in a crate that is not the user's) */
            known->root->allows_overflow = true;
            break;
        case ExternalOption::Edition:
            if (!known)
                problem = "no `--extern` before it names the crate";
            else if (strlen(value) != 4 || !is_edition(atoi(value)))
                problem = "expected `NAME=EDITION`";
            else
                known->root->edition = static_cast<uint32_t>(atoi(value));
            break;
        case ExternalOption::Condition:
            if (!known) {
                problem = "no `--extern` before it names the crate";
                break;
            }
            for (const Condition &c : known->root->conditions)
                conditions.push_back(c);
            read_condition(unit, value, conditions);
            known->root->conditions = unit.pool.list(conditions);
            break;
        case ExternalOption::Option:
            if (name == "crate")
                problem = read_own_option(unit, value, *unit.root);
            else if (!known)
                problem = "no `--extern` before it names the crate";
            else if (!read_check(value, known->checks))
                problem = read_own_option(unit, value, *known->root);
            break;
        case ExternalOption::Use:
            if (name == "crate")
                problem = read_use(unit, value, found, *unit.root);
            else if (known)
                problem = read_use(unit, value, found, *known->root);
            else
                problem = "no `--extern` before it names the crate";
            break;
        case ExternalOption::Variable:
            if (known)
                problem = read_variable(unit, value, *known->root);
            else
                problem = "no `--extern` before it names the crate";
            break;
        }
        if (problem) {
            unit.say("invalid `--extern` argument: `%.*s` (%s)",
                     static_cast<int>(text.size()), text.data(), problem);
            unit.errors++;
        }
    }
    for (const External &e : found)
        use_checks(unit, e.checks, *e.root);
    return !unit.errors;
}

/* the crates of --extern in their order: a macro is known where it is called */
static bool read_externals(Unit &unit, const CompileOptions &options,
                           const OwnedArray<External> &externals)
{
    for (const External &e : externals) {
        unit.define(unit.externs, e.name)->submodule = e.root;
        unit.entry(e.name).is_crate = true;
    }
    for (const External &e : externals) {
        uint32_t source = 0;
        const bool is_text = std::string_view(e.path).ends_with(".rs");
        if (!is_text && !start_macros(unit, e.path, e.root))
            return false;
        if (is_text)
            unit.source_crates.push_back(e.root);
        if (is_text &&
            (!parse_file(unit, options, e.path, e.root, source) || unit.is_cut))
            return false;
    }
    return true;
}

/* core and what else the library has, parsed.  Of the options only those that
   LibraryImage::find_identity() has are asked here */
static bool read_library_crates(Unit &unit, const CompileOptions &options)
{
    intern_keywords(unit);
    unit.root = unit.pool.make<Module>();
    unit.root->order = std::numeric_limits<uint32_t>::max();
    if (const std::string_view asked = library_condition(options.configuration);
        !asked.empty()) {
        OwnedArray<Condition> found;
        read_condition(
            unit, unit.pool.text(asked.data(), asked.size(), "", 0, ""), found);
        unit.root->conditions = unit.pool.list(found);
    }
    unit.nestings.push_back(0);
    unit.externs = unit.pool.make<Module>();
    unit.library_externs = unit.pool.make<Module>();
    const Sources sources = find_library(unit, options);
    const uint32_t edition = edition_of(sources);
    unit.core = library_crate(unit, edition);
    define_built_in_macros(unit);
    Module *standard = unit.core;
    const char *path = "<core>";
    if (sources.has_core) {
        unit.alloc = library_crate(unit, edition);
        standard = unit.standard = library_crate(unit, edition);
        define_crate(unit, unit.externs, "alloc", unit.alloc);
        define_crate(unit, unit.library_externs, "alloc", unit.alloc);
        define_crate(unit, unit.library_externs, "alloc_crate", unit.alloc);
        path = file_of(unit, sources, "library/core/src/<core>");
    }
    for (Module *among : {unit.externs, unit.library_externs}) {
        define_crate(unit, among, "core", unit.core);
        define_crate(unit, among, "std", standard);
    }
    unit.has_library = sources.has_core;
    unit.has_standard_files = sources.has_standard;
    unit.has_newer_library = sources.is_newer;
    unit.unwinds =
        sources.is_newer && sources.has_standard && !options.panic_aborts;
    if (unit.has_newer_library) {
        unit.library_directory = sources.directory;
        unit.library_lock = sources.lock;
    }
    const std::string_view text =
        prelude_source(unit.pool, sources.has_core, sources.is_newer);
    parse_crate(unit, unit.add_source(path, text.data(), text.size()),
                unit.core);
    const std::string_view arch = arch_source(
        unit.architecture() == "aarch64", sources.has_core && sources.is_newer);
    parse_crate(
        unit,
        unit.add_source(file_of(unit, sources, "library/core/src/<arch>"),
                        arch.data(), arch.size()),
        unit.core);
    read_newer(unit, sources, unit.core);
    if (sources.has_core && !read_library(unit, options, sources))
        return false;
    if (unit.is_cut)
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
    collect_items(unit);
    return true;
}

/* what is there before the crate itself: what its options say, and the crates
   that it uses */
static bool read_used(Unit &unit, const CompileOptions &options)
{
    unit.root->edition = options.edition;
    for (std::string_view rest = options.paths; !rest.empty();)
        if (const char *problem =
                read_own_option(unit, next_text(rest), *unit.root)) {
            unit.say("%s", problem);
            return false;
        }
    OwnedArray<External> externals;
    if (!read_conditions(unit, options.configuration) ||
        !find_externals(unit, options, externals))
        return false;
    if (unit.is_test) {
        const std::string_view tests = testing_source();
        parse_crate(unit, unit.add_source("<test>", tests.data(), tests.size()),
                    unit.library);
    }
    if (unit.is_macros)
        if (Module *known = crate_on_demand(unit, unit.intern("proc_macro")))
            define_crate(unit, unit.externs, "proc_macro", known);
    unit.first_source = unit.sources.size();
    if (!read_externals(unit, options, externals))
        return false;
    name_crates(unit);
    return true;
}

/* the crate parsed, and the names of all bound */
static bool read_program(Unit &unit, const CompileOptions &options)
{
    uint32_t &source = unit.main_source;
    bool is_there = true;
    for (std::string_view left = options.attributes; !left.empty();) {
        const size_t end = left.find('\0');
        is_there =
            parse_crate_attribute(unit, left.substr(0, end), unit.root) &&
            is_there;
        left.remove_prefix(end + 1);
    }
    if (!is_there) {
        source = unit.add_source(options.path, "", 0);
        parse_crate(unit, source, unit.root);
    } else if (options.text) {
        source =
            unit.add_source(options.path, options.text, options.text_length);
        unit.forced_keywords.clear();
        parse_crate(unit, source, unit.root);
        gate_keywords(unit, *unit.root);
    } else if (!parse_file(unit, options, options.path, unit.root, source)) {
        return false;
    }
    if (unit.is_cut)
        return false;
    /* (they have statics: one object has to have them for all crates) */
    if (options.part == MadePart::StandardLibrary)
        for (const Vendored &crate : on_demand)
            static_cast<void>(crate_on_demand(unit, unit.intern(crate.name)));
    if (options.is_macros && !make_macro_program(unit))
        return false;
    const std::string_view of_tests = test_main_source(unit);
    if (!of_tests.empty()) {
        const uint32_t made =
            unit.add_source("<test>", of_tests.data(), of_tests.size());
        unit.made_from = unit.sources[made].base;
        parse_crate(unit, made, unit.root);
        if (unit.is_cut)
            return false;
    }
    collect_items(unit);
    check_ambiguous(unit);
    return true;
}

/* (a library's image has another compilation's) */
static void use_options(Unit &unit, const CompileOptions &options,
                        const cc::Options &code, bool has_crates)
{
    unit.directory = options.directory;
    unit.target = code.target;
    unit.is_msvc = options.is_msvc;
    unit.is_library = options.is_library;
    unit.is_macros = options.is_macros;
    unit.is_test = options.is_test;
    unit.is_built = code.emit != 0;
    unit.made_part = options.part;
    /* (the crates that are there have theirs) */
    if (!has_crates) {
        unit.checks.clear();
        unit.checks.push_back(options.checks);
    }
    unit.debug_format = options.debug_format;
    unit.messages = options.messages;
    unit.errfd = options.errfd;
}

/* std's own functions call the program's */
static bool changes_library(const Unit &unit)
{
    bool changes =
        unit.allocator || unit.panic_handler || unit.allocation_handler;
    for (const Implementation &one : unit.implementations)
        changes = changes || !unit.is_in_core(one.at);
    return changes;
}

/* the library's functions check what its release has */
static void use_library_checks(Unit &unit)
{
    uint32_t release = 0;
    while (release < unit.checks.size() && !(unit.checks[release] == Checks{}))
        release++;
    if (release == unit.checks.size())
        unit.checks.push_back(Checks{});
    for (Module *m : unit.modules)
        if (m->in_core && !m->parent)
            m->checks = release;
}

static void define_mark(const Unit &unit, const CompileOptions &options,
                        ObjectUnit &object)
{
    OwnedArray<char> name;
    const Module *crate = nullptr;
    if (unit.made_part == MadePart::OneCrate)
        crate = unit.root;
    LibraryObject::write_mark(unit, LibraryObject::identity_of(unit, options),
                              crate, name);
    StaticData byte = {};
    byte.bytes.push_back(1);
    object.define_data(name, byte, 1, true, true);
}

/* the texts that what is read of the options refers to, in the unit's memory */
static void keep_texts(Unit &unit, CompileOptions &options)
{
    for (std::string_view *text : {&options.configuration, &options.externals,
                                   &options.levels, &options.paths})
        *text = {unit.pool.text(text->data(), text->size(), "", 0, ""),
                 text->size()};
}

int compile(const CompileOptions &given, pp::Context *p,
            const cc::Options *code)
{
    CompileOptions options = given;
    LibraryImage image(options, code->target);
    Unit &unit = image.unit();
    use_options(unit, options, *code, image.has_crates());
    if (image.keeps_crates())
        keep_texts(unit, options);
    const bool has_library =
        image.is_loaded() || read_library_crates(unit, options);
    if (!image.finish(has_library && !unit.errors) ||
        (!image.has_crates() && !read_levels(unit, options.levels)))
        return 1;
    /* (what the library's text asks for is in it) */
    MacroAnswers answers(LibraryObject::identity_of(unit, options),
                         options.macro_answers != nullptr);
    answers.read(options.directory, options.crate_objects);
    unit.answers = &answers;
    bool is_read = has_library;
    if (is_read && !image.has_crates()) {
        is_read = read_used(unit, options);
        image.keep_crates(is_read && !unit.errors);
    }
    is_read = is_read && read_program(unit, options);
    end_macros(unit);
    if (is_read && options.macro_answers)
        answers.write(*options.macro_answers);
    /* (-MD: its modules' files; the root is the job's main file) */
    for (size_t i = unit.first_source; i && i < unit.sources.size(); i++)
        if (i != unit.main_source &&
            !unit.is_of_late_crate(unit.sources[i].base))
            pp::dependency_note(p, unit.sources[i].path, 0);
    if (!is_read) {
        unit.report_gates();
        return 1;
    }
    LibraryObject library;
    /* (a program that has its own part of the library makes all of it) */
    if (options.library_object && options.part != MadePart::StandardLibrary &&
        !changes_library(unit) && !library.open(unit, options))
        return 1;
    if (unit.made_part == MadePart::OneCrate) {
        unit.follows_crates = unit.is_built;
        for (const Module *crate : unit.source_crates)
            unit.follows_crates &= library.has_crate(crate);
    }
    if (unit.has_newer_library &&
        (unit.made_part == MadePart::StandardLibrary || library.is_open()))
        use_library_checks(unit);
    Program program(unit);
    cc::Unit *c = cc::ast_builder_open(p, code);
    ObjectUnit object(*c);
    bool is_lowered = CrateLowering(program, object, library).run();
    /* (without it nobody uses the object: it is of a crate that needs one that
       has none) */
    if (unit.made_part == MadePart::StandardLibrary ||
        (unit.made_part == MadePart::OneCrate && unit.is_built &&
         unit.follows_crates))
        define_mark(unit, options, object);
    unit.report_gates();
    check_style(unit);
    check_unused_macros(unit);
    check_unused_imports(unit);
    check_keyword_names(unit);
    check_macro_variables(unit);
    check_lifetime_uses(program);
    check_dead_code(program);
    unit.report_lints();
    is_lowered = is_lowered && !unit.errors;
    int failed = 1;
    if (is_lowered) {
        failed = 0;
        c = codegen::codegen_built_unit_reread(c);
        /* (-fsyntax-only: checked as it was lowered) */
        if (code->emit && codegen::codegen_built_unit_emit(c))
            failed = 1;
    }
    codegen::codegen_built_unit_close(c);
    return failed;
}

} // namespace rust

} // extern "C++"
