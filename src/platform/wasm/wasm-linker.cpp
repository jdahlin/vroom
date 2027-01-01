/*
 * vlink's WebAssembly linker: the command line (wasm-ld's), the steps of a
 * link in wasm-ld's order (lld/wasm/Driver.cpp), messages, and the entry
 * points.  -shared and -pie are; -r is an error.
 */
#include "common/digest.h"
#include "common/itanium-demangle.h"
#include "ld/ld.h"
#include "wasm-linker-internal.h"
#include <algorithm>
#include <array>
#include <errno.h>
#include <stdlib.h>

namespace ld::wasmlink
{

/* ---------------- messages and text ---------------- */

inline constexpr uint32_t error_limit = 20;

static void report(Link *l, const char *kind, const char *format, va_list ap)
{
    /* lld's: a message of several lines stands apart from its neighbours */
    bool multiline = strchr(format, '\n') != nullptr;
    if (l->fatal ||
        message_say(l->host,
                    strcmp(kind, "warning") ? common::MessageLevel::Error
                                            : common::MessageLevel::Warning,
                    format, ap))
        return;
    if (l->reported && (multiline || l->last_multiline))
        fputc('\n', l->err);
    l->reported = true;
    l->last_multiline = multiline;
    fprintf(l->err, "%s: %s: ", l->program, kind);
    vfprintf(l->err, format, ap);
    fputc('\n', l->err);
}

static void error_count(Link *l)
{
    l->errors++;
    if (l->errors != error_limit)
        return;
    static constexpr const char *text = "too many errors emitted, stopping now "
                                        "(use --error-limit=0 to see all "
                                        "errors)";
    if (l->host)
        l->host->messages->take(l->host->messages->context, {.text = text});
    else
        fprintf(l->err, "%s: error: %s\n", l->program, text);
}

void error(Link *l, const char *format, ...)
{
    va_list ap{};
    va_start(ap, format);
    if (l->errors < error_limit)
        report(l, "error", format, ap);
    va_end(ap);
    error_count(l);
}

void warning(Link *l, const char *format, ...)
{
    va_list ap{};
    va_start(ap, format);
    if (l->options.fatal_warnings) {
        if (l->errors < error_limit)
            report(l, "error", format, ap);
        error_count(l);
    } else {
        report(l, "warning", format, ap);
        l->warnings++;
    }
    va_end(ap);
}

Text text_of(const char *text)
{
    return {.p = text, .n = static_cast<uint32_t>(strlen(text))};
}

Text text_copy(Link *l, const char *text, size_t n)
{
    auto *copy = static_cast<char *>(l->memory.allocate(n + 1));
    if (n)
        memcpy(copy, text, n);
    copy[n] = 0;
    return {.p = copy, .n = static_cast<uint32_t>(n)};
}

Text text_format(Link *l, const char *format, ...)
{
    va_list ap{};
    va_list again{};
    va_start(ap, format);
    va_copy(again, ap);
    int n = vsnprintf(nullptr, 0, format, ap);
    va_end(ap);
    n = std::max(n, 0);
    auto size = static_cast<size_t>(n);
    auto *copy = static_cast<char *>(l->memory.allocate(size + 1));
    vsnprintf(copy, size + 1, format, again);
    va_end(again);
    return {.p = copy, .n = static_cast<uint32_t>(size)};
}

bool text_equal(Text a, Text b)
{
    return a.n == b.n && (!a.n || !memcmp(a.p, b.p, a.n));
}

bool text_is(Text a, const char *literal)
{
    return text_equal(a, text_of(literal));
}

bool text_starts_with(Text a, const char *prefix)
{
    size_t n = strlen(prefix);
    return a.n >= n && !memcmp(a.p, prefix, n);
}

int text_length(Text a)
{
    return static_cast<int>(a.n);
}

const char *file_name(Link *l, uint32_t file)
{
    if (file == none)
        return "<internal>";
    /* (a file's name is a copy with its terminator) */
    return l->files[file].name.p;
}

Text symbol_display(Link *l, Text name)
{
    /* (what clang calls a main that takes arguments) */
    if (text_is(name, "__main_argc_argv"))
        return text_of("main");
    if (!l->options.demangle || !text_starts_with(name, "_Z"))
        return name;
    Text copy = text_copy(l, name.p, name.n);
    common::ItaniumDemangler *demangler = common::itanium_demangler_new();
    common::Buffer out = {};
    Text result = name;
    if (demangler && common::itanium_demangle(demangler, copy.p, &out) &&
        !out.failed)
        result = text_copy(l, out.p, out.n);
    common::buffer_release(&out);
    if (demangler)
        common::itanium_demangler_free(demangler);
    return result;
}

namespace
{

/* ---------------- the command line ---------------- */

enum class InputKind : uint8_t {
    File,
    Library,
    WholeArchive,
    NoWholeArchive,
    Dynamic, /* shared modules may be given */
    Static
};

struct Input {
    InputKind kind;
    const char *text;
};

struct Arguments {
    int argc;
    char **argv;
    int at;
};

/* `--name`, `-name`: the name, or null */
const char *long_name(const char *argument)
{
    if (argument[0] != '-')
        return nullptr;
    if (argument[1] == '-')
        return argument + 2;
    return argument + 1;
}

bool flag_is(const char *argument, const char *name)
{
    const char *have = long_name(argument);
    return have && !strcmp(have, name);
}

/* `--name=VALUE` or `--name VALUE`: the value, or null when it is another
   option */
const char *value_of(Link *l, Arguments *a, const char *name)
{
    const char *have = long_name(a->argv[a->at]);
    if (!have)
        return nullptr;
    size_t n = strlen(name);
    if (strncmp(have, name, n) != 0)
        return nullptr;
    if (have[n] == '=')
        return have + n + 1;
    if (have[n])
        return nullptr;
    if (a->at + 1 >= a->argc) {
        error(l, "%s: missing argument", a->argv[a->at]);
        return "";
    }
    a->at++;
    return a->argv[a->at];
}

uint64_t number_of(Link *l, const char *option, const char *text)
{
    char *end = nullptr;
    errno = 0;
    uint64_t value = strtoull(text, &end, 0);
    if (!*text || *end || errno)
        error(l, "invalid %s: %s", option, text);
    return value;
}

void list_add(Link *l, common::vector<Text> *list, const char *text)
{
    while (*text) {
        const char *comma = strchr(text, ',');
        size_t n = strlen(text);
        if (comma)
            n = static_cast<size_t>(comma - text);
        if (n)
            list->push_back(text_copy(l, text, n));
        text += n;
        if (*text == ',')
            text++;
    }
}

void z_option(Link *l, const char *text)
{
    if (!strncmp(text, "stack-size=", 11))
        l->options.stack_size = number_of(l, "stack-size", text + 11);
    /* (the other -z keywords are ELF's: ignored, as wasm-ld ignores them) */
}

const std::array<const char *, 16> ignored_flags = {
    "start-group",
    "end-group",
    "experimental-pic",
    "color-diagnostics",
    "no-color-diagnostics",
    "print-gc-sections",
    "no-print-gc-sections",
    "trace",
    "compress-relocations",
    "emit-relocs",
    "lto-debug-pass-manager",
    "disable-verify",
    "save-temps",
    "shlib-sigcheck",
    "stats",
    "build-id",
};

const std::array<const char *, 6> ignored_values = {
    "threads", "mllvm", "error-limit", "soname", "Map", "reproduce",
};

/* those whose value is after a '=' and never the next argument */
const std::array<const char *, 6> ignored_joined_values = {
    "build-id",     "lto-partitions", "thinlto-cache-dir",
    "thinlto-jobs", "why-extract",    "page-size",
};

/* the file at `path`, from the caller or mapped until the link's end; false:
   errno says why there is none */
bool input_map(Link *l, const char *path, port::FileMapping *m)
{
    if (const GivenInput *given = input_take(l->host, path)) {
        *m = {.p = given->bytes, .n = given->size};
        return true;
    }
    if (!port::file_map_at(l->directory, path, m)) {
        input_seen(l->host, path, nullptr, 0);
        return false;
    }
    static constexpr uint8_t nothing = 0;
    input_seen(l->host, path, m->n ? m->p : &nothing, m->n);
    l->mappings.push_back(*m);
    return true;
}

bool option_parse(Link *l, Arguments *a, common::vector<Input> *inputs)
{
    Options *o = &l->options;
    const char *arg = a->argv[a->at];
    const char *v = nullptr;
    if (arg[0] != '-' || !arg[1]) {
        inputs->push_back({.kind = InputKind::File, .text = arg});
        return true;
    }
    /* the short options that take their value attached */
    if (arg[1] == 'L' && arg[2]) {
        o->search_paths.push_back(arg + 2);
        return true;
    }
    if (arg[1] == 'l' && arg[2] && strncmp(arg, "-lto-", 5) != 0 &&
        strncmp(arg, "-library", 8) != 0) {
        inputs->push_back({.kind = InputKind::Library, .text = arg + 2});
        return true;
    }
    if (arg[1] == 'u' && arg[2] && strncmp(arg, "-undefined", 10) != 0 &&
        strncmp(arg, "-unresolved-symbols", 19) != 0) {
        o->undefined.push_back(text_of(arg + 2));
        return true;
    }
    if (arg[1] == 'O' && arg[2] && !arg[3]) {
        o->optimize = static_cast<uint32_t>(arg[2] - '0');
        return true;
    }
    if (arg[1] == 'z' && arg[2]) {
        z_option(l, arg + 2);
        return true;
    }
    if (arg[1] == 'm' && !strncmp(arg + 2, "wasm", 4)) {
        o->is_64 = !strcmp(arg + 2, "wasm64");
        o->has_width = true;
        return true;
    }
    if ((v = value_of(l, a, "o")))
        o->output = v;
    else if ((v = value_of(l, a, "L")) || (v = value_of(l, a, "library-path")))
        o->search_paths.push_back(v);
    else if ((v = value_of(l, a, "l")) || (v = value_of(l, a, "library")))
        inputs->push_back({.kind = InputKind::Library, .text = v});

    else if (flag_is(arg, "Bdynamic") || flag_is(arg, "dy") ||
             flag_is(arg, "call_shared"))
        inputs->push_back({.kind = InputKind::Dynamic, .text = nullptr});
    else if (flag_is(arg, "Bstatic") || flag_is(arg, "static") ||
             flag_is(arg, "dn") || flag_is(arg, "non_shared"))
        inputs->push_back({.kind = InputKind::Static, .text = nullptr});
    else if (flag_is(arg, "no-shlib-sigcheck"))
        o->any_shared_signature = true;
    else if ((v = value_of(l, a, "rpath")))
        o->runtime_paths.push_back(text_of(v));
    else if ((v = value_of(l, a, "z")))
        z_option(l, v);
    else if ((v = value_of(l, a, "O")))
        o->optimize = static_cast<uint32_t>(number_of(l, "-O", v));
    else if ((v = value_of(l, a, "m"))) {
        if (!strcmp(v, "wasm64"))
            o->is_64 = true;
        else if (strcmp(v, "wasm32") != 0)
            error(l, "invalid target architecture: %s", v);
        o->has_width = true;
    } else if ((v = value_of(l, a, "e")) || (v = value_of(l, a, "entry")))
        o->entry = v;
    else if ((v = value_of(l, a, "u")) || (v = value_of(l, a, "undefined")))
        o->undefined.push_back(text_of(v));
    else if ((v = value_of(l, a, "export-if-defined")))
        o->optional_exports.push_back(text_of(v));
    else if (flag_is(arg, "import-memory")) {
        o->import_memory = true;
    } else if (flag_is(arg, "export-memory")) {
        o->export_memory = true;
        o->has_export_memory = true;
    } else if (flag_is(arg, "export-all"))
        o->export_all = true;
    else if (flag_is(arg, "export-dynamic") || flag_is(arg, "E")) {
        o->export_dynamic = true;
        o->has_export_dynamic = true;
    } else if (flag_is(arg, "export-table"))
        o->export_table = true;
    else if ((v = value_of(l, a, "export-memory"))) {
        o->export_memory = true;
        o->has_export_memory = true;
        o->memory_export_name = text_of(v);
    } else if ((v = value_of(l, a, "export"))) {
        o->required_exports.push_back(text_of(v));
    } else if ((v = value_of(l, a, "import-memory"))) {
        o->import_memory = true;
        const char *comma = strchr(v, ',');
        if (!comma) {
            error(l, "expected <module>,<name> for --import-memory=");
        } else {
            o->memory_import_module =
                text_copy(l, v, static_cast<size_t>(comma - v));
            o->memory_import_name = text_of(comma + 1);
        }
    } else if ((v = value_of(l, a, "features"))) {
        o->has_features = true;
        list_add(l, &o->features, v);
    } else if ((v = value_of(l, a, "extra-features")))
        list_add(l, &o->extra_features, v);
    else if ((v = value_of(l, a, "initial-memory")))
        o->initial_memory = number_of(l, "--initial-memory", v);
    else if ((v = value_of(l, a, "initial-heap")))
        o->initial_heap = number_of(l, "--initial-heap", v);
    else if ((v = value_of(l, a, "max-memory")))
        o->max_memory = number_of(l, "--max-memory", v);
    else if ((v = value_of(l, a, "global-base"))) {
        o->global_base = number_of(l, "--global-base", v);
        o->has_global_base = true;
    } else if ((v = value_of(l, a, "table-base")))
        o->table_base = number_of(l, "--table-base", v);
    else if ((v = value_of(l, a, "unresolved-symbols"))) {
        if (!strcmp(v, "ignore-all"))
            o->unresolved = Unresolved::Ignore;
        else if (!strcmp(v, "import-dynamic"))
            o->unresolved = Unresolved::ImportDynamic;
        else if (!strcmp(v, "report-all"))
            o->unresolved = Unresolved::Error;
        else
            error(l, "unknown --unresolved-symbols value: %s", v);
    } else if ((v = value_of(l, a, "allow-undefined-file"))) {
        port::FileMapping m = {};
        if (!input_map(l, v, &m)) {
            error(l, "cannot open %s: %s", v, strerror(errno));
        } else {
            const char *p =
                static_cast<const char *>(static_cast<const void *>(m.p));
            const char *end = p + m.n;
            while (p < end) {
                const void *newline =
                    memchr(p, '\n', static_cast<size_t>(end - p));
                const char *stop = end;
                if (newline)
                    stop = static_cast<const char *>(newline);
                if (stop > p)
                    o->allow_undefined.push_back(
                        {.p = p, .n = static_cast<uint32_t>(stop - p)});
                p = stop + 1;
            }
        }
    } else if ((v = value_of(l, a, "keep-section")))
        o->keep_sections.push_back(text_of(v));
    else if (flag_is(arg, "no-entry"))
        o->no_entry = true;
    else if (flag_is(arg, "gc-sections"))
        o->gc_sections = true;
    else if (flag_is(arg, "no-gc-sections"))
        o->gc_sections = false;
    else if (flag_is(arg, "merge-data-segments"))
        o->merge_data_segments = true;
    else if (flag_is(arg, "no-merge-data-segments"))
        o->merge_data_segments = false;
    else if (flag_is(arg, "no-export-dynamic")) {
        o->export_dynamic = false;
        o->has_export_dynamic = true;
    } else if (flag_is(arg, "import-table"))
        o->import_table = true;
    else if (flag_is(arg, "growable-table"))
        o->growable_table = true;
    else if (flag_is(arg, "shared"))
        o->shared = true;
    else if (flag_is(arg, "pie"))
        o->pie = true;
    else if (flag_is(arg, "no-pie"))
        o->pie = false;
    else if (flag_is(arg, "Bsymbolic"))
        o->symbolic = true;
    else if (flag_is(arg, "shared-memory"))
        o->shared_memory = true;
    else if (flag_is(arg, "no-shared-memory"))
        o->shared_memory = false;
    else if (flag_is(arg, "stack-first"))
        o->stack_first = true;
    else if (flag_is(arg, "no-stack-first"))
        o->stack_first = false;
    else if (flag_is(arg, "no-growable-memory"))
        o->no_growable_memory = true;
    else if (flag_is(arg, "allow-undefined")) {
        o->import_undefined = true;
        o->unresolved = Unresolved::Ignore;
    } else if (flag_is(arg, "import-undefined"))
        o->import_undefined = true;
    else if (flag_is(arg, "warn-unresolved-symbols"))
        o->unresolved = Unresolved::Warn;
    else if (flag_is(arg, "error-unresolved-symbols"))
        o->unresolved = Unresolved::Error;
    else if (flag_is(arg, "strip-all") || !strcmp(arg, "-s"))
        o->strip_all = true;
    else if (flag_is(arg, "strip-debug") || !strcmp(arg, "-S"))
        o->strip_debug = true;
    else if (flag_is(arg, "check-features"))
        o->check_features = true;
    else if (flag_is(arg, "no-check-features"))
        o->check_features = false;
    else if (flag_is(arg, "fatal-warnings"))
        o->fatal_warnings = true;
    else if (flag_is(arg, "no-fatal-warnings"))
        o->fatal_warnings = false;
    else if (flag_is(arg, "demangle"))
        o->demangle = true;
    else if (flag_is(arg, "no-demangle"))
        o->demangle = false;
    else if (flag_is(arg, "verbose"))
        o->verbose = true;
    else if (flag_is(arg, "whole-archive"))
        inputs->push_back({.kind = InputKind::WholeArchive, .text = ""});
    else if (flag_is(arg, "no-whole-archive"))
        inputs->push_back({.kind = InputKind::NoWholeArchive, .text = ""});
    else if (flag_is(arg, "r") || flag_is(arg, "relocatable"))
        error(l, "%s is not supported for WebAssembly", arg);
    else if ((v = value_of(l, a, "wrap")))
        error(l, "--wrap=%s is not supported for WebAssembly", v);
    else {
        for (const char *name : ignored_flags)
            if (flag_is(arg, name))
                return true;
        for (const char *name : ignored_values)
            if (value_of(l, a, name))
                return true;
        for (const char *name : ignored_joined_values) {
            const char *have = long_name(arg);
            const size_t n = strlen(name);
            if (have && !strncmp(have, name, n) && have[n] == '=')
                return true;
        }
        if (!strncmp(arg, "--lto-", 6) || !strncmp(arg, "--thinlto-", 10))
            return true;
        error(l, "unknown argument: %s", arg);
        return false;
    }
    return true;
}

/* ---------------- the inputs ---------------- */

bool is_archive(const port::FileMapping &m)
{
    return m.n >= 8 && !memcmp(m.p, "!<arch>\n", 8);
}

bool is_thin_archive(const port::FileMapping &m)
{
    return m.n >= 8 && !memcmp(m.p, "!<thin>\n", 8);
}

bool is_wasm(const uint8_t *p, size_t n)
{
    return n >= 8 && !memcmp(p, "\0asm", 4);
}

bool is_stub_library(const port::FileMapping &m)
{
    return m.n >= 5 && !memcmp(m.p, "#STUB", 5);
}

struct Loaded {
    const char *path;
    port::FileMapping mapping;
    bool whole_archive;
};

bool library_find(Link *l, const char *name, bool dynamic, port::FileMapping *m,
                  const char **path)
{
    return std::ranges::any_of(
        l->options.search_paths, [&](const char *directory) {
            if (dynamic) {
                Text shared = text_format(l, "%s/lib%s.so", directory, name);
                if (input_map(l, shared.p, m)) {
                    *path = shared.p;
                    return true;
                }
            }
            Text candidate = text_format(l, "%s/lib%s.a", directory, name);
            if (!input_map(l, candidate.p, m))
                return false;
            *path = candidate.p;
            return true;
        });
}

void inputs_load(Link *l, const common::vector<Input> &inputs,
                 common::vector<Loaded> *loaded)
{
    bool whole = false;
    bool dynamic = l->options.is_pic;
    for (const Input &input : inputs) {
        Loaded file = {};
        file.whole_archive = whole;
        switch (input.kind) {
        case InputKind::WholeArchive:
            whole = true;
            continue;
        case InputKind::NoWholeArchive:
            whole = false;
            continue;
        case InputKind::Dynamic:
            dynamic = true;
            continue;
        case InputKind::Static:
            dynamic = false;
            continue;
        case InputKind::Library:
            if (!library_find(l, input.text, dynamic, &file.mapping,
                              &file.path)) {
                error(l, "unable to find library -l%s", input.text);
                continue;
            }
            break;
        case InputKind::File:
            file.path = input.text;
            if (!input_map(l, input.text, &file.mapping)) {
                error(l, "cannot open %s: %s", input.text, strerror(errno));
                continue;
            }
            break;
        }
        if (!dynamic && is_shared_module(file.mapping.p, file.mapping.n)) {
            error(l, "attempted static link of dynamic object %s", file.path);
            continue;
        }
        loaded->push_back(file);
    }
}

Text text_trim(Text text)
{
    while (text.n && (*text.p == ' ' || *text.p == '\t' || *text.p == '\r')) {
        text.p++;
        text.n--;
    }
    while (text.n && (text.p[text.n - 1] == ' ' || text.p[text.n - 1] == '\t' ||
                      text.p[text.n - 1] == '\r'))
        text.n--;
    return text;
}

/* wasm-ld's StubFile::parse: `NAME` or `NAME: DEPENDENCY,...` a line */
void stub_library_read(Link *l, const Loaded &file)
{
    const char *p =
        static_cast<const char *>(static_cast<const void *>(file.mapping.p));
    const char *end = p + file.mapping.n;
    while (p < end) {
        const void *newline = memchr(p, '\n', static_cast<size_t>(end - p));
        const char *stop = end;
        if (newline)
            stop = static_cast<const char *>(newline);
        Text line = text_trim({.p = p, .n = static_cast<uint32_t>(stop - p)});
        p = stop + 1;
        if (!line.n || line.p[0] == '#')
            continue;
        StubEntry entry = {};
        entry.file = file.path;
        entry.dependencies = l->stub_dependencies.size();
        const void *colon = memchr(line.p, ':', line.n);
        if (!colon) {
            entry.name = line;
            l->stubs.push_back(entry);
            continue;
        }
        const char *split = static_cast<const char *>(colon);
        entry.name = text_trim(
            {.p = line.p, .n = static_cast<uint32_t>(split - line.p)});
        const char *at = split + 1;
        const char *line_end = line.p + line.n;
        while (at < line_end) {
            const void *comma =
                memchr(at, ',', static_cast<size_t>(line_end - at));
            const char *item_end = line_end;
            if (comma)
                item_end = static_cast<const char *>(comma);
            Text item =
                text_trim({.p = at, .n = static_cast<uint32_t>(item_end - at)});
            if (item.n)
                l->stub_dependencies.push_back(item);
            at = item_end + 1;
        }
        entry.dependency_count =
            l->stub_dependencies.size() - entry.dependencies;
        l->stubs.push_back(entry);
    }
}

/* wasm-ld's processStubLibraries: an undefined symbol a stub library names
   is imported, and what it depends on is exported, taking archive members
   until nothing new comes */
void stub_libraries_process(Link *l)
{
    bool added = true;
    while (added && !l->errors) {
        added = false;
        /* (a symbol imported under another name is known to the embedder
           by that name) */
        common::unordered_map<common::StringKey, uint32_t> imported = {};
        for (uint32_t id : l->symbol_order) {
            const Symbol &s = l->symbols[id];
            if (symbol_is_undefined(s) && s.has_import_name)
                imported.try_emplace(
                    common::string_key(s.import_name.p, s.import_name.n), id);
        }
        for (uint32_t i = 0; i < l->stubs.size(); i++) {
            StubEntry entry = l->stubs[i];
            uint32_t symbol = symbol_find(l, entry.name);
            if (symbol == none || !symbol_is_undefined(l->symbols[symbol])) {
                auto found = imported.find(
                    common::string_key(entry.name.p, entry.name.n));
                if (found != imported.end())
                    symbol = found->second;
            }
            if (symbol == none || !symbol_is_undefined(l->symbols[symbol]) ||
                l->symbols[symbol].force_import)
                continue;
            l->symbols[symbol].force_import = true;
            for (uint32_t k = 0; k < entry.dependency_count; k++) {
                Text dependency = l->stub_dependencies[entry.dependencies + k];
                uint32_t needed = symbol_find(l, dependency);
                if (needed == none || symbol_is_undefined(l->symbols[needed])) {
                    Text shown = symbol_display(l, dependency);
                    Text by = symbol_display(l, entry.name);
                    error(l, "%s: undefined symbol: %.*s. Required by %.*s",
                          entry.file, text_length(shown), shown.p,
                          text_length(by), by.p);
                    continue;
                }
                l->symbols[needed].force_export = true;
                if (l->symbols[needed].state == Definition::Lazy) {
                    added = true;
                    symbol_extract(l, needed);
                }
            }
        }
        imported.release();
    }
}

void inputs_add(Link *l, const common::vector<Loaded> &loaded)
{
    for (const Loaded &file : loaded) {
        if (is_archive(file.mapping)) {
            l->options.whole_archive = file.whole_archive;
            archive_add(l, file.path, file.mapping.p, file.mapping.n);
        } else if (is_thin_archive(file.mapping)) {
            error(l, "%s: thin archives are not supported", file.path);
        } else if (is_stub_library(file.mapping)) {
            stub_library_read(l, file);
        } else if (is_wasm(file.mapping.p, file.mapping.n)) {
            uint32_t id =
                file_add(l, text_copy(l, file.path, strlen(file.path)),
                         file.mapping.p, file.mapping.n, false);
            if (is_shared_module(file.mapping.p, file.mapping.n))
                shared_file_parse(l, id);
            else
                object_parse(l, id);
        } else {
            error(l, "unknown file type: %s", file.path);
        }
        if (l->errors > 100)
            return;
    }
}

/* wasm-ld keeps the exported names in an llvm::StringSet and walks that: the
   order its archive members are taken in, and so the order of the module's
   functions, is the set's.  The same set is made here: 16 buckets at first,
   doubled when three quarters full, the bucket from the low bits of XXH3-64,
   quadratic probing. */
void exports_order(Link *l)
{
    Options *o = &l->options;
    common::vector<Text> names = {};
    common::vector<uint32_t> hashes = {};
    common::vector<uint32_t> table = {};
    table.resize(16, none);
    uint32_t optional = o->optional_exports.size();
    uint32_t total = optional + o->required_exports.size();
    for (uint32_t i = 0; i < total; i++) {
        Text name = {};
        if (i < optional)
            name = o->optional_exports[i];
        else
            name = o->required_exports[i - optional];
        auto hash = static_cast<uint32_t>(common::digest_xxh3(name.p, name.n));
        uint32_t size = table.size();
        uint32_t bucket = hash & (size - 1);
        bool present = false;
        for (uint32_t probe = 1; table[bucket] != none; probe++) {
            if (hashes[table[bucket]] == hash &&
                text_equal(names[table[bucket]], name)) {
                present = true;
                break;
            }
            bucket = (bucket + probe) & (size - 1);
        }
        if (present)
            continue;
        table[bucket] = names.size();
        names.push_back(name);
        hashes.push_back(hash);
        if (names.size() * 4 <= size * 3)
            continue;
        common::vector<uint32_t> grown = {};
        grown.resize(size * 2, none);
        for (uint32_t k = 0; k < size; k++) {
            if (table[k] == none)
                continue;
            uint32_t to = hashes[table[k]] & (size * 2 - 1);
            for (uint32_t probe = 1; grown[to] != none; probe++)
                to = (to + probe) & (size * 2 - 1);
            grown[to] = table[k];
        }
        table.release();
        table = grown;
    }
    for (uint32_t entry : table)
        if (entry != none)
            o->exports.push_back(names[entry]);
    names.release();
    hashes.release();
    table.release();
}

/* wasm-ld's handleUndefined: a name the command line gives is used, and
   takes its archive member */
uint32_t undefined_handle(Link *l, Text name)
{
    uint32_t symbol = symbol_find(l, name);
    if (symbol == none)
        return none;
    l->symbols[symbol].used_in_object = true;
    if (l->symbols[symbol].state == Definition::Lazy)
        symbol_extract(l, symbol);
    return symbol;
}

void link_release(Link *l)
{
    for (File &f : l->files) {
        f.types.release();
        f.type_used.release();
        f.type_map.release();
        f.symbols.release();
        f.functions.release();
        f.segments.release();
        f.customs.release();
        f.globals.release();
        f.tags.release();
        f.tables.release();
        f.init_functions.release();
        f.comdats.release();
        f.features.release();
        f.languages.release();
        f.tools.release();
        f.sdks.release();
    }
    for (OutputSegment &s : l->segments)
        s.chunks.release();
    for (OutputCustom &c : l->customs)
        c.chunks.release();
    for (port::FileMapping &m : l->mappings)
        port::file_unmap(&m);
    Options *o = &l->options;
    o->exports.release();
    o->required_exports.release();
    o->optional_exports.release();
    o->undefined.release();
    o->allow_undefined.release();
    o->features.release();
    o->extra_features.release();
    o->keep_sections.release();
    o->search_paths.release();
    o->runtime_paths.release();
    l->mappings.release();
    l->files.release();
    l->objects.release();
    l->shared_files.release();
    l->chunks.release();
    l->relocations.release();
    l->pieces.release();
    l->symbols.release();
    l->symbol_order.release();
    l->symbol_index.release();
    l->comdat_index.release();
    l->globals.release();
    l->tags.release();
    l->tables.release();
    l->signatures.release();
    l->signature_types.release();
    l->function_uses.release();
    l->synthetic_functions.release();
    l->synthetic_globals.release();
    l->synthetic_tables.release();
    l->stub_functions.release();
    l->stubs.release();
    l->stub_dependencies.release();
    l->segments.release();
    l->customs.release();
    l->types.release();
    l->type_of_signature.release();
    l->imports.release();
    l->functions.release();
    l->output_globals.release();
    l->got_symbols.release();
    l->got_imports.release();
    l->address_globals.release();
    l->output_tags.release();
    l->output_tables.release();
    l->table_entries.release();
    l->init_functions.release();
    l->exports.release();
    l->allowed_features.release();
    common::buffer_release(&l->out);
    l->memory.release();
}

void known_reset(Known *k)
{
    k->call_ctors = none;
    k->call_dtors = none;
    k->init_memory = none;
    k->init_tls = none;
    k->apply_data_relocs = none;
    k->apply_global_relocs = none;
    k->apply_tls_relocs = none;
    k->apply_global_tls_relocs = none;
    k->start_function = none;
    k->stack_pointer = none;
    k->tls_base = none;
    k->tls_size = none;
    k->tls_align = none;
    k->dso_handle = none;
    k->data_end = none;
    k->rodata_start = none;
    k->rodata_end = none;
    k->stack_low = none;
    k->stack_high = none;
    k->global_base = none;
    k->heap_base = none;
    k->heap_end = none;
    k->memory_base = none;
    k->table_base = none;
    k->first_page_end = none;
    k->init_memory_flag = none;
    k->function_table = none;
}

void link_steps(Link *l, const common::vector<Loaded> &loaded)
{
    Options *o = &l->options;
    exports_order(l);
    synthetic_symbols_create(l);
    inputs_add(l, loaded);
    if (l->errors)
        return;
    for (auto i : o->undefined)
        undefined_handle(l, i);
    for (auto i : o->exports)
        undefined_handle(l, i);
    uint32_t entry = none;
    if (o->entry[0]) {
        entry = undefined_handle(l, text_of(o->entry));
        if (entry != none && symbol_is_defined(l->symbols[entry]))
            l->symbols[entry].force_export = true;
        else
            error(l,
                  "entry symbol not defined (pass --no-entry to suppress): %s",
                  o->entry);
    }
    uint32_t dtors = none;
    if (!o->shared)
        dtors = undefined_handle(l, text_of("__wasm_call_dtors"));
    if (dtors != none && symbol_is_defined(l->symbols[dtors]) &&
        l->symbols[dtors].kind == wasm::SymbolKind::Function) {
        const Symbol &s = l->symbols[dtors];
        if (s.signature != none && (l->signatures[s.signature].parameters ||
                                    l->signatures[s.signature].results))
            error(l,
                  "__wasm_call_dtors must have no argument or return values");
        l->known.call_dtors = dtors;
    }
    stub_libraries_process(l);
    if (l->errors)
        return;
    optional_symbols_create(l);
    for (Text name : o->exports) {
        uint32_t symbol = symbol_find(l, name);
        if (symbol != none && symbol_is_defined(l->symbols[symbol]))
            l->symbols[symbol].force_export = true;
    }
    function_variants_resolve(l);
    if (l->errors)
        return;
    weak_undefined_handle(l);
    if (entry != none)
        l->symbols[entry].flags &= ~wasm::symbol_hidden;
    strings_split(l);
    lazy_symbols_demote(l);
    live_mark(l);
    function_table_resolve(l, false);
    if (l->errors)
        return;
    layout_run(l);
    if (l->errors)
        return;
    module_write(l);
    if (l->errors)
        return;
    int fd = port::file_create_at(l->directory, o->output, 0755);
    if (fd < 0) {
        error(l, "failed to open %s: %s", o->output, strerror(errno));
        return;
    }
    if (!port::file_write_all(fd, l->out.p, l->out.n))
        error(l, "failed to write %s: %s", o->output, strerror(errno));
    port::file_close(fd);
}

/* what -shared and -pie imply and exclude, and the defaults they change
   (wasm-ld's setConfigs and checkOptions) */
void position_independent_options(Link *l)
{
    Options *o = &l->options;

    o->is_pic = o->shared || o->pie;
    if (o->no_entry)
        o->entry = "";
    else if (!o->entry && o->shared)
        o->entry = "__wasm_call_ctors";
    else if (!o->entry)
        o->entry = "_start";
    if (o->symbolic && !o->shared)
        warning(l, "-Bsymbolic is only meaningful when combined with -shared");
    if (!o->is_pic) {
        if (!o->table_base)
            o->table_base = 1; /* 0 is the null pointer */
        return;
    }
    if (o->shared && o->pie)
        error(l, "-shared and -pie may not be used together");
    if (o->export_table)
        error(l, "-shared/-pie is incompatible with --export-table");
    o->import_table = true;
    if (o->shared && !o->has_export_dynamic)
        o->export_dynamic = true;
    if (o->shared && o->has_export_memory)
        error(l, "--export-memory is incompatible with --shared");
    if (o->shared)
        o->import_memory = true;
    if (o->global_base)
        error(l, "--global-base may not be used with -shared/-pie");
    if (o->table_base)
        error(l, "--table-base may not be used with -shared/-pie");
}

/* a link with wasm-ld's defaults; null: no memory */
Link *link_new(port::Dir dirfd, FILE *err, const LinkHost *host)
{
    auto *l = static_cast<Link *>(calloc(1, sizeof(Link)));
    if (!l)
        return nullptr;
    l->err = err;
    if (!l->err)
        l->err = stderr;
    l->directory = dirfd;
    l->host = host;
    l->program = "wasm-ld";
    known_reset(&l->known);
    Options *o = &l->options;
    o->output = "a.out";
    o->gc_sections = true;
    o->merge_data_segments = true;
    o->optimize = 1;
    o->stack_first = true;
    o->stack_size = 64 * 1024;
    o->check_features = true;
    o->demangle = true;
    o->unresolved = Unresolved::Error;
    o->memory_import_module = text_of("env");
    o->memory_import_name = text_of("memory");
    o->memory_export_name = text_of("memory");
    return l;
}

/* the options are read: the link, and the end of `l`.  `may_be_empty`: no
   input is no error */
int link_finish(Link *l, common::vector<Input> &inputs, bool may_be_empty)
{
    Options *o = &l->options;
    position_independent_options(l);
    if (!o->has_export_memory)
        o->export_memory = !o->import_memory;
    if (!o->stack_first && !o->has_global_base && !o->is_pic)
        o->global_base = 1024;
    if (o->export_table && o->import_table)
        error(l, "--import-table and --export-table may not be used together");
    if (!l->errors && inputs.empty() && !may_be_empty)
        error(l, "no input files");
    common::vector<Loaded> loaded = {};
    if (!l->errors && !inputs.empty()) {
        inputs_load(l, inputs, &loaded);
        if (!l->errors)
            link_steps(l, loaded);
    }
    int result = 0;
    if (l->errors)
        result = 1;
    inputs.release();
    loaded.release();
    link_release(l);
    free(l);
    return result;
}

int link_run(int argc, char **argv, port::Dir dirfd, FILE *err)
{
    Link *l = link_new(dirfd, err, nullptr);
    if (!l)
        return 1;
    common::vector<Input> inputs = {};
    Arguments a = {.argc = argc, .argv = argv, .at = 1};
    bool version = false;
    for (; a.at < argc; a.at++) {
        if (flag_is(argv[a.at], "version") || !strcmp(argv[a.at], "-v")) {
            version = true;
            continue;
        }
        if (!option_parse(l, &a, &inputs))
            break;
    }
    if (version)
        fprintf(l->err, "vlink (compatible with wasm-ld)\n");
    return link_finish(l, inputs, version);
}

/* ---------------- the library's request, in place of a command line ---------------- */

const char *text_keep(Link *l, std::string_view text)
{
    return text_copy(l, text.data(), text.size()).p;
}

void texts_keep(Link *l, common::VspanRange<const std::string_view> texts,
                common::vector<Text> *to)
{
    for (const std::string_view text : texts)
        to->push_back(text_copy(l, text.data(), text.size()));
}

void request_inputs(Link *l, const LinkRequest &request,
                    common::vector<Input> *inputs)
{
    for (const LinkInput &input : request.inputs) {
        InputKind kind = InputKind::File;
        switch (input.kind) {
        case LinkInputKind::File:
            break;
        case LinkInputKind::Library:
            kind = InputKind::Library;
            break;
        case LinkInputKind::WholeArchiveOn:
            kind = InputKind::WholeArchive;
            break;
        case LinkInputKind::WholeArchiveOff:
            kind = InputKind::NoWholeArchive;
            break;
        case LinkInputKind::PreferStatic:
            kind = InputKind::Static;
            break;
        case LinkInputKind::PreferShared:
            kind = InputKind::Dynamic;
            break;
        case LinkInputKind::Framework:  /* (macOS's) */
        case LinkInputKind::GroupBegin: /* (as wasm-ld: they change nothing) */
        case LinkInputKind::DataOn:     /* (ELF's alone) */
        case LinkInputKind::DataOff:
        case LinkInputKind::GroupEnd:
        case LinkInputKind::AsNeededOn:
        case LinkInputKind::AsNeededOff:
            continue;
        }
        inputs->push_back({.kind = kind, .text = text_keep(l, input.text)});
    }
}

/* what is not said stays as link_new has it */
static void options_take(Options *to, const WasmLinkOptions &from)
{
    to->no_entry = !from.has_entry;
    to->export_all = from.all_exported;
    if (from.dynamic_exported) {
        to->export_dynamic = *from.dynamic_exported;
        to->has_export_dynamic = true;
    }
    switch (from.undefined) {
    case WasmUndefined::Refuse:
        break;
    case WasmUndefined::Warn:
        to->unresolved = Unresolved::Warn;
        break;
    case WasmUndefined::Import:
        to->import_undefined = true;
        to->unresolved = Unresolved::Ignore;
        break;
    case WasmUndefined::ImportDynamic:
        to->unresolved = Unresolved::ImportDynamic;
        break;
    }
    to->shared_memory = from.shared_memory;
    to->import_memory = from.memory_imported;
    to->no_growable_memory = !from.memory_grows;
    to->stack_first = from.stack_first;
    if (from.initial_memory)
        to->initial_memory = from.initial_memory;
    if (from.largest_memory)
        to->max_memory = from.largest_memory;
    if (from.stack_size)
        to->stack_size = from.stack_size;
    if (from.data_address) {
        to->global_base = *from.data_address;
        to->has_global_base = true;
    }
    if (from.data_merged)
        to->merge_data_segments = *from.data_merged;
    to->export_table = from.table_exported;
    to->import_table = from.table_imported;
    to->growable_table = from.table_grows;
}

int link_run(const LinkRequest &request, port::Dir dirfd, const LinkHost &host)
{
    Link *l = link_new(dirfd, nullptr, &host);
    if (!l)
        return 1;
    Options *o = &l->options;
    const LinkOptions &from = request.options;
    o->is_64 = request.is_64;
    o->has_width = true;
    o->shared = from.kind == LinkOutput::SharedLibrary;
    o->pie = from.kind == LinkOutput::PositionIndependentExecutable;
    o->gc_sections = from.collect_garbage.value_or(true);
    o->fatal_warnings = from.warnings_are_errors;
    o->strip_all = from.stripped == Stripped::AllSymbols;
    o->strip_debug = from.stripped == Stripped::DebugInfo;
    if (!from.output.empty())
        o->output = text_keep(l, from.output);
    if (!from.entry.empty())
        o->entry = text_keep(l, from.entry);
    if (const auto *wasm = std::get_if<WasmLinkOptions>(&from.format)) {
        options_take(o, *wasm);
        texts_keep(l, wasm->exports, &o->required_exports);
        texts_keep(l, wasm->optional_exports, &o->optional_exports);
    }
    texts_keep(l, from.required_symbols, &o->undefined);
    texts_keep(l, from.run_directories, &o->runtime_paths);
    for (const auto &list :
         {from.library_directories, request.system_library_directories})
        for (const std::string_view directory : list)
            o->search_paths.push_back(text_keep(l, directory));
    common::vector<Input> inputs = {};
    request_inputs(l, request, &inputs);
    return link_finish(l, inputs, false);
}

} // namespace

} // namespace ld::wasmlink

