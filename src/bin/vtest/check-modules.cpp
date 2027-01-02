/*
 * vtest --check layering: which module may use which (doc/PLAN-layering.md).
 *
 * A file belongs to one module, by the longest row of `places` that starts its path, and a
 * module uses only the modules `modules` lists for it, all of them earlier in the table: the
 * table cannot hold a cycle.  Findings:
 *
 *   above      an #include of a module that this one may not use
 *   internal   an #include of another module's own header, one outside src/include/; the
 *              C++ front end's modules share theirs
 *   import     `import NAME;` counts as an #include of the module's interface unit, and
 *              `import :PARTITION;` as one of the partition, or of what it stands for
 *   io         I/O in common/: a stdio stream or a header of the system's I/O (port/ does it)
 *   target     a pass of src/vir/pass/ that asks which target it is for: it asks for a fact of
 *              vir/target-traits.h
 *
 * An include that is wrong and is to be taken out (doc/PLAN-layering.md) says so on its line,
 * "layering: why".  --check fails on any other, and on a line that says so and is not wrong.
 */
#include <algorithm>
#include <array>
#include <stdint.h>
#include <stdio.h>
#include <string_view>
#include "include-lines.h"
#include "source-check.h"

namespace vtest_check
{

namespace
{

enum class Module : uint8_t {
    Facts,
    Common,
    Port,
    Vir,
    Lex,
    Object,
    FrontendTables,
    Linker,
    A64Encoder,
    Diagnostics,
    Preprocessor,
    Assembler,
    C,
    Codegen,
    CLower,
    /* the C++ front end's, CplusplusHeaders to Cplusplus */
    CplusplusHeaders,
    CplusplusLexer,
    CplusplusParser,
    SemaSyntax,
    SemaModel,
    SemaStorage,
    SemaContext,
    SemaRules,
    SemaLower,
    Cplusplus,
    Rust,
    Library,
    Command,
    Programs,
    Count
};
constexpr auto module_count = static_cast<size_t>(Module::Count);

constexpr uint32_t bit(Module m)
{
    return 1u << static_cast<unsigned>(m);
}
template <typename... Modules> constexpr uint32_t set(Modules... m)
{
    return (0u | ... | bit(m));
}

struct ModuleRow {
    Module module = Module::Count;
    const char *name = nullptr;
    uint32_t uses = 0;
};

/* every module may use these two and the facts below them */
constexpr uint32_t base = set(Module::Facts, Module::Common, Module::Port);

/* what the C++ front end's modules are written with */
constexpr uint32_t cplusplus_base =
    base | set(Module::Lex, Module::FrontendTables, Module::Diagnostics,
               Module::Preprocessor, Module::C, Module::CplusplusHeaders);

constexpr std::array<ModuleRow, module_count> modules = {{
    {.module = Module::Facts, .name = "facts", .uses = 0},
    {.module = Module::Common, .name = "common", .uses = set(Module::Facts)},
    {.module = Module::Port,
     .name = "port",
     .uses = set(Module::Facts, Module::Common)},
    {.module = Module::Vir, .name = "vir", .uses = base},
    {.module = Module::Lex, .name = "lex", .uses = base},
    {.module = Module::Object, .name = "obj", .uses = base},
    {.module = Module::FrontendTables, .name = "frontend-tables", .uses = base},
    {.module = Module::Linker, .name = "ld", .uses = base},
    {.module = Module::A64Encoder,
     .name = "a64-encoder",
     .uses = base | set(Module::Object)},
    {.module = Module::Diagnostics,
     .name = "diag",
     .uses = base | set(Module::Lex)},
    {.module = Module::Preprocessor,
     .name = "pp",
     .uses =
         base | set(Module::Lex, Module::FrontendTables, Module::Diagnostics)},
    {.module = Module::Assembler,
     .name = "as",
     .uses = base | set(Module::Object, Module::A64Encoder)},
    {.module = Module::C,
     .name = "c",
     .uses = base | set(Module::Lex, Module::FrontendTables,
                        Module::Diagnostics, Module::Preprocessor)},
    {.module = Module::Codegen,
     .name = "codegen",
     .uses = base | set(Module::Vir, Module::Object, Module::FrontendTables,
                        Module::A64Encoder, Module::Diagnostics,
                        Module::Preprocessor, Module::Assembler, Module::C)},
    /* C's functions as VIR */
    {.module = Module::CLower,
     .name = "c/lower",
     .uses = base | set(Module::Vir, Module::Object, Module::Lex,
                        Module::FrontendTables, Module::Diagnostics,
                        Module::Preprocessor, Module::C, Module::Codegen)},
    {.module = Module::CplusplusHeaders,
     .name = "cplusplus-headers",
     .uses = base | set(Module::Lex, Module::FrontendTables,
                        Module::Diagnostics, Module::Preprocessor, Module::C)},
    {.module = Module::CplusplusLexer,
     .name = "cplusplus-lexer",
     .uses = cplusplus_base},
    {.module = Module::CplusplusParser,
     .name = "cplusplus-parser",
     .uses = cplusplus_base | set(Module::CplusplusLexer)},
    {.module = Module::SemaSyntax,
     .name = "sema/syntax",
     .uses = cplusplus_base},
    /* a handle's header names no record: not storage */
    {.module = Module::SemaModel, .name = "sema/model", .uses = cplusplus_base},
    {.module = Module::SemaStorage,
     .name = "sema/storage",
     .uses = cplusplus_base | set(Module::SemaModel)},
    {.module = Module::SemaContext,
     .name = "sema/context",
     .uses = cplusplus_base |
             set(Module::SemaSyntax, Module::SemaModel, Module::SemaStorage)},
    /* a rule sees the context and the model, never storage */
    {.module = Module::SemaRules,
     .name = "sema/rules",
     .uses = cplusplus_base |
             set(Module::SemaSyntax, Module::SemaModel, Module::SemaContext)},
    /* lowering reads the model, not the syntax; it and the rules know nothing of each other:
       sema.cpp joins them */
    {.module = Module::SemaLower,
     .name = "sema/lower",
     .uses = cplusplus_base | set(Module::Vir, Module::Object, Module::Codegen,
                                  Module::SemaModel, Module::SemaStorage,
                                  Module::SemaContext)},
    /* the driver, the dumps and sema.cpp */
    {.module = Module::Cplusplus,
     .name = "cplusplus",
     .uses = bit(Module::Cplusplus) - 1},
    {.module = Module::Rust,
     .name = "rust",
     .uses = base | set(Module::Vir, Module::Lex, Module::FrontendTables,
                        Module::Preprocessor, Module::C, Module::Codegen)},
    /* the library knows no command line */
    {.module = Module::Library,
     .name = "vroom",
     .uses = bit(Module::Library) - 1},
    /* a front end describes work to the library and does none itself; how
       messages look is diag's, which colors a source by its tokens */
    {.module = Module::Command,
     .name = "command",
     .uses = base | set(Module::Library, Module::Diagnostics, Module::Lex)},
    {.module = Module::Programs,
     .name = "programs",
     .uses = bit(Module::Programs) - 1},
}};

consteval bool modules_use_only_earlier_ones()
{
    for (size_t i = 0; i < modules.size(); i++)
        if (static_cast<size_t>(modules[i].module) != i ||
            modules[i].uses >= bit(modules[i].module))
            return false;
    return true;
}
static_assert(modules_use_only_earlier_ones(),
              "a module's row is at its number and uses only rows above it");

/* where the modules' files are: the longest row that starts a file's path */
struct Place {
    const char *start = nullptr;
    Module module = Module::Count;
};
constexpr auto places = std::to_array<Place>({
    /* constants of formats and processors, which use nothing of ours */
    {.start = "src/include/arch/a64/reloc.h", .module = Module::Facts},
    {.start = "src/include/arch/a64/features.h", .module = Module::Facts},
    {.start = "src/include/arch/x64/", .module = Module::Facts},
    {.start = "src/include/arch/wasm/features.h", .module = Module::Facts},
    {.start = "src/include/arch/wasm/vector-operators.h",
     .module = Module::Facts},

    {.start = "src/common/", .module = Module::Common},
    {.start = "src/include/common/", .module = Module::Common},
    /* constants, and the byte helpers that read them */
    {.start = "src/include/platform/win/coff-format.h",
     .module = Module::Common},
    {.start = "src/include/platform/wasm/wasm-format.h",
     .module = Module::Common},
    /* the compiler's differences, not the system's */
    {.start = "src/include/host-posix/host/attributes.h",
     .module = Module::Common},
    {.start = "src/include/host-posix/host/int128.h", .module = Module::Common},
    {.start = "src/include/host-posix/host/overflow.h",
     .module = Module::Common},
    {.start = "src/include/host-windows/host/attributes.h",
     .module = Module::Common},
    {.start = "src/include/host-windows/host/int128.h",
     .module = Module::Common},
    {.start = "src/include/host-windows/host/overflow.h",
     .module = Module::Common},
    {.start = "src/include/host-vcc/host/attributes.h",
     .module = Module::Common},
    {.start = "src/include/host-vcc/host/int128.h", .module = Module::Common},
    {.start = "src/include/host-vcc/host/overflow.h", .module = Module::Common},

    {.start = "src/port/", .module = Module::Port},
    {.start = "src/include/port/", .module = Module::Port},
    {.start = "src/include/host-", .module = Module::Port},

    {.start = "src/vroom/", .module = Module::Library},
    {.start = "src/include/vroom/", .module = Module::Library},
    {.start = "src/command/", .module = Module::Command},
    {.start = "src/include/command/", .module = Module::Command},

    {.start = "src/vir/", .module = Module::Vir},
    {.start = "src/include/vir/", .module = Module::Vir},

    {.start = "src/frontend/lex/", .module = Module::Lex},
    {.start = "src/include/frontend/lex/", .module = Module::Lex},

    {.start = "src/obj/", .module = Module::Object},
    {.start = "src/include/obj/", .module = Module::Object},
    {.start = "src/arch/a64/obj/", .module = Module::Object},
    {.start = "src/arch/x64/obj/", .module = Module::Object},
    {.start = "src/platform/", .module = Module::Object},
    {.start = "src/include/platform/", .module = Module::Object},

    {.start = "src/include/frontend/", .module = Module::FrontendTables},

    {.start = "src/ld/", .module = Module::Linker},
    {.start = "src/include/ld/", .module = Module::Linker},
    {.start = "src/arch/a64/ld/", .module = Module::Linker},
    {.start = "src/arch/x64/ld/", .module = Module::Linker},
    {.start = "src/platform/darwin/macho-library", .module = Module::Linker},
    {.start = "src/platform/darwin/macho-debug-map", .module = Module::Linker},
    {.start = "src/platform/darwin/macho-exports", .module = Module::Linker},
    {.start = "src/platform/darwin/macho-linker", .module = Module::Linker},
    {.start = "src/platform/darwin/unwind-info", .module = Module::Linker},
    {.start = "src/platform/wasm/wasm-linker", .module = Module::Linker},
    {.start = "src/platform/win/pe-", .module = Module::Linker},

    {.start = "src/include/arch/a64/", .module = Module::A64Encoder},
    {.start = "src/arch/a64/a64sysreg.h", .module = Module::Assembler},

    {.start = "src/diag/", .module = Module::Diagnostics},
    {.start = "src/include/diag/", .module = Module::Diagnostics},

    {.start = "src/frontend/pp/", .module = Module::Preprocessor},
    {.start = "src/include/frontend/pp/", .module = Module::Preprocessor},

    {.start = "src/as/", .module = Module::Assembler},
    {.start = "src/include/as/", .module = Module::Assembler},
    {.start = "src/arch/a64/as/", .module = Module::Assembler},
    {.start = "src/arch/x64/as/", .module = Module::Assembler},
    {.start = "src/arch/wasm/as/", .module = Module::Assembler},
    /* (the writer of the assembler's own model, arch/wasm/as/was.h) */
    {.start = "src/platform/wasm/", .module = Module::Assembler},
    {.start = "src/include/arch/wasm/as/", .module = Module::Assembler},
    {.start = "src/platform/darwin/apple-dialect-",
     .module = Module::Assembler},

    {.start = "src/frontend/cplusplus/c/", .module = Module::C},
    {.start = "src/include/frontend/cplusplus/c/", .module = Module::C},
    {.start = "src/include/frontend/ast.h", .module = Module::C},
    {.start = "src/frontend/cplusplus/c/lower/", .module = Module::CLower},
    {.start = "src/include/frontend/cplusplus/c/lower.h",
     .module = Module::CLower},

    {.start = "src/codegen/", .module = Module::Codegen},
    {.start = "src/include/codegen/", .module = Module::Codegen},
    {.start = "src/arch/a64/codegen/", .module = Module::Codegen},
    {.start = "src/arch/x64/codegen/", .module = Module::Codegen},
    {.start = "src/arch/a64/vir/", .module = Module::Codegen},
    {.start = "src/arch/x64/vir/", .module = Module::Codegen},
    {.start = "src/arch/wasm/codegen/", .module = Module::Codegen},
    {.start = "src/arch/wasm/vir/", .module = Module::Codegen},

    {.start = "src/include/frontend/cplusplus/",
     .module = Module::CplusplusHeaders},
    {.start = "src/frontend/cplusplus/internal.cppm",
     .module = Module::CplusplusHeaders},
    {.start = "src/frontend/cplusplus/lexer/",
     .module = Module::CplusplusLexer},
    {.start = "src/frontend/cplusplus/parser/",
     .module = Module::CplusplusParser},
    {.start = "src/frontend/cplusplus/diff/",
     .module = Module::CplusplusParser},
    {.start = "src/frontend/cplusplus/ext/", .module = Module::CplusplusParser},
    {.start = "src/frontend/cplusplus/intro/",
     .module = Module::CplusplusParser},
    {.start = "src/frontend/cplusplus/pragmas/",
     .module = Module::CplusplusParser},
    {.start = "src/frontend/cplusplus/sema/syntax/",
     .module = Module::SemaSyntax},
    {.start = "src/frontend/cplusplus/sema/model/",
     .module = Module::SemaModel},
    {.start = "src/frontend/cplusplus/sema/storage/",
     .module = Module::SemaStorage},
    {.start = "src/frontend/cplusplus/sema/context/",
     .module = Module::SemaContext},
    {.start = "src/frontend/cplusplus/sema/diagnostic-sink.h",
     .module = Module::SemaContext},
    {.start = "src/frontend/cplusplus/sema/rules/",
     .module = Module::SemaRules},
    {.start = "src/frontend/cplusplus/sema/lower/",
     .module = Module::SemaLower},
    {.start = "src/frontend/cplusplus/", .module = Module::Cplusplus},

    {.start = "src/frontend/rust/", .module = Module::Rust},
    {.start = "src/include/frontend/rust/", .module = Module::Rust},

    {.start = "src/bin/", .module = Module::Programs},
});

/* not the toolchain's modules: tests, generators, and what the compiled program gets */
constexpr auto outside = std::to_array<const char *>(
    {"src/cmake/", "src/headers/", "src/runtime/", "src/scripts/", "src/test/",
     "src/third_party/", "src/tools/"});
constexpr auto suffixes =
    std::to_array<const char *>({".cpp", ".cppm", ".h", ".inc", ".c"});

/* the streams of <stdio.h>, and its functions that use one unnamed; the header itself is
   allowed, for snprintf */
constexpr auto stream_words =
    std::to_array<const char *>({"FILE", "stderr", "stdin", "stdout"});
constexpr auto stream_functions =
    std::to_array<const char *>({"fopen", "getchar", "perror", "printf",
                                 "putchar", "puts", "scanf", "vprintf"});
constexpr auto io_headers = std::to_array<const char *>(
    {"dirent.h", "fcntl.h", "io.h", "poll.h", "sys/", "termios.h", "unistd.h",
     "windows.h", "winsock2.h"});

/* where no target is named, and the names */
constexpr const char *shared_passes = "src/vir/pass/";
constexpr auto target_words = std::to_array<const char *>(
    {"A64Darwin", "A64Linux", "A64Windows", "Wasm32", "Wasm64", "X8664linux",
     "target_is_wasm"});

Module module_of(const char *path)
{
    size_t longest = 0;
    Module found = Module::Count;
    for (const Place &p : places) {
        size_t n = strlen(p.start);
        if (n > longest && starts_with(path, p.start)) {
            longest = n;
            found = p.module;
        }
    }
    return found;
}

bool in_cplusplus(Module m)
{
    return m >= Module::CplusplusHeaders && m <= Module::Cplusplus;
}

const ModuleRow &row_of(Module m)
{
    return modules[static_cast<size_t>(m)];
}

/* directory/name (n bytes) with its `.` and `..` components resolved, malloc'ed */
char *joined(const char *directory, size_t directory_length, const char *name,
             size_t n)
{
    char *raw =
        vtest_suite::text_format("%.*s%.*s", static_cast<int>(directory_length),
                                 directory, static_cast<int>(n), name);
    char *out = raw;
    const char *p = raw;
    while (*p) {
        size_t length = strcspn(p, "/");
        const char *next = p + length;
        if (*next)
            next++;
        if (word_is(p, length, "..")) {
            if (out > raw)
                out--;
            while (out > raw && out[-1] != '/')
                out--;
        } else if (!word_is(p, length, ".")) {
            memmove(out, p, static_cast<size_t>(next - p));
            out += next - p;
        }
        p = next;
    }
    *out = 0;
    return raw;
}

bool path_less(const char *a, const char *b)
{
    return strcmp(a, b) < 0;
}

/* what an import of the unit counts as an #include of.  sema's model and its storage are one
   partition, above both; importers get it for the model */
const char *stands_for(const char *unit)
{
    if (!strcmp(unit, "src/frontend/cplusplus/sema/model.cppm"))
        return "src/frontend/cplusplus/sema/model/";
    return unit;
}

/* the paths of the tree, to tell which file an #include or import means */
struct Paths {
    common::vector<const char *> sorted;
    ModuleUnits units;

