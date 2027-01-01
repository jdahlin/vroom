/*
 * x86 intrinsics: every builtin of the generated tables (frontend/x86-instructions.h, x86-stencil-names.h with
 * arch/x64/codegen/x86-stencils.h) called on pseudo-random and extreme operands, v++'s result against clang's, taken
 * once (src/test/x86intrinsics/clang-hashes.txt: NAME, the program's hash or `-` where clang's program does not run or
 * is not deterministic, clang's flags).  One program per builtin, generated here from its row's signature; a new row
 * needs a line in the hashes file (--set x86-intrinsics.dump=DIR writes the programs and their flags for clang) or is only compiled.
 * A program whose feature this CPU lacks (cpuid and xgetbv, host-cpu.h; --cpu-mask a,b pretends it does) is
 * compiled and never run, and the summary counts those per missing feature; a program that dies by a signal or
 * runs over the time limit fails by its name (--cpu-claim f pretends the host has f, to see that path).  `--cxx` compiles the
 * programs as C++ (vtest -k cxx: the same cases with language c++), and --set x86-intrinsics.stride=N takes every Nth builtin.
 */
#include "check.h"
#include "collector.h"
#include "option.h"
#include "frontend/x86-instructions.h"
#include "host-cpu.h"
#include "native.h"
#include "regex.h"
#include <algorithm>
#include <array>
#include <stdio.h>
#include <stdlib.h>
#include <signal.h>
#ifndef _WIN32
#include <sys/resource.h>
#endif
#include <string.h>
#include <host/posix.h>
#include "port/process.h"

namespace vtest_suite
{

namespace
{

const char *const prelude_text = R"VPROBE(#include <stdio.h>
#include <string.h>
typedef char v16c __attribute__((vector_size(16)));
typedef unsigned char v16u __attribute__((vector_size(16)));
typedef short v8s __attribute__((vector_size(16)));
typedef unsigned short v8u __attribute__((vector_size(16)));
typedef int v4i __attribute__((vector_size(16)));
typedef long long v2q __attribute__((vector_size(16)));
typedef float v4f __attribute__((vector_size(16)));
typedef double v2d __attribute__((vector_size(16)));

static unsigned long long hash = 0xcbf29ce484222325ull;
static unsigned long long state = 1;
static unsigned char data[3][16] __attribute__((aligned(16)));

static void add(const void *p, int size)
{
    const unsigned char *b = (const unsigned char *)p;
    for (int i = 0; i < size; i++)
        hash = (hash ^ b[i]) * 0x100000001b3ull;
}

/* random bits; small values, equal operands, extremes and plain floats in
   turn */
static void fill(int round)
{
    for (int o = 0; o < 3; o++) {
        unsigned long long r[2];
        for (int k = 0; k < 2; k++) {
            state = state * 6364136223846793005ull + 1442695040888963407ull;
            r[k] = state ^ (state >> 29);
            if (round % 8 == 1)
                r[k] &= 0x0303030303030303ull;
            if (round % 8 == 2)
                r[k] = 0x8000800080008000ull;
            if (round % 8 == 3)
                r[k] = 0x7fff7fff80008000ull;
        }
        memcpy(data[o], r, 16);
        if (round % 8 == 4) {
            float f[4];
            for (int k = 0; k < 4; k++)
                f[k] = (float)((int)(r[k & 1] >> (8 * k)) % 1000) / 8;
            memcpy(data[o], f, 16);
        }
        if (round % 8 == 5) {
            double d[2] = {(double)(int)r[0] / 16, (double)(int)r[1] / 16};
            memcpy(data[o], d, 16);
        }
    }
    if (round % 8 == 6)
        memcpy(data[1], data[0], 16);
}
)VPROBE";

const char *const stencil_prelude_text = R"VPROBE(#include <stdio.h>
#include <string.h>

static unsigned long long hash = 0xcbf29ce484222325ull;
static unsigned long long state = 1;
static unsigned char data[6][64] __attribute__((aligned(64)));
static unsigned char memory[8192] __attribute__((aligned(64)));

static void add(const void *p, int size)
{
    const unsigned char *b = (const unsigned char *)p;
    for (int i = 0; i < size; i++)
        hash = (hash ^ b[i]) * 0x100000001b3ull;
}

static void fill(int round)
{
    for (int i = 0; i < 6 * 64 + 8192; i += 8) {
        unsigned long long r;
        state = state * 6364136223846793005ull + 1442695040888963407ull;
        r = state ^ (state >> 29);
        if (round % 8 == 1)
            r &= 0x0303030303030303ull;
        if (round % 8 == 2)
            r = 0x8000800080008000ull;
        if (round % 8 == 3)
            r = 0x7fff7fff80008000ull;
        if (round % 8 == 4) {
            float f[2] = {(float)((int)r % 1000) / 8,
                          (float)((int)(r >> 32) % 1000) / 8};
            memcpy(&r, f, 8);
        }
        if (round % 8 == 5) {
            double d = (double)(int)r / 16;
            memcpy(&r, &d, 8);
        }
        if (i < 6 * 64)
            memcpy((unsigned char *)data + i, &r, 8);
        else
            memcpy(memory + i - 6 * 64, &r, 8);
    }
    if (round % 8 == 6)
        memcpy(data[1], data[0], 64);
}
)VPROBE";