namespace ld
{

int wasm_link(int argc, char **argv, port::Dir dirfd, FILE *err)
{
    return wasmlink::link_run(argc, argv, dirfd, err);
}

int wasm_link(const LinkRequest &request, port::Dir dirfd, const LinkHost &host)
{
    return wasmlink::link_run(request, dirfd, host);
}

static bool names_wasm_ld(const char *program)
{
    const char *base = strrchr(program, '/');
    if (base)
        base++;
    else
        base = program;
    return strstr(base, "wasm-ld") != nullptr;
}

bool wasm_link_wanted(int argc, char **argv, port::Dir dirfd)
{
    if (argc > 0 && names_wasm_ld(argv[0]))
        return true;
    const char *first = nullptr;
    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (!strcmp(arg, "-mwasm32") || !strcmp(arg, "-mwasm64"))
            return true;
        if (!strcmp(arg, "-m") && i + 1 < argc)
            return !strncmp(argv[i + 1], "wasm", 4);
        if (!strcmp(arg, "-o") || !strcmp(arg, "-L") || !strcmp(arg, "-l") ||
            !strcmp(arg, "-e") || !strcmp(arg, "-z") || !strcmp(arg, "-u")) {
            i++;
            continue;
        }
        if (arg[0] != '-' && !first)
            first = arg;
    }
    if (!first)
        return false;
    int fd = port::file_open_read_at(dirfd, first);
    if (fd < 0)
        return false;
    std::array<uint8_t, 8> head = {};
    bool wasm = port::file_read_bytes(fd, head.data(), head.size()) == 8 &&
                !memcmp(head.data(), "\0asm", 4);
    port::file_close(fd);
    return wasm;
}

int wasm_ld_main(int argc, char **argv)
{
    return wasm_link(argc, argv, port::CURRENT_DIR, stderr);
}

} // namespace ld