    explicit Paths(const Context &c) : units(c)
    {
        for (const SourceFile &f : c.tree)
            sorted.push_back(f.path);
        std::sort(sorted.begin(), sorted.end(), path_less);
    }

    bool has(const char *path) const
    {
        return std::binary_search(sorted.begin(), sorted.end(), path,
                                  path_less);
    }

    /* the file, malloc'ed: beside the including one, then in src/include/ and the host's
       directories there.  One in none of them is the build's (it generates tables at the path
       they would have in src/include/) or the system's: the path in src/include/ then, and no
       row matches it when it is the system's */
    char *resolve(const char *from, const Include &inc) const
    {
        const char *closer = ">";
        if (inc.open == '"')
            closer = "\"";
        ptrdiff_t length = path_length(inc, closer);
        if (length <= 0)
            return nullptr;
        auto n = static_cast<size_t>(length);
        if (inc.open == '"') {
            const char *slash = strrchr(from, '/');
            char *beside = joined(from, static_cast<size_t>(slash - from) + 1,
                                  inc.path, n);
            if (has(beside))
                return beside;
            free(beside);
        }
        static constexpr auto roots = std::to_array<const char *>(
            {"src/include/", "src/include/host-posix/",
             "src/include/host-windows/"});
        for (const char *root : roots) {
            char *path = joined(root, strlen(root), inc.path, n);
            if (has(path))
                return path;
            free(path);
        }
        if (inc.open == '<')
            return nullptr;
        return joined(roots[0], strlen(roots[0]), inc.path, n);
    }
};

struct Finding {
    char *key = nullptr; /* what it is about, however often the file does it */
    char *message = nullptr;
};

bool finding_less(const Finding &a, const Finding &b)
{
    return strcmp(a.key, b.key) < 0;
}

struct Scan {
    common::vector<Finding> found;
    int files = 0, includes = 0, homeless = 0, known = 0, stale = 0;