struct Builtin {
    char *name =
        nullptr; /* __builtin_ia32_... (a stencil's may be NAME/SHAPE/OPERANDS) */
    char *signature = nullptr;
    frontend::X86InstructionForm form =
        frontend::X86InstructionForm::Binary; /* an instruction's form */
    char *feature = nullptr;
    char *missing =
        nullptr; /* the first feature of `feature` the host lacks, set at collection: null = runs here */
    bool stencil = false;
    unsigned mask = 0;
    common::vector<int> keys;
};

struct Reference {
    char *name = nullptr;
    char *hash = nullptr; /* "-": not run by clang here */
    char *flags = nullptr;
};

struct Context {
    Host host = {};
    const char *root = nullptr, *build = nullptr, *work = nullptr,
               *dump = nullptr;
    const char *level = "-O2";
    const char *language = "c";
    int stride = 1;
    common::vector<char *> vflags; /* --vflags, for vcc */
    const char *break_how = nullptr;
    common::vector<Builtin> builtins;
    common::vector<Reference> references;
};

Context context;

void put(common::vector<char> *to, const char *s)
{
    for (; *s; s++)
        to->push_back(*s);
}

char *finish(common::vector<char> *text)
{
    text->push_back(0);
    return text_dup(&(*text)[0]);
}

/* ---- the tables ---- */

/* the rows of x86-stencils.h's table `name` */
char *section(const char *text, const char *name)
{
    char *start = text_format("inline constexpr auto %s = ", name);
    const char *at = strstr(text, start);
    free(start);
    if (!at)
        return text_dup("");
    at = strchr(at, '\n') + 1;
    const char *end = strstr(at, "\n});");
    if (!end)
        return text_dup("");
    char *copy = static_cast<char *>(malloc(static_cast<size_t>(end - at) + 1));
    memcpy(copy, at, static_cast<size_t>(end - at));
    copy[end - at] = 0;
    return copy;
}

/* the {a,b,c} records of a section, each as its numbers */
void records(const char *text, common::vector<common::vector<long>> *out)
{
    for (const char *p = text; (p = strchr(p, '{')); p++) {
        common::vector<long> &r = out->emplace_back();
        const char *q = p + 1;
        while (*q && *q != '}') {
            /* a row is {1,2,3} or {.name=1,.other=2}: the number is after
               the designator's '=' */
            if (*q == '.') {
                while (*q && *q != '=' && *q != '}')
                    q++;
                if (*q == '=')
                    q++;
            }
            char *end = nullptr;
            r.push_back(strtol(q, &end, 10));
            q = end;
            if (*q == ',')
                q++;
        }
    }
}

bool less_int(int a, int b)
{
    return a < b;
}

