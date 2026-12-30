// The builtins suite: facts about vcc's builtins that need only v++ (replaces
// `vcc-builtins.py --check-stubs` and `vcc-builtin-bodies.py`).
//   stub/N    a generated stub builtin of a target is refused with its diagnostic naming the builtin
//             ("is not implemented"), and a name of another target or no target "undeclared function"
//   body/FILE the builtins with a C body (src/frontend/cplusplus/c/builtin-body.cpp) leave no out-of-line helper
//             call: each src/test/vcc/builtin_body_*.c compiled with -S for aarch64 and x86-64 at -O0..-O3
//             may call only functions the program defines itself (the binary128 comparisons of aarch64's
//             long double, __eqtf2 ..., excepted: vcc has no inline one yet)
#include "check.h"
#include "collector.h"
#include "port/fd.h"
#include "port/tree.h"
#include <array>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <host/posix.h>

namespace vtest_suite
{

namespace
{

struct StubCase {
    const char *target;
    const char *name;
    const char *diagnostic;
};

const std::array<StubCase, 6> stub_cases = {{
    {.target = "aarch64-linux-gnu",
     .name = "__builtin_neon_vabdh_f16",
     .diagnostic = "is not implemented"},
    {.target = "aarch64-linux-gnu",
     .name = "__builtin_sve_svcntb",
     .diagnostic = "is not implemented"},
    {.target = "aarch64-linux-gnu",
     .name = "__builtin_sme_svcntsb",
     .diagnostic = "is not implemented"},
    {.target = "x86_64-linux-gnu",
     .name = "__builtin_ia32_tileloadd64_internal",
     .diagnostic = "is not implemented"},
    {.target = "x86_64-linux-gnu",
     .name = "__builtin_sve_svcntb",
     .diagnostic = "undeclared function"},
    {.target = "aarch64-linux-gnu",
     .name = "__builtin_vroom_nonexistent",
     .diagnostic = "undeclared function"},
}};

/* the checkout, the scratch directory and the files of the body cases: the fixture sets them up before any case runs
   (the judges below read them as they are, in the forked worker that inherits them) */
struct BuiltinsContext {
    char *root = nullptr;
    char *scratch = nullptr;
    common::vector<char *> bodies;
};

BuiltinsContext builtins;
Host suite_host;
Options suite_options;
FixtureRef<BuiltinsContext> workspace;

const char *workspace_up(FixtureFrame &, BuiltinsContext &c)
{
    c.root = text_dup(suite_host.source_root);
    char *scratch = text_format("%s/build", suite_host.source_root);
    if (suite_options.out_directory)
        scratch = text_dup(suite_options.out_directory);
    c.scratch = text_format("%s/builtins", scratch);
    if (!port::tree_make(c.scratch))
        return "cannot make the scratch directory";
    builtins.root = c.root;
    builtins.scratch = c.scratch;
    return nullptr;
}

char *judge_stub(int index)
{
    const StubCase &c = stub_cases[static_cast<size_t>(index)];
    char *source = text_format("%s/stub-%d.c", builtins.scratch, index);
    FILE *f = fopen(source, "wb");
    if (!f)
        return text_dup("cannot write the probe");
    fprintf(f, "void test(void) { %s(); }\n", c.name);
    fclose(f);
    common::vector<char *> args;
    args.push_back(text_format("--target=%s", c.target));
    for (const char *a :
         std::array<const char *, 3>{"-x", "c", "-fsyntax-only"})
        args.push_back(text_dup(a));
    args.push_back(source);
    char *err = nullptr;
    int status = compile_capture(builtins.scratch, args.data(),
                                 static_cast<int>(args.size()), &err, nullptr);
    unlink(source);
    if (status != 1 || !strstr(err, c.diagnostic) || !strstr(err, c.name))
        return text_format("%s: unexpected diagnostic for %s: %s", c.target,
                           c.name, err);
    return nullptr;
}

bool word_char(char c)
{
    return isalnum(static_cast<unsigned char>(c)) || c == '_';
}

/* the names a program defines or declares: a line `[static ]type name(` */
void own_names(const char *text, common::vector<char *> *names)
{
    for (const char *line = text; line && *line;) {
        const char *eol = strchr(line, '\n');
        size_t n = strlen(line);
        const char *next = nullptr;
        if (eol) {
            n = static_cast<size_t>(eol - line);
            next = eol + 1;
        }
        const char *p = line;
        if (!strncmp(p, "static", 6) && n > 6 &&
            isspace(static_cast<unsigned char>(p[6])))
            p += 6;
        while (p < line + n && isspace(static_cast<unsigned char>(*p)) &&
               p > line)
            p++;
        if (p < line + n && word_char(*p)) {
            const char *q = p;
            while (q < line + n &&
                   (word_char(*q) || isspace(static_cast<unsigned char>(*q)) ||
                    *q == '*'))
                q++;
            if (q < line + n && *q == '(') {
                const char *e = q;
                const char *s = e;
                while (s > p && word_char(s[-1]))
                    s--;
                if (s < e)
                    names->push_back(
                        text_format("%.*s", static_cast<int>(e - s), s));
            }
        }
        line = next;
    }
}

bool is_double_tf2(const char *s)
{
    return strlen(s) == 7 && s[0] == '_' && s[1] == '_' &&
           islower(static_cast<unsigned char>(s[2])) &&
           islower(static_cast<unsigned char>(s[3])) && !strcmp(s + 4, "tf2");
}

char *judge_body(int index)
{
    const char *file = builtins.bodies[index];
    char *path = text_format("%s/src/test/vcc/%s", builtins.root, file);
    size_t length = 0;
    char *text = file_text(path, &length);
    if (!text)
        return text_format("cannot read %s", path);
    common::vector<char *> own;
    own_names(text, &own);
    for (const char *m : {"check_f", "check_", "check_l"})
        own.push_back(text_dup(m));
    common::vector<char *> flags;
    if (const char *at = strstr(text, "vcc-flags: ")) {
        const char *end = strstr(at, "*/");
        if (end) {
            char *list =
                text_format("%.*s", static_cast<int>(end - at - 11), at + 11);
            char *rest = list;
            for (char *w = nullptr; (w = strsep(&rest, " \t\n"));)
                if (*w)
                    flags.push_back(text_dup(w));
        }
    }
    for (const char *triple :
         std::array<const char *, 2>{"aarch64-linux-gnu", "x86_64-linux-gnu"}) {
        bool arm = !strcmp(triple, "aarch64-linux-gnu");
        for (const char *level :
             std::array<const char *, 4>{"-O0", "-O1", "-O2", "-O3"}) {
            common::vector<char *> args;
            for (int k = 0; k < std::ssize(flags); k++)
                args.push_back(flags[k]);
            args.push_back(text_format("--target=%s", triple));
            for (const char *a : std::array<const char *, 5>{"-nostdinc", "-S",
                                                             level, "-o", "-"})
                args.push_back(text_dup(a));
            args.push_back(path);
            char *err = nullptr, *assembly = nullptr;
            int status =
                compile_capture(builtins.root, args.data(),
                                static_cast<int>(args.size()), &err, &assembly);
            if (status)
                return text_format("%s %s %s: %s", file, triple, level, err);
            char *bad = text_dup("");
            for (const char *line = assembly; line && *line;) {
                const char *eol = strchr(line, '\n');
                size_t n = strlen(line);
                const char *next = nullptr;
                if (eol) {
                    n = static_cast<size_t>(eol - line);
                    next = eol + 1;
                }
                const char *p = line;
                while (p < line + n && isspace(static_cast<unsigned char>(*p)))
                    p++;
                const char *callee = nullptr;
                if (arm && !strncmp(p, "bl", 2) &&
                    isspace(static_cast<unsigned char>(p[2])))
                    callee = p + 2;
                if (!arm && !strncmp(p, "call", 4)) {
                    const char *q = p + 4;
                    if (*q == 'q')
                        q++;
                    if (isspace(static_cast<unsigned char>(*q)))
                        callee = q;
                }
                if (callee) {
                    while (isspace(static_cast<unsigned char>(*callee)))
                        callee++;
                    const char *e = callee;
                    while (e < line + n &&
                           !isspace(static_cast<unsigned char>(*e)) &&
                           *e != '*')
                        e++;
                    char *name = text_format(
                        "%.*s", static_cast<int>(e - callee), callee);
                    char *bare = name;
                    while (*bare == '_')
                        bare++;
                    char *at = strchr(bare, '@');
                    if (at)
                        *at = 0;
                    bool known = false;
                    for (int k = 0; k < std::ssize(own); k++)
                        if (!strcmp(own[k], bare))
                            known = true;
                    if (!known && !is_double_tf2(name) && !strstr(bad, name))
                        bad =
                            text_format("%s%s%s", bad,
                                        choose_text(*bad != 0, ", ", ""), name);
                }
                line = next;
            }
            if (*bad)
                return text_format("%s %s %s: calls %s", file, triple, level,
                                   bad);
        }
    }
    return nullptr;
}

/* every line of invalid-arity.c (a call with one argument too many or too few) has exactly one error, in C and C++ */
char *judge_arity(int language)
{
    char *path =
        text_format("%s/src/test/builtins/invalid-arity.c", builtins.root);
    size_t length = 0;
    char *text = file_text(path, &length);
    if (!text)
        return text_format("cannot read %s", path);
    int lines = 0;
    for (const char *p = text; *p; p++)
        if (*p == '\n')
            lines++;
    common::vector<char *> args;
    args.push_back(text_dup("--target=aarch64-linux-gnu"));
    args.push_back(text_dup("-x"));
    args.push_back(text_dup("c"));
    if (language == 1) {
        free(args[2]);
        args[2] = text_dup("c++");
    }
    args.push_back(text_dup("-fsyntax-only"));
    args.push_back(text_dup("-ferror-limit=0"));
    args.push_back(path);
    char *err = nullptr;
    int status = compile_capture(builtins.root, args.data(),
                                 static_cast<int>(args.size()), &err, nullptr);
    common::vector<char> seen;
    for (int i = 0; i <= lines; i++)
        seen.push_back(0);
    int extra = 0;
    for (const char *line = err; line && *line;) {
        const char *eol = strchr(line, '\n');
        const char *next = nullptr;
        if (eol)
            next = eol + 1;
        const char *at = strstr(line, "invalid-arity.c:");
        if (at && (!eol || at < eol)) {
            int ln = atoi(at + 16);
            const char *e = strstr(at, ": error:");
            if (e && (!eol || e < eol)) {
                if (ln >= 1 && ln <= lines)
                    seen[ln] = 1;
                else
                    extra++;
            }
        }
        line = next;
    }
    char *missed = text_dup("");
    for (int i = 1; i <= lines; i++)
        if (!seen[i])
            missed = text_format("%s %d", missed, i);
    if (status != 1 || *missed || extra)
        return text_format(
            "exit %d, lines with no error:%s, errors elsewhere: %d", status,
            missed, extra);
    return nullptr;
}

struct SampleCall {
    const char *name;
    const char *target;
    const char *flags; /* space separated */
    const char *header;
    const char *body;
};

/* valid calls of builtins of clang's tables on both targets; v++ may refuse one (exit 1) but not crash */
const std::array<SampleCall, 16> sample_calls = {{
    {.name = "__builtin_popcount",
     .target = "x86_64-linux-gnu",
     .flags = "",
     .header = "",
     .body = "int f(unsigned x) { return __builtin_popcount(x); }"},
    {.name = "__builtin_popcountl",
     .target = "x86_64-linux-gnu",
     .flags = "",
     .header = "",
     .body = "int f(unsigned long x) { return __builtin_popcountl(x); }"},
    {.name = "__builtin_ia32_crc32qi",
     .target = "x86_64-linux-gnu",
     .flags = "-msse4.2",
     .header = "",
     .body = "unsigned f(unsigned a, unsigned char b) { return "
             "__builtin_ia32_crc32qi(a, b); }"},
    {.name = "__builtin_ia32_crc32si",
     .target = "x86_64-linux-gnu",
     .flags = "-msse4.2",
     .header = "",
     .body = "unsigned f(unsigned a, unsigned b) { return "
             "__builtin_ia32_crc32si(a, "
             "b); }"},
    {.name = "__builtin_ia32_crc32di",
     .target = "x86_64-linux-gnu",
     .flags = "-msse4.2",
     .header = "",
     .body =
         "unsigned long long f(unsigned long long a, unsigned long long b) { "
         "return __builtin_ia32_crc32di(a, b); }"},
    {.name = "__builtin_ia32_addcarryx_u64",
     .target = "x86_64-linux-gnu",
     .flags = "-madx",
     .header = "",
     .body =
         "unsigned char f(unsigned char c, unsigned long long a, unsigned long "
         "long b, unsigned long long *out) { return "
         "__builtin_ia32_addcarryx_u64(c, a, b, out); }"},
    {.name = "__builtin_arm_rbit",
     .target = "aarch64-linux-gnu",
     .flags = "",
     .header = "",
     .body = "unsigned f(unsigned x) { return __builtin_arm_rbit(x); }"},
    {.name = "__builtin_arm_clz64",
     .target = "aarch64-linux-gnu",
     .flags = "",
     .header = "",
     .body =
         "unsigned f(unsigned long long x) { return __builtin_arm_clz64(x); }"},
    {.name = "__builtin_neon_vcntq_v",
     .target = "aarch64-linux-gnu",
     .flags = "",
     .header = "arm_neon.h",
     .body = "uint8x16_t f(uint8x16_t x) { return vcntq_u8(x); }"},
    {.name = "__builtin_neon_vminq_v",
     .target = "aarch64-linux-gnu",
     .flags = "",
     .header = "arm_neon.h",
     .body =
         "uint8x16_t f(uint8x16_t a, uint8x16_t b) { return vminq_u8(a, b); }"},
    {.name = "__builtin_neon_vaddh_f16",
     .target = "aarch64-linux-gnu",
     .flags = "-march=armv8.2-a+fp16",
     .header = "",
     .body =
         "__fp16 f(__fp16 a, __fp16 b) { return __builtin_neon_vaddh_f16(a, "
         "b); }"},
    {.name = "__builtin_neon_vsubh_f16",
     .target = "aarch64-linux-gnu",
     .flags = "-march=armv8.2-a+fp16",
     .header = "",
     .body =
         "__fp16 f(__fp16 a, __fp16 b) { return __builtin_neon_vsubh_f16(a, "
         "b); }"},
    {.name = "__builtin_sve_svcntb",
     .target = "aarch64-linux-gnu",
     .flags = "-march=armv8-a+sve",
     .header = "arm_sve.h",
     .body = "unsigned long long f(void) { return svcntb(); }"},
    {.name = "__builtin_sve_svcntd",
     .target = "aarch64-linux-gnu",
     .flags = "-march=armv8-a+sve",
     .header = "arm_sve.h",
     .body = "unsigned long long f(void) { return svcntd(); }"},
    {.name = "__builtin_sme_svcntsb",
     .target = "aarch64-linux-gnu",
     .flags = "-march=armv9-a+sme",
     .header = "arm_sme.h",
     .body = "unsigned long long f(void) { return svcntsb(); }"},
    {.name = "__builtin_sme_svcntsd",
     .target = "aarch64-linux-gnu",
     .flags = "-march=armv9-a+sme",
     .header = "arm_sme.h",
     .body = "unsigned long long f(void) { return svcntsd(); }"},
}};

char *judge_sample(int index)
{
    const SampleCall &c = sample_calls[static_cast<size_t>(index)];
    char *source = text_format("%s/sample-%d.c", builtins.scratch, index);
    FILE *f = fopen(source, "wb");
    if (!f)
        return text_dup("cannot write the probe");
    if (*c.header)
        fprintf(f, "#include <%s>\n", c.header);
    fprintf(f, "%s\n", c.body);
    fclose(f);
    for (int level = 0; level < 4; level++) {
        common::vector<char *> args;
        args.push_back(text_format("--target=%s", c.target));
        char *flags = text_dup(c.flags);
        char *rest = flags;
        for (char *w = nullptr; (w = strsep(&rest, " "));)
            if (*w)
                args.push_back(text_dup(w));
        args.push_back(text_dup("-ffreestanding"));
        args.push_back(text_dup("-isystem"));
        args.push_back(text_format("%s/src/headers", builtins.root));
        args.push_back(text_dup("-Werror=implicit-function-declaration"));
        args.push_back(text_format("-O%d", level));
        args.push_back(text_dup("-c"));
        args.push_back(source);
        args.push_back(text_dup("-o"));
        args.push_back(text_dup(port::NULL_DEVICE));
        char *err = nullptr;
        int status =
            compile_capture(builtins.scratch, args.data(),
                            static_cast<int>(args.size()), &err, nullptr);
        if (status != 0 && status != 1) {
            unlink(source);
            return text_format("%s at -O%d: exit %d", c.name, level, status);
        }
    }
    unlink(source);
    return nullptr;
}

char *judge_builtins(void *, const Instance &instance)
{
    instance.get(workspace); /* (sets `builtins` up in this process) */
    int index = instance.index;
    if (index < static_cast<int>(stub_cases.size()))
        return judge_stub(index);
    int k = index - static_cast<int>(stub_cases.size());
    if (k < 2)
        return judge_arity(k);
    k -= 2;
    if (k < static_cast<int>(sample_calls.size()))
        return judge_sample(k);
    return judge_body(k - static_cast<int>(sample_calls.size()));
}

int run_builtins(const Host &h, const Options &o)
{
    suite_host = h;
    suite_options = o;
    Collector collector;
    workspace = collector.fixtures().add<BuiltinsContext, workspace_up>(
        "workspace", FixtureSuite);
    char *dir = text_format("%s/src/test/vcc", h.source_root);
    const std::array<const char *, 1> suffixes = {".c"};
    common::vector<char *> all;
    files_below(dir, suffixes.data(), 1, &all);
    for (const auto &stub : stub_cases)
        collector.test(text_format("stub/%s/%s", stub.target, stub.name))
            .uses({workspace});
    collector.test("arity/c").uses({workspace});
    collector.test("arity/c++").uses({workspace});
    for (const SampleCall &c : sample_calls)
        collector.test(text_format("sample/%s", c.name)).uses({workspace});
    for (int i = 0; i < std::ssize(all); i++)
        if (!strncmp(all[i], "builtin_body_", 13)) {
            builtins.bodies.push_back(all[i]);
            collector.test(text_format("body/%s", all[i])).uses({workspace});
        }
    return collector_run("builtins", collector, judge_builtins, nullptr, o,
                         true);
}

Suite builtins_suite = {.name = "builtins",
                        .covers = "src/test/builtins src/test/vcc",
                        .about = "builtin stubs are refused with their "
                                 "diagnostic, builtins with a C body call no "
                                 "helper",
                        .run = run_builtins};
SuiteRegistration builtins_registration(&builtins_suite);

} // namespace

} // namespace vtest_suite