    void add(const char *kind, const char *file, const char *what,
             char *message)
    {
        found.push_back(
            {.key = vtest_suite::text_format("%s %s %s", kind, file, what),
             .message = message});
    }

    void include(const SourceFile &f, Module from, const char *target, int line)
    {
        Module to = module_of(target);
        if (to == Module::Count || to == from)
            return;
        includes++;
        if (!(row_of(from).uses & bit(to))) {
            add("above", f.path, target,
                vtest_suite::text_format(
                    "%s:%d: %s may not use %s: it includes %s", f.path, line,
                    row_of(from).name, row_of(to).name, target));
            return;
        }
        if (in_cplusplus(from) && in_cplusplus(to))
            return;
        if (!starts_with(target, "src/include/") && !ends_with(target, ".cppm"))
            add("internal", f.path, target,
                vtest_suite::text_format(
                    "%s:%d: %s is %s's own (a header others use is in "
                    "src/include/)",
                    f.path, line, target, row_of(to).name));
    }

    void system_header(const SourceFile &f, const Include &inc, int line)
    {
        ptrdiff_t length = path_length(inc, ">");
        if (inc.open != '<' || length <= 0)
            return;
        char *name = vtest_suite::text_format("%.*s", static_cast<int>(length),
                                              inc.path);
        for (const char *header : io_headers) {
            if (starts_with(name, header)) {
                add("io", f.path, name,
                    vtest_suite::text_format(
                        "%s:%d: common does no I/O (port does): it includes "
                        "<%s>",
                        f.path, line, name));
                break;
            }
        }
        free(name);
    }