void load_tables(Context *c)
{
    size_t n = 0;
    for (const frontend::X86Instruction &row : frontend::x86_instructions) {
        if (row.name[0] == ' ') /* (the front end's own) */
            continue;
        Builtin &b = c->builtins.emplace_back();
        b.name = text_dup(row.name);
        b.signature = text_dup(row.signature);
        b.form = row.form;
        b.feature = text_dup(row.feature);
    }
    /* the stencils */
    char *names_text = file_text(
        text_format("%s/src/include/frontend/x86-stencil-names.h", c->root),
        &n);
    char *code_text = file_text(
        text_format("%s/src/arch/x64/codegen/x86-stencils.h", c->root), &n);
    common::vector<common::vector<long>> kinds, groups, shapes, ranges;
    char *s_kinds = section(code_text, "x64_stencil_kinds");
    records(s_kinds, &kinds);
    char *s_groups = section(code_text, "x64_stencil_groups");
    records(s_groups, &groups);
    char *s_shapes = section(code_text, "x64_stencil_shapes");
    records(s_shapes, &shapes);
    char *s_keys = section(code_text, "x64_stencil_keys");
    records(s_keys, &ranges);
    common::vector<long> rows;
    char *s_rows = section(code_text, "x64_stencil_rows");
    for (const char *p = s_rows; *p;) {
        if (*p >= '0' && *p <= '9') {
            char *end = nullptr;
            rows.push_back(strtol(p, &end, 10));
            p = end;
        } else
            p++;
    }
    common::vector<char *> features;
    char *s_features = section(code_text, "x64_stencil_features_names");
    char *cursor = s_features;
    while (char *line = strsep(&cursor, "\n")) {
        size_t len = strlen(line);
        if (len >= 3 && line[0] == '"' && line[len - 1] == ',' &&
            line[len - 2] == '"')
            features.push_back(
                text_format("%.*s", static_cast<int>(len - 3), line + 1));
    }
    Regex *stencil_row = regex_compile(
        R"re(^\{\.name="([^"]+)",\.signature="([^"]*)"\},)re", nullptr);
    cursor = names_text;
    int index = 0, first = 0;
    while (char *line = strsep(&cursor, "\n")) {
        Match m;
        if (!regex_find(stencil_row, line, strlen(line), 0, &m))
            continue;
        if (index >= std::ssize(rows))
            break;
        const common::vector<long> &kind =
            kinds[static_cast<int>(rows[index++])];
        Builtin &b = c->builtins.emplace_back();
        b.stencil = true;
        b.name = text_format(
            "%.*s", static_cast<int>(m.group_end[1] - m.group_begin[1]),
            line + m.group_begin[1]);
        b.signature = text_format(
            "%.*s", static_cast<int>(m.group_end[2] - m.group_begin[2]),
            line + m.group_begin[2]);
        b.feature = features[static_cast<int>(kind[0])];
        b.mask = static_cast<unsigned>(kind[1]);
        common::vector<int> keys;
        for (long g = first; g < first + kind[2]; g++) {
            const common::vector<long> &shape =
                shapes[static_cast<int>(groups[static_cast<int>(g)][2])];
            for (long r = shape[1]; r < shape[1] + shape[6]; r++)
                for (long k = 0; k < ranges[static_cast<int>(r)][1]; k++)
                    keys.push_back(
                        static_cast<int>(ranges[static_cast<int>(r)][0] + k));
        }
        first += static_cast<int>(kind[2]);
        std::sort(keys.begin(), keys.end(), less_int);
        for (int i = 0; i < 6 && static_cast<int>(keys.size()); i++) {
            int pick = keys[i * (static_cast<int>(keys.size()) - 1) / 5];
            bool seen = false;
            for (int k = 0; k < std::ssize(b.keys); k++)
                seen = seen || b.keys[k] == pick;
            if (!seen)
                b.keys.push_back(pick);
        }
        std::sort(b.keys.begin(), b.keys.end(), less_int);
    }
}

/* ---- the programs ---- */

const char *c_type_of(char code)
{
    switch (code) {
    case 'B':
        return "v16c";
    case 'U':
        return "v16u";
    case 'H':
        return "v8s";
    case 'G':
        return "v8u";
    case 'I':
        return "v4i";
    case 'Q':
        return "v2q";
    case 'F':
        return "v4f";
    case 'E':
        return "v2d";
    case 'c':
        return "char";
    case 'C':
        return "unsigned char";
    case 'N':
        return "short";
    case 'h':
        return "unsigned short";
    case 'i':
        return "int";
    case 'u':
        return "unsigned";
    case 'w':
        return "long long";
    case 'W':
        return "unsigned long long";
    case 'f':
        return "float";
    case 'S':
        return "const char *";
    case 's':
        return "char *";
    case 'P':
        return "const void *";
    case 'p':
        return "void *";
    default:
        return "int";
    }
}

