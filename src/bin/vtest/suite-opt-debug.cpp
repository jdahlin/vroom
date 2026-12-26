/*
 * -g after control-flow and record clean-ups (x86-64, src/test/opt-debug/flow.c): at -O0..3 each marked constant is
 * emitted under the source line its #line gives, and -g leaves .text byte for byte as without it.  (The Python also
 * ran llvm-dwarfdump --verify on the object; not kept: no LLVM tool at test time.)
 */
#include "check.h"
#include "collector.h"
#include <array>
#include <elf.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

namespace vtest_suite
{

namespace
{

/* the fixture: where the objects are made (fixture.h) */
struct Context {
    char *root = nullptr, *work = nullptr;
};

Host suite_host; /* (the suite's host: the setup of `workspace` reads it) */
FixtureRef<Context> workspace;

const char *workspace_up(FixtureFrame &, Context &c)
{
    c.root = text_dup(suite_host.source_root);
    mkdir(text_format("%s/build", c.root), 0777);
    c.work = text_format("%s/build/vtest-opt-debug", c.root);
    mkdir(c.work, 0777);
    return nullptr;
}

struct Marker {
    long value;
    int line;
};

const std::array<Marker, 6> markers = {{{.value = 22222, .line = 201},
                                        {.value = 33333, .line = 301},
                                        {.value = 44444, .line = 501},
                                        {.value = 55555, .line = 710},
                                        {.value = 66666, .line = 810},
                                        {.value = 77777, .line = 910}}};

bool word_char(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           (c >= '0' && c <= '9') || c == '_';
}

/* an immediate ($N) or, folded by VIR, a displacement (N(%reg)) on an instruction line */
bool mentions(const char *line, long value)
{
    if (line[0] != '\t' || !(line[1] >= 'a' && line[1] <= 'z'))
        return false;
    char *digits = text_format("%ld", value);
    size_t n = strlen(digits);
    for (const char *p = strstr(line, digits); p; p = strstr(p + 1, digits)) {
        char before = 0;
        if (p > line)
            before = p[-1];
        char after = p[n];
        if (before == '$' && !word_char(after))
            return true;
        if (before != '$' && before != '.' && !word_char(before) &&
            after == '(')
            return true;
    }
    return false;
}

/* the bytes of .text in an ELF64 relocatable object */
bool text_section(const char *image, size_t size, const char **bytes,
                  size_t *length)
{
    if (size < sizeof(Elf64_Ehdr))
        return false;
    const auto eh = load_at<Elf64_Ehdr>(image, 0);
    const auto names_header = load_at<Elf64_Shdr>(
        image, eh.e_shoff + eh.e_shstrndx * sizeof(Elf64_Shdr));
    const char *names = image + names_header.sh_offset;
    for (int i = 0; i < eh.e_shnum; i++) {
        const auto section = load_at<Elf64_Shdr>(
            image, eh.e_shoff + static_cast<size_t>(i) * sizeof(Elf64_Shdr));
        if (!strcmp(names + section.sh_name, ".text")) {
            *bytes = image + section.sh_offset;
            *length = section.sh_size;
            return true;
        }
    }
    return false;
}

char *compile(const Context *c, int level, bool debug, const char *mode,
              const char *output)
{
    common::vector<char *> a;
    a.push_back(text_dup("--target=x86_64-linux-gnu"));
    a.push_back(text_format("-O%d", level));
    if (debug)
        a.push_back(text_dup("-g"));
    a.push_back(text_dup(mode));
    a.push_back(text_format("%s/src/test/opt-debug/flow.c", c->root));
    a.push_back(text_dup("-o"));
    a.push_back(text_dup(output));
    char *err = nullptr;
    if (compile_capture(c->root, a.data(), static_cast<int>(a.size()), &err,
                        nullptr))
        return text_format("%s: %.300s", mode, text_or_empty(err));
    return nullptr;
}

char *judge(void *, const Instance &instance)
{
    const Context *c = &instance.get(workspace);
    int level = atoi(instance.value("level"));
    char *asm_path = text_format("%s/flow%d.s", c->work, level);
    char *why = compile(c, level, true, "-S", asm_path);
    if (why)
        return why;
    size_t n = 0;
    char *assembly = file_text(asm_path, &n);
    int active = 0;
    std::array<bool, 6> seen = {};
    for (char *line = strtok(assembly, "\n"); line;
         line = strtok(nullptr, "\n")) {
        int file = 0, row = 0;
        if (sscanf(line, " .loc %d %d", &file, &row) == 2)
            active = row;
        for (size_t i = 0; i < markers.size(); i++)
            if (mentions(line, markers[i].value)) {
                if (active != markers[i].line)
                    return text_format("%ld has source line %d, expected %d",
                                       markers[i].value, active,
                                       markers[i].line);
                seen[i] = true;
            }
    }
    for (size_t i = 0; i < markers.size(); i++)
        if (!seen[i])
            return text_format("missing code marker %ld", markers[i].value);
    char *debug_o = text_format("%s/debug%d.o", c->work, level);
    char *plain_o = text_format("%s/plain%d.o", c->work, level);
    if ((why = compile(c, level, true, "-c", debug_o)))
        return why;
    if ((why = compile(c, level, false, "-c", plain_o)))
        return why;
    size_t dn = 0, pn = 0;
    char *debug_image = file_text(debug_o, &dn);
    char *plain_image = file_text(plain_o, &pn);
    const char *dt = nullptr, *pt = nullptr;
    size_t dl = 0, pl = 0;
    if (!text_section(debug_image, dn, &dt, &dl) ||
        !text_section(plain_image, pn, &pt, &pl))
        return text_dup("no .text");
    if (dl != pl || memcmp(dt, pt, dl))
        return text_dup("-g changes .text");
    return nullptr;
}

int run_suite(const Host &h, const Options &o)
{
    suite_host = h;
    Collector collector;
    workspace = collector.fixtures().add<Context, workspace_up>("workspace",
                                                                FixtureSuite);
    collector.test("flow")
        .parametrize("level", {"0", "1", "2", "3"})
        .uses({workspace});
    return collector_run("opt-debug", collector, judge, nullptr, o, true);
}

Suite debug_suite = {
    .name = "opt-debug",
    .covers = "src/test/opt-debug",
    .about = "-g rows after control-flow clean-ups; -g leaves .text alone",
    .run = run_suite};
SuiteRegistration debug_registration(&debug_suite);

} // namespace

} // namespace vtest_suite
