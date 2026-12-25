/*
 * VIR's interpreter against compiled code (doc/PLAN-vir-passes.md P1), x86-64 and arm64: every function of the C suites that
 * the interpreter runs without touching memory outside its slots and without calls (virtest --run: `ok`), and whose
 * arguments and result are scalars, is called natively with the same arguments; the result must be the
 * interpreter's.  A case is a source file: it is compiled with -fvir-dump-after=canon (`main` renamed), each unit is
 * run by virtest::run on a few argument sets, a generated caller (fork per call) is linked with the object by vlink
 * against glibc and run.  A TU that does not link (the suites' runtime is not linked), has constructors, or that
 * v++ rejects is not checked.  (arm64: on an arm64 host, or under VTEST_QEMU=1; a result of 32 bits or fewer is compared in its low half.)
 */
#include "../virtest/virtest.h"
#include "port/fd.h"
#include "check.h"
#include "collector.h"
#include "collect.h"
#include "native.h"
#include "regex.h"
#include "vir-coverage.h"
#include <array>
#include <elf.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

namespace vtest_suite
{

namespace
{

/* the sources whose checked functions have every (op, type, flags) triple between them (arm64-apple-macos; other hosts
   run every source): --coverage FILE with -j 1 writes the list again, --full runs all */
constexpr auto corpus_darwin = std::to_array<const char *>({
#include "vir-run-check-corpus-darwin.inc"
    nullptr});

struct Context {
    Host host = {};
    char *root = nullptr, *work = nullptr;
    const Options *options = nullptr;
    int calls = 4;
};

Context context;

uint64_t splitmix(uint64_t *state)
{
    uint64_t z = (*state += 0x9e3779b97f4a7c15ULL);
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
    return z ^ (z >> 31);
}

enum class Kind { Int, F32, F64 };

struct Signature {
    common::vector<Kind> args;
    Kind result = Kind::Int;
    char *result_text = nullptr;
};

uint64_t sample(Kind kind, uint64_t *state)
{
    if (kind == Kind::Int) {
        const std::array<uint64_t, 11> pool = {
            0, 1, 2, 7, 100, ~0ULL, ~99ULL, 0x7fffffff, 0x80000000, 0, 0};
        uint64_t pick = splitmix(state) % pool.size();
        if (pick == 9)
            return splitmix(state);
        if (pick == 10)
            return splitmix(state) & 0xffff;
        return pool[pick];
    }
    const std::array<double, 6> pool = {0.0, 1.0, -2.5, 0.1, 1e9, 0.0};
    uint64_t pick = splitmix(state) % pool.size();
    double x = pool[pick];
    if (pick == 5)
        x = static_cast<double>(
                static_cast<int64_t>(splitmix(state) % 2000000) - 1000000) /
            1000.0;
    if (kind == Kind::F32) {
        auto f = static_cast<float>(x);
        uint32_t bits = 0;
        memcpy(&bits, &f, 4);
        return bits;
    }
    uint64_t bits = 0;
    memcpy(&bits, &x, 8);
    return bits;
}

bool is_nan_bits(const char *ty, uint64_t bits)
{
    if (!strcmp(ty, "f32"))
        return (bits & 0x7f800000) == 0x7f800000 && (bits & 0x7fffff);
    if (!strcmp(ty, "f64"))
        return (bits & 0x7ff0000000000000ULL) == 0x7ff0000000000000ULL &&
               (bits & 0xfffffffffffffULL);
    return false;
}

bool kind_of(const char *s, size_t n, Kind *k)
{
    if (n == 3 && !strncmp(s, "int", 3))
        *k = Kind::Int;
    else if (n == 3 && !strncmp(s, "f32", 3))
        *k = Kind::F32;
    else if (n == 3 && !strncmp(s, "f64", 3))
        *k = Kind::F64;
    else
        return false;
    return true;
}

/* the signature of `func @NAME %sN` through its `sig %sN = (a, b) -> r` line; false when not scalar */
bool signature_of(const char *unit, const char *name, Signature *sig)
{
    char *needle = text_format("\nfunc @%s ", name);
    const char *at = strstr(unit, needle);
    free(needle);
    size_t prefix = 0;
    if (!at) { /* (Mach-O: the symbol has a leading underscore) */
        needle = text_format("\nfunc @_%s ", name);
        at = strstr(unit, needle);
        free(needle);
        prefix = 1;
    }
    if (!at)
        return false;
    at += strlen(name) + prefix + 8;
    const char *end = at;
    while (*end && *end != ' ' && *end != '\n' && *end != '(')
        end++;
    char *id = static_cast<char *>(malloc(static_cast<size_t>(end - at) + 1));
    memcpy(id, at, static_cast<size_t>(end - at));
    id[end - at] = 0;
    char *line = text_format("\nsig %s = ", id);
    const char *def = strstr(unit, line);
    free(id);
    free(line);
    if (!def)
        return false;
    def += strlen("\nsig ") + static_cast<size_t>(end - at) + 3;
    if (*def != '(')
        return false;
    const char *close = strchr(def, ')');
    const char *eol = strchr(def, '\n');
    if (!close || !eol || close > eol || strncmp(close, ") -> ", 5))
        return false;
    const char *p = def + 1;
    while (p < close) {
        while (*p == ' ' || *p == ',')
            p++;
        if (p >= close)
            break;
        const char *q = p;
        while (q < close && *q != ',' && *q != ' ')
            q++;
        Kind k = Kind::Int;
        if (!kind_of(p, static_cast<size_t>(q - p), &k))
            return false;
        sig->args.push_back({});
        sig->args.back() = k;
        p = q;
    }
    const char *r = close + 5;
    const char *re = eol;
    while (re > r && (re[-1] == ' ' || re[-1] == '\r'))
        re--;
    return kind_of(r, static_cast<size_t>(re - r), &sig->result);
}

bool has_call(const char *unit)
{
    const char *pattern = R"(^\s*(\S+ = )?(call|invoke)\b)";
    Regex *r = regex_compile(pattern, nullptr);
    for (const char *line = unit; *line;) {
        const char *eol = strchr(line, '\n');
        size_t n = 0;
        if (eol)
            n = static_cast<size_t>(eol - line);
        else
            n = strlen(line);
        if (regex_search(r, line, n))
            return true;
        if (!eol)
            break;
        line = eol + 1;
    }
    return false;
}

/* a Mach-O object's (arm64) defined external symbols, and whether it has constructor sections: the load
   commands by hand, as macho-run.cpp reads an image (no host headers: this builds on Linux too) */
bool read_macho(const char *image, size_t size, common::vector<char *> *globals,
                bool *constructors)
{
    constexpr uint32_t LC_SEGMENT_64 = 0x19, LC_SYMTAB = 2;
    if (size < 32)
        return false;
    const auto commands = load_at<uint32_t>(image, 16);
    size_t at = 32;
    for (uint32_t i = 0; i < commands; i++) {
        if (at + 8 > size)
            return false;
        const auto kind = load_at<uint32_t>(image, at);
        const auto length = load_at<uint32_t>(image, at + 4);
        if (length < 8 || at + length > size)
            return false;
        if (kind == LC_SEGMENT_64 && length >= 72) {
            const auto sections = load_at<uint32_t>(image, at + 64);
            for (uint32_t k = 0; k < sections && 72 + (k + 1) * 80 <= length;
                 k++) {
                const char *name = image + at + 72 + k * 80;
                if (!strncmp(name, "__mod_init_func", 15) ||
                    !strncmp(name, "__mod_term_func", 15) ||
                    !strncmp(name, "__init_offsets", 14))
                    *constructors = true;
            }
        } else if (kind == LC_SYMTAB && length >= 24) {
            const auto symoff = load_at<uint32_t>(image, at + 8);
            const auto count = load_at<uint32_t>(image, at + 12);
            const auto stroff = load_at<uint32_t>(image, at + 16);
            const auto strsize = load_at<uint32_t>(image, at + 20);
            if (stroff > size || strsize > size - stroff || symoff > size ||
                count > (size - symoff) / 16)
                return false;
            for (uint32_t k = 0; k < count; k++) {
                const size_t entry = symoff + static_cast<size_t>(k) * 16;
                const auto name = load_at<uint32_t>(image, entry);
                const auto type = load_at<uint8_t>(image, entry + 4);
                if ((type & 1) && (type & 0xe) == 0xe && name < strsize) {
                    const char *text = image + stroff + name;
                    if (*text == '_') /* (Mach-O's leading underscore) */
                        text++;
                    globals->push_back(text_dup(text));
                }
            }
        }
        at += length;
    }
    return true;
}

/* an object's global functions, and whether it has constructor sections */
bool read_object(const char *image, size_t size,
                 common::vector<char *> *globals, bool *constructors)
{
    if (size >= 4 && load_at<uint32_t>(image, 0) == 0xfeedfacf)
        return read_macho(image, size, globals, constructors);
    if (size < sizeof(Elf64_Ehdr))
        return false;
    const auto eh = load_at<Elf64_Ehdr>(image, 0);
    const auto names_header = load_at<Elf64_Shdr>(
        image, eh.e_shoff + eh.e_shstrndx * sizeof(Elf64_Shdr));
    const char *names = image + names_header.sh_offset;
    for (int i = 0; i < eh.e_shnum; i++) {
        const auto sh = load_at<Elf64_Shdr>(
            image, eh.e_shoff + static_cast<size_t>(i) * sizeof(Elf64_Shdr));
        const char *n = names + sh.sh_name;
        if (!strncmp(n, ".init_array", 11) || !strncmp(n, ".fini_array", 11) ||
            !strncmp(n, ".ctors", 6))
            *constructors = true;
        if (sh.sh_type != SHT_SYMTAB)
            continue;
        const auto strings_header = load_at<Elf64_Shdr>(
            image, eh.e_shoff + sh.sh_link * sizeof(Elf64_Shdr));
        const char *strings = image + strings_header.sh_offset;
        size_t count = sh.sh_size / sizeof(Elf64_Sym);
        for (size_t k = 0; k < count; k++) {
            const auto sym =
                load_at<Elf64_Sym>(image, sh.sh_offset + k * sizeof(Elf64_Sym));
            if (ELF64_ST_BIND(sym.st_info) == STB_GLOBAL &&
                ELF64_ST_TYPE(sym.st_info) == STT_FUNC && sym.st_shndx)
                globals->push_back(text_dup(strings + sym.st_name));
        }
    }
    return true;
}

struct Case {
    char *function = nullptr;
    Signature sig;
    common::vector<uint64_t> args;
    char *type = nullptr;
    uint64_t want = 0;
    bool narrow = false;
};

/* virtest --run on a unit: the `ret TY:0xHEX` line when it ran ok; 0 when not; -1 on a virtest failure */
int interpret(const char *text, size_t length, const char *args, char **type,
              uint64_t *value, char **why)
{
    /* (a run past 20000 instructions is a timeout, which is skipped: a loop on a large argument costs the same
       natively but the interpreter is far slower) */
    std::array<char *, 8> a = {
        const_cast<char *>("virtest"),  const_cast<char *>("--run"),
        const_cast<char *>("--steps"),  const_cast<char *>("20000"),
        const_cast<char *>("--args"),   const_cast<char *>(args),
        const_cast<char *>("unit.vir"), nullptr};
    int count = 7;
    if (!args[0]) {
        a[4] = a[6];
        a[5] = nullptr;
        count = 5;
    }
    char *out = nullptr, *err = nullptr;
    size_t on = 0, en = 0;
    FILE *out_stream = open_memstream(&out, &on);
    FILE *err_stream = open_memstream(&err, &en);
    int status = virtest::run_text(count, a.data(), text, length, out_stream,
                                   err_stream);
    fclose(out_stream);
    fclose(err_stream);
    if (!out)
        out = text_dup("");
    if (!err)
        err = text_dup("");
    if (status) {
        *why = text_format("virtest exit %d: %.200s", status, err);
        return -1;
    }
    const char *eol = strchr(out, '\n');
    size_t first = strlen(out);
    if (eol)
        first = static_cast<size_t>(eol - out);
    if (first < 4 || strncmp(out + first - 4, ": ok", 4))
        return 0;
    const char *ret = strstr(out, "\nret ");
    if (!ret && !strncmp(out, "ret ", 4))
        ret = out - 1;
    if (!ret)
        return 0;
    ret += 5;
    const char *colon = strstr(ret, ":0x");
    if (!colon)
        return 0;
    *type = static_cast<char *>(malloc(static_cast<size_t>(colon - ret) + 1));
    memcpy(*type, ret, static_cast<size_t>(colon - ret));
    (*type)[colon - ret] = 0;
    *value = strtoull(colon + 3, nullptr, 16);
    return 1;
}

/* what goes before argument i */
const char *separator(int i)
{
    if (i)
        return ", ";
    return "";
}

const char *comma(int i)
{
    if (i)
        return ",";
    return "";
}

void put(common::vector<char> *to, const char *s)
{
    for (; *s; s++)
        to->push_back(*s);
}

const char *c_type(Kind k)
{
    if (k == Kind::F32)
        return "float";
    if (k == Kind::F64)
        return "double";
    return "long";
}

char *literal(Kind k, uint64_t bits)
{
    if (k == Kind::Int)
        return text_format("(long)%#llxul",
                           static_cast<unsigned long long>(bits));
    if (k == Kind::F32)
        return text_format("bits_f32(%#llxu)",
                           static_cast<unsigned long long>(bits));
    return text_format("bits_f64(%#llxul)",
                       static_cast<unsigned long long>(bits));
}

/* the C functions of a source whose declared return type is known not to be an integer of 32 bits or fewer: v++'s
   own declaration check (--vcc-layout-checks spells each function's type with typedefs resolved; a type it cannot
   spell, a vector's, leaves the function out).  arm64 leaves the upper half of a narrow result undefined, so every
   other function counts as narrow.  False when the source does not compile. */
bool wide_functions(const Context *c, const common::vector<char *> &flags,
                    common::vector<char *> *names)
{
    common::vector<char *> a;
    for (int i = 0; i < std::ssize(flags); i++)
        a.push_back(flags[i]);
    a.push_back(text_dup("--vcc-layout-checks"));
    a.push_back(text_dup("-fsyntax-only"));
    char *err = nullptr, *text = nullptr;
    if (compile_capture(c->root, a.data(), static_cast<int>(a.size()), &err,
                        &text) ||
        !text)
        return false;
    static constexpr const char *marker =
        "__builtin_types_compatible_p(__typeof__(";
    for (char *at = strstr(text, marker); at; at = strstr(at, marker)) {
        at += strlen(marker);
        char *close = strchr(at, ')');
        char *eol = strchr(at, '\n');
        if (!close || !eol || close > eol)
            break;
        char *type = close + 3; /* "), " */
        char *end = strstr(type, "\"vcc\"");
        if (!end)
            break;
        end -= 3; /* ")," and the space before the string: ")" ends the type */
        char *open =
            nullptr; /* the parameter list; "(*" is a function returning a function pointer */
        for (char *p = type; p < end && !open; p++) {
            if (p[0] == ' ' && p[1] == '(' && p[2] != '*')
                open = p;
        }
        if (!open)
            continue;
        static const std::array<const char *, 15> narrow = {
            "_Bool",       "char",
            "signed char", "unsigned char",
            "short",       "unsigned short",
            "int",         "unsigned int",
            "short int",   "unsigned short int",
            "signed int",  "unsigned",
            "signed",      "bool",
            "const int"};
        bool is_narrow = !strncmp(type, "enum ", 5);
        for (const char *n : narrow) {
            if (strlen(n) == static_cast<size_t>(open - type) &&
                !strncmp(type, n, strlen(n)))
                is_narrow = true;
        }
        if (!is_narrow) {
            char *name = static_cast<char *>(
                malloc(static_cast<size_t>(close - at) + 1));
            memcpy(name, at, static_cast<size_t>(close - at));
            name[close - at] = 0;
            names->push_back(name);
        }
        at = end;
    }
    return true;
}

char *judge(void *ctx, const Instance &instance)
{
    auto *c = static_cast<Context *>(ctx);
    const char *relative = instance.test;
    int index = instance.index;
    char *source = text_format("%s/src/test/%s", c->root, relative);
    char *tag = text_format("t%d", index);
    char *object = text_format("%s/%s.o", c->work, tag);
    common::vector<char *> a;
    c_native_flags(c->host, *c->options, &a, false);
    a.push_back(text_dup("-Dmain=vir_check_original_main"));
    a.push_back(text_dup("-fvir-dump-after=canon"));
    a.push_back(text_dup("-c"));
    a.push_back(text_dup("-o"));
    a.push_back(object);
    a.push_back(source);
    /* (the dump comes back with the diagnostics, on the job's own descriptor) */
    char *dump = nullptr, *err = nullptr;
    int status = compile_capture(c->root, a.data(), static_cast<int>(a.size()),
                                 &dump, nullptr);
    if (status) {
        return nullptr; /* (a test vcc rejects: the suites report it) */
    }
    size_t size = 0;
    char *image = file_text(object, &size);
    common::vector<char *> globals;
    bool constructors = false;
    if (!image || !read_object(image, size, &globals, &constructors) ||
        constructors) {
        return nullptr;
    }
    const bool arm64 = !strcmp(c->host.cpu, "aarch64");
    common::vector<char *> wide;
    if (arm64) {
        common::vector<char *> declaration_flags;
        c_native_flags(c->host, *c->options, &declaration_flags, false);
        declaration_flags.push_back(text_dup("-Dmain=vir_check_original_main"));
        declaration_flags.push_back(source);
        if (!wide_functions(c, declaration_flags, &wide)) {
            return nullptr;
        }
    } /* (no declarations: arm64's results cannot be compared) */
    common::vector<Case> cases;
    bool added = false;
    char *problems = text_dup("");
    for (char *at = strstr(dump, "; function "); at;) {
        char *name = at + 11;
        char *space = strchr(name, ' ');
        char *line_end = strchr(name, '\n');
        if (!space || !line_end)
            break;
        char *function =
            static_cast<char *>(malloc(static_cast<size_t>(space - name) + 1));
        memcpy(function, name, static_cast<size_t>(space - name));
        function[space - name] = 0;
        char *body = line_end + 1;
        char *next = strstr(body, "\n; function ");
        size_t length = strlen(body);
        if (next)
            length = static_cast<size_t>(next - body) + 1;
        char *unit = static_cast<char *>(malloc(length + 2));
        unit[0] = '\n';
        memcpy(unit + 1, body, length);
        unit[length + 1] = 0;
        at = next;
        if (at)
            at++;
        bool global = false;
        for (int i = 0; i < std::ssize(globals); i++)
            global = global || !strcmp(globals[i], function);
        Signature sig;
        if (!strcmp(function, "vir_check_original_main") || !global ||
            !signature_of(unit, function, &sig) || has_call(unit))
            continue;
        /* (Apple arm64 packs stack arguments by their size, and the caller declares every integer a long) */
        if (!strcmp(c->host.os, "darwin") && std::ssize(sig.args) > 8)
            continue;
        bool covered = false;
        uint64_t state = 0;
        for (const char *p = relative; *p; p++)
            state = state * 131 + static_cast<unsigned char>(*p);
        for (const char *p = function; *p; p++)
            state = state * 131 + static_cast<unsigned char>(*p);
        for (int k = 0; k < c->calls; k++) {
            Case cs;
            cs.function = function;
            cs.sig = sig;
            char *list = text_dup("");
            for (int i = 0; i < std::ssize(sig.args); i++) {
                uint64_t v = sample(sig.args[i], &state);
                cs.args.push_back(v);
                char *more = text_format("%s%s%llu", list, comma(i),
                                         static_cast<unsigned long long>(v));
                free(list);
                list = more;
            }
            char *type = nullptr;
            uint64_t value = 0, *dummy = nullptr;
            (void)dummy;
            char *why = nullptr;
            int r = interpret(unit + 1, length, list, &type, &value, &why);
            if (r < 0) {
                char *more = text_format("%s%s: %s\n", problems, function, why);
                free(problems);
                problems = more;
                break;
            }
            if (r == 0 || !strcmp(type, "ptr"))
                continue;
            cs.type = type;
            cs.want = value;
            cs.narrow = true;
            for (int i = 0; i < std::ssize(wide); i++)
                if (!strcmp(wide[i], function))
                    cs.narrow = false;
            cases.push_back(cs);
            if (c->options->coverage && !covered) {
                covered = true;
                added = coverage_add(unit + 1, length) || added;
            }
        }
    }
    if (added && coverage_state().chosen_count < coverage_state().chosen.size())
        coverage_state().chosen[coverage_state().chosen_count++] = relative;
    if (cases.empty()) {
        if (problems[0])
            return problems;
        return nullptr;
    }
    common::vector<char> src;
    put(&src,
        "extern int printf(const char *, ...);\nextern int fflush(void "
        "*);\nextern int fork(void);\n"
        "extern int waitpid(int, int *, int);\nextern void _exit(int);\n");
    if (!strcmp(
            c->host.os,
            "darwin")) /* (arm64 does not trap on a division; a call that crashes is a failure of the run: no fork out of a loaded image) */
        put(&src, "#define CALL(i, body) do { body; } while (0)\n");
    else
        put(&src,
            "#define CALL(i, body) do { fflush(0); int vc_pid = fork(); if "
            "(!vc_pid) { body; fflush(0); _exit(0); } "
            "int vc_st; waitpid(vc_pid, &vc_st, 0); if (vc_st) printf(\"%d "
            "status:%x\\n\", i, vc_st); } while (0)\n");
    put(&src, "static float bits_f32(unsigned b) { float f; "
              "__builtin_memcpy(&f, &b, 4); return f; }\n"
              "static double bits_f64(unsigned long b) { double d; "
              "__builtin_memcpy(&d, &b, 8); return d; }\n");
    common::vector<char *> declared;
    for (int i = 0; i < std::ssize(cases); i++) {
        bool done = false;
        for (int j = 0; j < std::ssize(declared); j++)
            done = done || !strcmp(declared[j], cases[i].function);
        if (done)
            continue;
        declared.push_back(cases[i].function);
        const Signature &s = cases[i].sig;
        const char *ret = "unsigned long";
        if (s.result == Kind::F32)
            ret = "float";
        if (s.result == Kind::F64)
            ret = "double";
        char *params = text_dup("");
        for (int k = 0; k < std::ssize(s.args); k++) {
            char *more =
                text_format("%s%s%s", params, separator(k), c_type(s.args[k]));
            free(params);
            params = more;
        }
        if (s.args.empty())
            params = text_dup("void");
        put(&src,
            text_format("extern %s %s(%s);\n", ret, cases[i].function, params));
    }
    put(&src, "int main(void) {\n");
    for (int i = 0; i < std::ssize(cases); i++) {
        const Case &cs = cases[i];
        char *args = text_dup("");
        for (int k = 0; k < std::ssize(cs.sig.args); k++) {
            char *more = text_format("%s%s%s", args, separator(k),
                                     literal(cs.sig.args[k], cs.args[k]));
            free(args);
            args = more;
        }
        if (cs.sig.result == Kind::Int)
            put(&src, text_format("  CALL(%d, unsigned long vc_r = %s(%s); "
                                  "printf(\"%%d %%lx\\n\", %d, vc_r));\n",
                                  i, cs.function, args, i));
        else if (cs.sig.result == Kind::F32)
            put(&src, text_format("  CALL(%d, float vc_r = %s(%s); unsigned "
                                  "vc_b; __builtin_memcpy(&vc_b, &vc_r, 4); "
                                  "printf(\"%%d %%x\\n\", %d, vc_b));\n",
                                  i, cs.function, args, i));
        else
            put(&src, text_format("  CALL(%d, double vc_r = %s(%s); unsigned "
                                  "long vc_b; __builtin_memcpy(&vc_b, &vc_r, "
                                  "8); printf(\"%%d %%lx\\n\", %d, vc_b));\n",
                                  i, cs.function, args, i));
    }
    put(&src, "  return 0;\n}\n");
    src.push_back(0);
    char *caller_c = text_format("%s/%s-caller.c", c->work, tag);
    if (FILE *f = fopen(caller_c, "wb")) {
        fputs(&src[0], f);
        fclose(f);
    }
    char *caller_o = text_format("%s/%s-caller.o", c->work, tag);
    common::vector<char *> b;
    b.push_back(text_format("--target=%s", c->host.triple));
    b.push_back(text_dup("-w"));
    /* (a function named fmin is the unit's own, to be called, not computed here) */
    b.push_back(text_dup("-fno-builtin"));
    b.push_back(text_dup("-c"));
    b.push_back(caller_c);
    b.push_back(text_dup("-o"));
    b.push_back(caller_o);
    if (compile_capture(c->root, b.data(), static_cast<int>(b.size()), &err,
                        nullptr))
        return text_format("caller does not compile: %.300s",
                           text_or_empty(err));
    std::array<char *, 2> objects = {caller_o, object};
    NativeResult r = native_link_and_run(c->host, c->work, tag, objects.data(),
                                         2, nullptr, 0, false);
    if (r.why) {
        /* (the suites' runtime is not linked) */
        if (problems[0])
            return problems;
        return nullptr;
    }
    if (FILE *f = fopen(text_format("%s/%s.calls", c->work, tag), "wb")) {
        fprintf(f, "%d\n", static_cast<int>(cases.size()));
        fclose(f);
    }
    for (int i = 0; i < std::ssize(cases); i++) {
        const Case &cs = cases[i];
        char *prefix = text_format("\n%d ", i);
        char *text = text_format("\n%s", text_or_empty(r.output));
        const char *line = strstr(text, prefix);
        uint64_t have = 0;
        bool present = false;
        if (line) {
            const char *v = line + strlen(prefix);
            if (!strncmp(v, "status:8", 8))
                continue; /* (SIGFPE: an overflowing or zero division the interpreter wraps; undefined in C) */
            if (strncmp(v, "status:", 7)) {
                have = strtoull(v, nullptr, 16);
                present = true;
            }
        }
        uint64_t mask = ~0ULL;
        if (!strcmp(cs.type, "i32") || !strcmp(cs.type, "f32"))
            mask = 0xffffffffULL;
        if (present && arm64 && cs.narrow && !strcmp(cs.type, "i64") &&
            (have & 0xffffffffULL) == (cs.want & 0xffffffffULL) &&
            (cs.want >> 32 == 0 || cs.want >> 32 == 0xffffffffULL))
            continue; /* (a C function returning 32 bits or fewer, whose result VIR extends: AAPCS64 leaves the upper half of the register undefined) */
        if (present && is_nan_bits(cs.type, have) &&
            is_nan_bits(cs.type, cs.want))
            continue;
        if (!present || (have & mask) != (cs.want & mask)) {
            char *more = text_format("%s%s: interpreter %s:%#llx, native %s\n",
                                     problems, cs.function, cs.type,
                                     static_cast<unsigned long long>(cs.want),
                                     choose_text(present, "other", "missing"));
            free(problems);
            problems = more;
        }
    }
    if (problems[0])
        return problems;
    return nullptr;
}

int run_suite(const Host &h, const Options &o)
{
    if (!host_has_native_runtime(h)) {
        fprintf(stderr, "vir-run-check: needs Linux with glibc\n");
        return 0;
    }
    context.host = h;
    context.root = text_dup(h.source_root);
    context.options = &o;
    mkdir(text_format("%s/build", h.source_root), 0777);
    context.work = text_format("%s/build/vtest-vir-run-check", h.source_root);
    mkdir(context.work, 0777);
    Collector collector;
    const std::array<const char *, 4> suites = {"vcc", "gcc-torture",
                                                "tcc-tests2", "c90"};
    const std::array<const char *, 1> suffixes = {".c"};
    for (const char *s : suites) {
        common::vector<char *> files;
        files_below(text_format("%s/src/test/%s", h.source_root, s),
                    suffixes.data(), 1, &files);
        for (int i = 0; i < std::ssize(files); i++) {
            char *name = text_format("%s/%s", s, files[i]);
            bool wanted = strcmp(h.os, "darwin") || o.full || o.coverage ||
                          !corpus_darwin[0];
            for (size_t k = 0; corpus_darwin[k] && !wanted; k++)
                wanted = !strcmp(corpus_darwin[k], name);
            if (wanted)
                collector.test(name);
        }
    }
    char **old = nullptr;
    int old_count = directory_names(context.work, ".calls", &old);
    for (int i = 0; i < old_count; i++)
        unlink(text_format("%s/%s", context.work, old[i]));
    int status =
        collector_run("vir-run-check", collector, judge, &context, o, false);
    if (const char *out = o.coverage) {
        if (FILE *f = fopen(out, "wb")) {
            for (size_t k = 0; k < coverage_state().chosen_count; k++)
                fprintf(f, "    \"%s\",\n", coverage_state().chosen[k]);
            fclose(f);
        }
        fprintf(
            stderr,
            "vir-run-check: %zu sources cover %zu (op, type, flags) triples\n",
            coverage_state().chosen_count, coverage_state().seen_count);
    }
    /* each judged case left the number of calls it checked (a case runs in a child process) */
    char **counted = nullptr;
    int files = directory_names(context.work, ".calls", &counted);
    long calls = 0;
    for (int i = 0; i < files; i++) {
        size_t size = 0;
        char *text =
            file_text(text_format("%s/%s", context.work, counted[i]), &size);
        if (text)
            calls += strtol(text, nullptr, 10);
    }
    printf("vir-run-check: %ld calls in %d TUs\n", calls, files);
    if (!calls && !o.list && o.filters.empty() && o.nodes.empty())
        return 1;
    return status;
}

Suite run_check_suite = {
    .name = "vir-run-check",
    .covers = "src/vir",
    .about =
        "VIR's interpreter against natively called functions (x86-64, arm64)",
    .run = run_suite};
SuiteRegistration run_check_registration(&run_check_suite);

} // namespace

} // namespace vtest_suite