char *instruction_program(const Builtin &b)
{
    common::vector<int> controls;
    controls.push_back(-1);
    if (b.form == frontend::X86InstructionForm::BinaryControl ||
        b.form == frontend::X86InstructionForm::UnaryControl ||
        strstr(b.name, "_byteshift")) {
        controls.clear();
        for (int i = 0; i < 4; i++)
            controls.push_back(i);
    }
    common::vector<char> out;
    put(&out, prelude_text);
    put(&out, "static __attribute__((noinline)) void one(void)\n{\n");
    int count = static_cast<int>(strlen(b.signature)) - 1;
    for (int ci = 0; ci < std::ssize(controls); ci++) {
        int control = controls[ci];
        common::vector<char> declarations, values;
        for (int i = 0; i < count; i++) {
            char code = b.signature[i + 1];
            if (i)
                put(&values, ", ");
            if (control >= 0 && i == count - 1) {
                put(&values, text_format("%d", control));
                continue;
            }
            const char *t = c_type_of(code);
            if (strchr("SsPp", code)) {
                put(&values, text_format("(%s)data[%d]", t, i));
                continue;
            }
            put(&declarations,
                text_format("%s a%d; memcpy(&a%d, data[%d], sizeof a%d);", t, i,
                            i, i, i));
            if (b.form == frontend::X86InstructionForm::Shift && i == 1)
                put(&declarations, " a1 &= 31;");
            put(&declarations, " ");
            put(&values, text_format("a%d", i));
        }
        const char *result = c_type_of(b.signature[0]);
        put(&out, text_format("    { %s\n      %s r = (%s)%s(%s);\n      "
                              "add(&r, sizeof r); }\n",
                              finish(&declarations), result, result, b.name,
                              finish(&values)));
    }
    put(&out, "}\n\nint main(void)\n{\n    for (int round = 0; round < 400; "
              "round++) {\n"
              "        fill(round);\n        one();\n    }\n    "
              "printf(\"%016llx\\n\", hash);\n    return 0;\n}\n");
    return finish(&out);
}

const std::array<const char *, 14> element_types = {
    "char",      "unsigned char",
    "short",     "unsigned short",
    "int",       "unsigned",
    "long",      "unsigned long",
    "long long", "unsigned long long",
    "float",     "double",
    "_Float16",  "__bf16"};

const char *element_of(char code)
{
    switch (code) {
    case 'c':
        return "char";
    case 'C':
        return "unsigned char";
    case 'N':
        return "short";
    case 'h':
        return "unsigned short";
    case 'i':
        return "int";
    case 'u':
        return "unsigned";
    case 'l':
        return "long";
    case 'L':
        return "unsigned long";
    case 'w':
        return "long long";
    case 'W':
        return "unsigned long long";
    case 'f':
        return "float";
    case 'd':
        return "double";
    case 'x':
        return "_Float16";
    case 'g':
        return "__bf16";
    default:
        return "void";
    }
}

char *vector_name(const char *element, int size)
{
    char *s = text_format("v%d_%s", size, element);
    for (char *p = s; *p; p++)
        if (*p == ' ')
            *p = '_';
    return s;
}

struct SigType {
    char kind = 's'; /* v vector, p pointer, s scalar, 0 void */
    char *text = nullptr;
};

const char *const_suffix(char code)
{
    if (code == '^')
        return " const";
    return "";
}

SigType next_type(const char *signature, int *at)
{
    char code = signature[(*at)++];
    SigType t;
    if (code == '*' || code == '^') {
        SigType pointee = next_type(signature, at);
        t.kind = 'p';
        t.text = text_format("%s%s *", pointee.text, const_suffix(code));
        return t;
    }
    if (code >= '3' && code <= '6') {
        SigType element = next_type(signature, at);
        t.kind = 'v';
        t.text = vector_name(element.text, 1 << (code - '0'));
        return t;
    }
    if (code == 'v') {
        t.kind = '0';
        t.text = text_dup("void");
        return t;
    }
    t.text = text_dup(element_of(code));
    return t;
}

bool half_name(const char *name)
{
    Regex *r = regex_compile(R"((ph|sh)(\d+)?(_mask\w*|_round\w*)?$)", nullptr);
    return regex_search(r, name, strlen(name));
}