    void stream(const SourceFile &f, const char *word, int line)
    {
        add("io", f.path, word,
            vtest_suite::text_format(
                "%s:%d: common does no I/O (port does): it uses %s", f.path,
                line, word));
    }

    void streams(const SourceFile &f)
    {
        char *code = mask_code(f.text, f.size, ' ', 1, false);
        const char *end = code + f.size;
        LineCounter lines = {.text = code};
        const char *p = code;
        while (p < end) {
            if (!is_word(*p)) {
                p++;
                continue;
            }
            const char *stop = word_end(p, end);
            auto length = static_cast<size_t>(stop - p);
            for (const char *word : stream_words)
                if (word_is(p, length, word))
                    stream(f, word, lines.at(static_cast<size_t>(p - code)));
            /* (a call: `printf` is also the name of an attribute's argument) */
            const char *after = skip_space(stop, end);
            for (const char *word : stream_functions)
                if (after < end && *after == '(' && word_is(p, length, word))
                    stream(f, word, lines.at(static_cast<size_t>(p - code)));
            p = stop;
        }
        free(code);
    }

    void targets(const SourceFile &f)
    {
        char *code = mask_code(f.text, f.size, ' ', 1, false);
        const char *end = code + f.size;
        LineCounter lines = {.text = code};
        const char *p = code;
        while (p < end) {
            if (!is_word(*p)) {
                p++;
                continue;
            }
            const char *stop = word_end(p, end);
            for (const char *word : target_words)
                if (word_is(p, static_cast<size_t>(stop - p), word))
                    add("target", f.path, word,
                        vtest_suite::text_format(
                            "%s:%d: a shared pass names no target (it asks "
                            "vir/target-traits.h for a fact): %s",
                            f.path, lines.at(static_cast<size_t>(p - code)),
                            word));
            p = stop;
        }
        free(code);
    }

