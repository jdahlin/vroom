// The cxx-mangle-unit suite: the Itanium mangler's unit tests (src/test/cxx/mangle, one file per
// section of the ABI's mangling grammar, and the C front end's overloadable functions, a .c file).
// Each `// MANGLE: SYMBOL` line of a file is a symbol the object of `vpp -c` must have (defined or
// referenced); `// MANGLE-XFAIL: SYMBOL reason` one it is known not to have yet (an error once it
// has it).  The expectations are clang's: they were checked with clang++ -c when written, and
// `bench/cxx-mangle.py` still compares against it; this suite needs no other compiler.
#include "check.h"
#include <array>
#include <elf.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

namespace vtest_suite
{

namespace
{

struct MangleContext {
    char *directory = nullptr;
    char *scratch = nullptr;
    CheckCases cases = {};
};

MangleContext mangle;

bool ends_with(const char *s, const char *suffix)
{
    size_t n = strlen(s);
    size_t k = strlen(suffix);
    return n >= k && !strcmp(s + n - k, suffix);
}

/* every symbol name of the object's symbol table (defined or not), one per line, '\n' around the list */
char *object_names(const char *path)
{
    size_t length = 0;
    char *file = file_text(path, &length);
    if (!file || length < sizeof(Elf64_Ehdr))
        return nullptr;
    Elf64_Ehdr header;
    memcpy(&header, file, sizeof header);
    if (memcmp(file, ELFMAG, SELFMAG) ||
        header.e_shoff +
                static_cast<size_t>(header.e_shnum) * sizeof(Elf64_Shdr) >
            length)
        return nullptr;
    char *names = text_dup("\n");
    for (int i = 0; i < header.e_shnum; i++) {
        Elf64_Shdr s;
        memcpy(&s, file + header.e_shoff + static_cast<size_t>(i) * sizeof s,
               sizeof s);
        if (s.sh_type != SHT_SYMTAB || s.sh_link >= header.e_shnum)
            continue;
        Elf64_Shdr strtab;
        memcpy(&strtab,
               file + header.e_shoff +
                   static_cast<size_t>(s.sh_link) * sizeof strtab,
               sizeof strtab);
        if (s.sh_offset + s.sh_size > length ||
            strtab.sh_offset + strtab.sh_size > length)
            return nullptr;
        for (size_t k = 0; k + sizeof(Elf64_Sym) <= s.sh_size;
             k += sizeof(Elf64_Sym)) {
            Elf64_Sym sym;
            memcpy(&sym, file + s.sh_offset + k, sizeof sym);
            if (sym.st_name >= strtab.sh_size || !sym.st_name)
                continue;
            names = text_format("%s%s\n", names,
                                file + strtab.sh_offset + sym.st_name);
        }
    }
    free(file);
    return names;
}

char *judge_mangle(void *, int index)
{
    const char *name = mangle.cases.names.v[index];
    char *source = text_format("%s/%s", mangle.directory, name);
    char *object = text_format("%s/mangle-%d.o", mangle.scratch, index);
    size_t length = 0;
    char *text = file_text(source, &length);
    if (!text)
        return text_format("cannot read %s", source);
    Array<char *> args;
    for (const char *f : std::array<const char *, 8>{
             "-fvir-cxx=on", "--target=aarch64-linux-gnu", "-nostdinc", "-O0",
             "-w", "-c", "-x", "c++"})
        args.add() = text_dup(f);
    if (ends_with(name, ".c")) {
        free(args.v[7]);
        args.v[7] = text_dup("c");
        args.add() = text_dup("-std=c11");
    } else {
        args.add() = text_dup("-std=c++20");
        args.add() = text_dup("-fno-exceptions");
    }
    args.add() = source;
    args.add() = text_dup("-o");
    args.add() = object;
    char *diagnostics = nullptr;
    int status = compile_capture(mangle.directory, args.v, args.n, &diagnostics,
                                 nullptr);
    char *problems = nullptr;
    char *have = nullptr;
    if (status) {
        char *eol = strchr(diagnostics, '\n');
        if (eol)
            *eol = 0;
        problems = text_format("vpp -c failed: %s", diagnostics);
        have = text_dup("\n");
    } else
        have = object_names(object);
    unlink(object);
    if (!have)
        return text_dup("the object has no readable symbol table");
    for (const char *line = text; line && *line;) {
        const char *next = strchr(line, '\n');
        const char *p = line;
        if (p[0] == '/' && p[1] == '/') {
            p += 2;
            while (*p == ' ' || *p == '\t')
                p++;
            if (!strncmp(p, "MANGLE", 6)) {
                p += 6;
                bool xfail = false;
                if (!strncmp(p, "-XFAIL", 6)) {
                    xfail = true;
                    p += 6;
                }
                if (*p == ':') {
                    p++;
                    while (*p == ' ' || *p == '\t')
                        p++;
                    const char *end = p;
                    while (*end && *end != ' ' && *end != '\t' && *end != '\n')
                        end++;
                    if (end > p) {
                        char *needle = text_format(
                            "\n%.*s\n", static_cast<int>(end - p), p);
                        bool found = strstr(have, needle);
                        const char *kind = nullptr;
                        if (xfail && found)
                            kind = "XPASS";
                        else if (!xfail && !found)
                            kind = "missing";
                        if (kind) {
                            const char *before = "";
                            if (problems)
                                before = problems;
                            problems =
                                text_format("%s%s%s %.*s", before,
                                            (problems != nullptr) ? "; " : "",
                                            kind, static_cast<int>(end - p), p);
                        }
                        free(needle);
                    }
                }
            }
        }
        if (!next)
            break;
        line = next + 1;
    }
    return problems;
}

int run_mangle(const Host &h, const Options &o)
{
    mangle.directory = text_format("%s/src/test/cxx/mangle", h.source_root);
    char *scratch = text_format("%s/build", h.source_root);
    if (o.out_directory)
        scratch = text_dup(o.out_directory);
    mangle.scratch = text_format("%s/cxx-mangle-unit", scratch);
    char *make = text_format("mkdir -p '%s'", mangle.scratch);
    if (system(make))
        return 1;
    const std::array<const char *, 2> suffixes = {".cpp", ".c"};
    Array<char *> files;
    files_below(mangle.directory, suffixes.data(), 2, &files);
    for (int i = 0; i < files.n; i++)
        mangle.cases.names.add() = files.v[i];
    mangle.cases.suite = "cxx-mangle-unit";
    mangle.cases.judge = judge_mangle;
    mangle.cases.forked = true;
    return check_run(&mangle.cases, o);
}

Suite mangle_suite = {.name = "cxx-mangle-unit",
                      .about = "the Itanium mangler's symbols, one file per "
                               "ABI section (src/test/cxx/mangle)",
                      .run = run_mangle};
SuiteRegistration mangle_registration(&mangle_suite);

} // namespace

} // namespace vtest_suite