char *stencil_program(const Builtin &b)
{
    common::vector<SigType> types;
    int at = 0;
    while (b.signature[at])
        types.push_back(next_type(b.signature, &at));
    bool indexed = strstr(b.name, "gather") || strstr(b.name, "scatter");
    common::vector<char> out;
    const char *prelude = stencil_prelude_text;
    char *patched = nullptr;
    if (half_name(b.name)) {
        const char *marker = "        if (i < 6 * 64)";
        const char *where = strstr(prelude, marker);
        patched =
            text_format("%.*s        r &= 0xbfffbfffbfffbfffull;\n%s",
                        static_cast<int>(where - prelude), prelude, where);
        prelude = patched;
    }
    put(&out, prelude);
    for (const char *element : element_types)
        for (int size : {8, 16, 32, 64})
            put(&out,
                text_format("typedef %s %s __attribute__((vector_size(%d)));\n",
                            element, vector_name(element, size), size));
    put(&out, "static __attribute__((noinline)) void one(void)\n{\n");
    for (int ki = 0; ki < std::ssize(b.keys); ki++) {
        int key = b.keys[ki];
        common::vector<char> declarations, values;
        int constants = 0;
        for (int i = 1; i < std::ssize(types); i++) {
            int p = i - 1;
            if (p)
                put(&values, ", ");
            if (b.mask & (1u << p)) {
                put(&values,
                    text_format("%d", (key >> (8 * constants)) & 0xff));
                constants++;
                continue;
            }
            if (types[i].kind == 'p') {
                put(&values, text_format("(%s)(memory + 4096 + 64 * %d)",
                                         types[i].text, p));
                continue;
            }
            put(&declarations,
                text_format("%s a%d; memcpy(&a%d, data[%d], sizeof a%d); ",
                            types[i].text, p, p, p % 6, p));
            if (strstr(b.name, "zg/0") &&
                static_cast<int>(types.size()) - 1 == 1)
                put(&declarations, "a0 |= 1; ");
            if (indexed && p == 2 && types[i].kind == 'v')
                put(&declarations, "for (unsigned k = 0; k < sizeof a2 / "
                                   "sizeof a2[0]; k++) a2[k] &= 31; ");
            put(&values, text_format("a%d", p));
        }
        char *callee = text_dup(b.name);
        char *slash = strchr(callee, '/');
        if (slash)
            *slash = 0;
        if (types[0].kind == '0')
            put(&out,
                text_format("    { %s\n      %s(%s); }\n",
                            finish(&declarations), callee, finish(&values)));
        else
            put(&out, text_format("    { %s\n      %s r = %s(%s);\n      "
                                  "add(&r, sizeof r); }\n",
                                  finish(&declarations), types[0].text, callee,
                                  finish(&values)));
    }
    put(&out, "    add(memory, sizeof memory);\n}\n\nint main(void)\n{\n    "
              "for (int round = 0; round < 48; round++) {\n"
              "        fill(round);\n        one();\n    }\n    "
              "printf(\"%016llx\\n\", hash);\n    return 0;\n}\n");
    return finish(&out);
}