    /* the include on this line, with the findings after the first `before`:
       one that says why it is there is known */
    void excuse(Context &c, const SourceFile &f, const Include &inc, int line,
                size_t before)
    {
        static constexpr std::string_view marker = "/* layering: ";
        std::string_view rest(inc.path,
                              static_cast<size_t>(inc.line_end - inc.path));
        if (!rest.contains(marker))
            return;
        if (found.size() == before) {
            c.print("%s:%d: allowed: take \"layering:\" out", f.path, line);
            stale++;
            return;
        }
        while (found.size() > before) {
            free(found.back().key);
            free(found.back().message);
            found.pop_back();
            known++;
        }
    }

    void file(Context &c, const Paths &paths, const SourceFile &f)
    {
        Module from = module_of(f.path);
        if (from == Module::Count) {
            c.print("%s: in no module: give it a row in "
                    "src/bin/vtest/check-modules.cpp",
                    f.path);
            homeless++;
            return;
        }
        files++;
        Include inc;
        IncludeLines lines(f);
        while (lines.next(&inc)) {
            size_t before = found.size();
            if (inc.open == import_mark) {
                if (const Unit *unit = paths.units.named_by(f, inc))
                    include(f, from, stands_for(unit->file->path),
                            lines.number);
                excuse(c, f, inc, lines.number, before);
                continue;
            }
            char *target = paths.resolve(f.path, inc);
            if (target)
                include(f, from, target, lines.number);
            else if (from == Module::Common)
                system_header(f, inc, lines.number);
            free(target);
            excuse(c, f, inc, lines.number, before);
        }
        if (from == Module::Common)
            streams(f);
        if (starts_with(f.path, shared_passes))
            targets(f);
    }
};

int run_modules(Context &c)
{
    Selection s = {.suffixes = suffixes.data(),
                   .suffix_count = suffixes.size(),
                   .skips = outside.data(),
                   .skip_count = outside.size()};
    Paths paths(c);
    Scan scan;
    for (const SourceFile &f : c.tree)
        if (selected(s, f.path))
            scan.file(c, paths, f);
    if (!scan.files) {
        c.print("layering: no source file below src/");
        return 1;
    }
    /* one finding for a file and what it names, however often it does */
    common::vector<Finding> &found = scan.found;
    std::sort(found.begin(), found.end(), finding_less);
    size_t distinct = 0;
    for (const Finding &f : found) {
        if (distinct && !strcmp(found[distinct - 1].key, f.key)) {
            free(f.key);
            free(f.message);
        } else {
            found[distinct++] = f;
        }
    }
    found.resize(distinct);

    for (const Finding &f : found)
        c.print("%s", f.message);
    auto fresh = static_cast<int>(found.size());
    c.print("layering: %d files, %d includes between modules; %d known, %d "
            "new, %d stale",
            scan.files, scan.includes, scan.known, fresh, scan.stale);
    return verdict(fresh || scan.stale || scan.homeless);
}

Check module_layers = {
    .name = "layering",
    .about = "a module includes only the modules below it, by their public "
             "headers; no I/O in common/, no target named in vir/pass/",
    .run = run_modules};
CheckRegistration module_layers_registration(&module_layers);

} // namespace

} // namespace vtest_check