char *short_name(const Builtin &b)
{
    const char *prefix = "__builtin_ia32_";
    const char *from = b.name;
    if (!strncmp(from, prefix, strlen(prefix)))
        from += strlen(prefix);
    char *s = text_dup(from);
    for (char *p = s; *p; p++)
        if (!((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') ||
              (*p >= '0' && *p <= '9') || *p == '_'))
            *p = '_';
    return s;
}

/* ---- the cases ---- */

const char *signal_name(int signal)
{
    if (signal == SIGSEGV)
        return "SIGSEGV";
    if (signal == SIGFPE)
        return "SIGFPE";
    if (signal == SIGABRT)
        return "SIGABRT";
#ifdef SIGBUS
    if (signal == SIGBUS)
        return "SIGBUS";
#endif
#ifdef SIGKILL
    if (signal == SIGKILL)
        return "SIGKILL";
#endif
    return "a signal";
}

char *judge(void *ctx, const Instance &instance)
{
    auto *c = static_cast<Context *>(ctx);
    int index = instance.index;
    const Builtin &b = c->builtins[index * c->stride];
    char *tag = short_name(b);
    char *program = nullptr;
    if (b.stencil)
        program = stencil_program(b);
    else
        program = instruction_program(b);
    if (c->dump) {
        FILE *f = fopen(text_format("%s/%s.c", c->dump, tag), "wb");
        if (f) {
            fputs(program, f);
            fclose(f);
        }
        f = fopen(text_format("%s/%s.meta", c->dump, tag), "wb");
        if (f) {
            fprintf(f, "%s\t%d\t%s\n", b.name, static_cast<int>(b.stencil),
                    text_or_empty(b.feature));
            fclose(f);
        }
        return nullptr;
    }
    const Reference *ref = nullptr;
    for (int i = 0; i < std::ssize(c->references); i++)
        if (!strcmp(c->references[i].name, b.name))
            ref = &c->references[i];
    if (!ref)
        return text_dup("no clang reference in clang-hashes.txt (--set "
                        "x86-intrinsics.dump, "
                        "then the one-off generator)");
    /* --break trap|hang: every program that runs does that first, as a wrong feature claim would (the
       watchdog's own test: `-k NAME` keeps it to one case) */
    if (const char *how = context.break_how) {
        const char *body = "__builtin_trap();";
        if (!strcmp(how, "hang"))
            body = "for (volatile int i = 0;; i++) {}";
        const char *main_text = "int main(void)\n{\n";
        const char *at = strstr(program, main_text);
        if (at)
            program =
                text_format("%.*s%s%s %s\n", static_cast<int>(at - program),
                            program, main_text, body, at + strlen(main_text));
    }
    char *source = text_format("%s/%s.c", c->work, tag);
    if (FILE *f = fopen(source, "wb")) {
        fputs(program, f);
        fclose(f);
    }
    char *object = text_format("%s/%s.o", c->work, tag);
    common::vector<char *> a;
    a.push_back(text_dup("-x"));
    a.push_back(text_dup(c->language));
    char *flags = text_dup(ref->flags);
    while (char *f = strsep(&flags, " "))
        if (*f)
            a.push_back(text_dup(f));
    a.push_back(text_dup(c->level));
    for (int i = 0; i < std::ssize(c->vflags); i++)
        a.push_back(text_dup(c->vflags[i]));
    a.push_back(text_dup("-c"));
    a.push_back(source);
    a.push_back(text_dup("-o"));
    a.push_back(object);
    char *err = nullptr;
    if (compile_capture(c->root, a.data(), static_cast<int>(a.size()), &err,
                        nullptr))
        return text_format("%.300s", text_or_empty(err));
    if (!strcmp(ref->hash, "-"))
        return nullptr; /* compiled only */
    if (b.missing)
        return nullptr; /* compiled only: the host lacks its feature, counted in the summary */
    NativeResult r = native_link_and_run(c->host, c->work, tag, &object, 1,
                                         nullptr, 0, false);
    if (r.why)
        return r.why;
    if (r.timed_out)
        return text_format("hung: no exit in the time limit (feature %s)",
                           text_or_empty(b.feature));
    if (r.signal == SIGILL)
        return text_format("SIGILL: the host claims %s but the program's "
                           "instruction faults",
                           text_or_empty(b.feature));
    if (r.signal)
        return text_format("killed by %s (feature %s)", signal_name(r.signal),
                           text_or_empty(b.feature));
    if (r.exit_code)
        return text_format("exit %d", r.exit_code);
    char *got = text_dup(r.output);
    char *nl = strchr(got, '\n');
    if (nl)
        *nl = 0;
    /* "H1,H2": the approximations (rcpps, rsqrtps) differ between Intel's and
     * AMD's CPUs; each hash is clang's on one vendor's. */
    char *alternatives = text_dup(ref->hash);
    while (char *one = strsep(&alternatives, ","))
        if (!strcmp(got, one))
            return nullptr;
    return text_format("result differs from clang's (%s, clang's %s)", got,
                       ref->hash);
}

/* the programs only compiled, per first missing feature (the judges run forked: counted here, before them) */
void summarize_skips(Context &c)
{
    common::vector<const char *> names;
    common::vector<int> counts;
    int total = 0, n = 0;
    for (int i = 0; i * c.stride < std::ssize(c.builtins); i++) {
        const Builtin &b = c.builtins[i * c.stride];
        n++;
        const char *missing = b.missing;
        if (!missing)
            continue;
        total++;
        int at = -1;
        for (int k = 0; k < std::ssize(names); k++)
            if (!strcmp(names[k], missing))
                at = k;
        if (at < 0) {
            names.push_back(text_dup(missing));
            counts.push_back(0);
            at = static_cast<int>(names.size()) - 1;
        }
        counts[at]++;
    }
    fprintf(stderr,
            "x86-intrinsics: %d of %d builtins run here, %d compiled "
            "only (host lacks):",
            n - total, n, total);
    for (int k = 0; k < std::ssize(names); k++)
        fprintf(stderr, " %s=%d", names[k], counts[k]);
    fprintf(stderr, "\n");
}

OptionSpec dump_option = {
    .key = "x86-intrinsics.dump",
    .about = "write the programs and their flags for clang to DIR",
    .is_text = true,
    .initial = ""};
OptionRegistration dump_option_registration(&dump_option);

OptionSpec stride_option = {.key = "x86-intrinsics.stride",
                            .about = "every Nth builtin (0: the suite's own)",
                            .minimum = 0,
                            .maximum = 100000,
                            .initial = "0"};
OptionRegistration stride_option_registration(&stride_option);

int run_with(const char *suite, const char *language, int stride, const Host &h,
             const Options &o)
{
    if (!host_has_runtime(h)) {
        fprintf(stderr, "%s: needs x86-64 Linux with glibc\n", suite);
        return 0;
    }
    /* a program that dies by a signal must not dump core: the runner's core handler can take seconds each */
#ifndef _WIN32
    struct rlimit no_core = {.rlim_cur = 0, .rlim_max = 0};
    setrlimit(RLIMIT_CORE, &no_core);
#endif
    context = Context();
    context.break_how = o.break_how;
    host_cpu_override(o.cpu_mask, o.cpu_claim);
    context.host = h;
    context.root = text_dup(h.source_root);
    {
        std::array<char, 4096> self = {};
        ssize_t length = port::process_executable(self.data(), self.size());
        if (length > 0) {
            char *slash = strrchr(self.data(), '/');
            *slash = 0;
        }
        context.build = text_dup(self.data());
    }
    context.level = o.level;
    context.language = language;
    context.stride = stride;
    context.vflags = o.vflags;
    if (*option_text("x86-intrinsics.dump"))
        context.dump = option_text("x86-intrinsics.dump");
    if (option_int("x86-intrinsics.stride"))
        context.stride = static_cast<int>(option_int("x86-intrinsics.stride"));
    mkdir(text_format("%s/build", h.source_root), 0777);
    /* (a directory per level: the -O0 and -O1 suites run side by side, and each builtin'"'"'s program,
       object and executable has the same name in both) */
    context.work =
        text_format("%s/build/vtest-%s%s", h.source_root, suite, o.level);
    mkdir(context.work, 0777);
    load_tables(&context);
    size_t n = 0;
    char *refs =
        file_text(text_format("%s/src/test/x86intrinsics/clang-hashes.txt",
                              h.source_root),
                  &n);
    char *cursor = refs;
    while (refs && (cursor != nullptr)) {
        char *line = strsep(&cursor, "\n");
        if (!line)
            break;
        if (!*line || *line == '#')
            continue;
        Reference &r = context.references.emplace_back();
        r.name = strsep(&line, "\t");
        r.hash = strsep(&line, "\t");
        r.flags = text_dup(text_or_empty(line));
    }
    Collector collector;
    for (int i = 0; i * context.stride < std::ssize(context.builtins); i++)
        collector.test(context.builtins[i * context.stride].name);
    /* each case carries the features it needs; the verdict is made here, once, for the judge and the summary */
    for (int i = 0; i < std::ssize(context.builtins); i++) {
        Builtin &b = context.builtins[i];
        const char *missing = host_cpu_first_missing(text_or_empty(b.feature));
        if (missing)
            b.missing = text_dup(missing);
    }
    summarize_skips(context);
    return collector_run(suite, collector, judge, &context, o, true);
}

int run_c(const Host &h, const Options &o)
{
    return run_with("x86-intrinsics", "c", 1, h, o);
}

int run_cxx(const Host &h, const Options &o)
{
    return run_with("x86-intrinsics-cxx", "c++", 10, h, o);
}

Suite c_suite = {
    .name = "x86-intrinsics",
    .covers = "src/arch/x64",
    .about =
        "every x86 builtin on pseudo-random operands against clang's results",
    .run = run_c};
SuiteRegistration c_registration(&c_suite);
Suite cxx_suite = {.name = "x86-intrinsics-cxx",
                   .covers = "src/arch/x64",
                   .about = "the same compiled as C++, every tenth builtin",
                   .run = run_cxx};
SuiteRegistration cxx_registration(&cxx_suite);

} // namespace

} // namespace vtest_suite
