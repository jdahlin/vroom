// The code-size suite: how much code v++ makes of files of large programs, and of what kind, against clang
// (doc/TESTING.md, "Code of large programs"; doc/PLAN-codegen-architecture.md, CA0).  A large program's time is spread
// over thousands of functions without a hot loop, so what counts is how much ordinary code there is; `vtest speed`,
// whose programs are small, does not show it.
//
// The files are preprocessed C++ in work/testsuites/v8-units.  Each is compiled to assembly at -O2, and the
// instructions are counted by kind (code_size::Kind).  A file fails when it has more than LIMIT times clang's
// instructions, a ratchet as in the speed suite.  The other kinds are printed: they say where the difference is.
//
// clang's side is suite-code-size-references.h; `--bless` writes it, the one mode that runs clang.  Not in CI: the
// suite needs work/, and is skipped without it when every suite runs.
#include "check.h"
#include "collector.h"
#include "suite-code-size-references.h"
#include <algorithm>
#include <host/posix.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string_view>
#include <unistd.h>

namespace vtest_suite
{

namespace
{

using code_size::Counts;
using code_size::Kind;

struct Unit {
    const char *name = nullptr;
    double limit = 0; /* the most instructions, as a ratio to clang's */
};

const auto UNITS = std::to_array<Unit>({
    {.name = "scanner", .limit = 1.77},
    {.name = "preparser", .limit = 1.16},
    {.name = "json-parser", .limit = 1.40},
    {.name = "bytecode-generator", .limit = 1.18},
    {.name = "scavenger", .limit = 1.48},
    {.name = "mark-compact", .limit = 1.38},
    {.name = "factory", .limit = 1.31},
    {.name = "js-objects", .limit = 1.26},
    {.name = "elements", .limit = 1.22},
    {.name = "runtime-object", .limit = 1.19},
    /* (reducers that call each other: what recursion does to inlining) */
    {.name = "block-instrumentation-phase", .limit = 1.46},
});

constexpr const char *FLAGS =
    "-O2 -std=c++20 -fno-exceptions -fno-rtti -fPIC -fno-strict-aliasing "
    "-ffunction-sections -fdata-sections -msse3 -w -S";
constexpr std::array<const char *, code_size::KINDS> KIND_NAMES = {
    "instr", "moves", "frame",     "branch", "jumps",
    "calls", "zext",  "zext+test", "aborts"};
/* functions that report a failure and end the program */
constexpr std::array<std::string_view, 3> ABORTS = {
    "__libcpp_verbose_abort", "V8_Fatal", "__stack_chk_fail"};

struct CodeSizeContext {
    char *sources = nullptr, *scratch = nullptr, *compiler = nullptr;
};
CodeSizeContext code_size_run;

/* a line of assembly: the mnemonic, and its operands */
struct Line {
    std::string_view mnemonic, operands;
};

/* the first `length` bytes, all when there are fewer (substr can throw, and nothing here links that) */
std::string_view head(std::string_view text, size_t length)
{
    return {text.data(), std::min(length, text.size())};
}

/* what follows the first `length` bytes */
std::string_view tail(std::string_view text, size_t length)
{
    text.remove_prefix(std::min(length, text.size()));
    return text;
}

std::string_view trim(std::string_view text)
{
    while (!text.empty() && (text.front() == ' ' || text.front() == '\t'))
        text.remove_prefix(1);
    while (!text.empty() && (text.back() == ' ' || text.back() == '\t'))
        text.remove_suffix(1);
    return text;
}

/* an instruction: neither a label nor a directive nor a comment */
bool line_is_instruction(std::string_view text, Line *line)
{
    if (size_t comment = text.find('#'); comment != std::string_view::npos)
        text = head(text, comment);
    if (text.empty() || (text.front() != ' ' && text.front() != '\t'))
        return false;
    text = trim(text);
    if (text.empty() || text.front() == '.' || text.back() == ':')
        return false;
    size_t end = text.find_first_of(" \t");
    line->mnemonic = head(text, end);
    line->operands = {};
    if (end != std::string_view::npos)
        line->operands = trim(tail(text, end));
    return true;
}

bool operand_is_register(std::string_view operand)
{
    return !operand.empty() && operand.front() == '%' &&
           operand.find_first_of("(:") == std::string_view::npos;
}

bool operand_is_frame(std::string_view operand)
{
    return operand.contains("(%rsp") || operand.contains("(%rbp");
}

void count(Counts *counts, Kind kind)
{
    (*counts)[static_cast<size_t>(kind)]++;
}

/* what the names of one register's parts share: ax of %eax and %rax, r8 of %r8d */
std::string_view register_stem(std::string_view name)
{
    name = tail(name, 1);
    if (name.size() == 3 && (name.front() == 'e' || name.front() == 'r') &&
        (name[1] < '0' || name[1] > '9'))
        return tail(name, 1);
    if (!name.empty() && name.front() == 'r' && name.back() == 'd')
        return head(name, name.size() - 1);
    return name;
}

/* *extended: the register that the line before extended, none when empty; then this line's */
void line_count(const Line &line, std::string_view *extended, Counts *counts)
{
    const std::string_view name = line.mnemonic;
    const std::string_view was_extended = *extended;

    *extended = {};
    count(counts, Kind::Instructions);
    if (name.starts_with("call")) {
        count(counts, Kind::Calls);
        for (std::string_view abort : ABORTS)
            if (line.operands.contains(abort))
                count(counts, Kind::Aborts);
        return;
    }
    if (name.starts_with("jmp")) {
        count(counts, Kind::Jumps);
        return;
    }
    if (name.starts_with("j")) {
        count(counts, Kind::Branches);
        return;
    }
    if (!was_extended.empty() && name.starts_with("test") &&
        register_stem(trim(
            tail(line.operands, line.operands.rfind(',') + 1))) == was_extended)
        count(counts, Kind::TestedExtensions);
    if (!name.starts_with("mov"))
        return;
    /* (no comma is in a register's name; one inside an address comes before its last parenthesis) */
    size_t comma = line.operands.rfind(',');
    if (!line.operands.empty() && line.operands.back() == ')')
        comma = line.operands.find(',');
    if (comma == std::string_view::npos)
        return;
    const std::string_view from = trim(head(line.operands, comma)),
                           to = trim(tail(line.operands, comma + 1));
    if (operand_is_register(from) && operand_is_register(to)) {
        if (name.starts_with("movz")) {
            count(counts, Kind::Extensions);
            *extended = register_stem(to);
        } else if (!name.starts_with("movs") || name == "movsd" ||
                   name == "movss") {
            count(counts, Kind::Moves);
        }
    } else if (operand_is_frame(from) || operand_is_frame(to)) {
        count(counts, Kind::Frame);
    }
}

/* compiles unit NAME with COMPILER and counts its assembly; null, or what went wrong */
char *unit_count(const char *name, const char *compiler, Counts *counts)
{
    char *output = text_format("%s/%s.s", code_size_run.scratch, name);
    char *command =
        text_format("%s %s '%s/%s.ii' -o '%s' > '%s.log' 2>&1", compiler, FLAGS,
                    code_size_run.sources, name, output, output);
    if (system(command))
        return text_format("does not compile: %s.log", output);
    size_t length = 0;
    const char *text = file_text(output, &length);
    if (!text)
        return text_format("cannot read %s", output);
    std::string_view rest(text, length);
    std::string_view extended;
    *counts = {};
    while (!rest.empty()) {
        size_t end = rest.find('\n');
        Line line;
        if (line_is_instruction(head(rest, end), &line))
            line_count(line, &extended, counts);
        if (end == std::string_view::npos)
            break;
        rest.remove_prefix(end + 1);
    }
    unlink(output);
    return nullptr;
}

const Counts *reference_find(const char *name)
{
    for (const code_size::Reference &r : code_size::REFERENCES)
        if (!strcmp(r.name, name))
            return &r.counts;
    return nullptr;
}

/* where the judge, a process of its own, leaves a unit's counts for the report */
char *counts_path(const char *name)
{
    return text_format("%s/%s.counts", code_size_run.scratch, name);
}

char *judge_code_size(void *, const Instance &instance)
{
    const char *name = strchr(instance.test, '/') + 1;
    const Counts *clang = reference_find(name);
    if (!clang)
        return text_format("%s has no reference: --bless", name);
    Counts ours;
    if (char *why = unit_count(name, code_size_run.compiler, &ours))
        return why;
    FILE *f = fopen(counts_path(name), "w");
    if (!f)
        return text_format("cannot write %s", counts_path(name));
    for (uint32_t n : ours)
        fprintf(f, "%u ", n);
    fclose(f);
    for (const Unit &unit : UNITS) {
        if (strcmp(unit.name, name) != 0)
            continue;
        const double ratio = static_cast<double>(ours[0]) / (*clang)[0];
        if (ratio > unit.limit)
            return text_format("%.3f times clang's instructions, over its "
                               "limit %.2f",
                               ratio, unit.limit);
    }
    return nullptr;
}

void row_print(const char *name, const Counts &ours, const Counts &clang)
{
    printf("%-20s", name);
    for (size_t k = 0; k < ours.size(); k++)
        printf(" %9.2f", static_cast<double>(ours[k]) /
                             static_cast<double>(clang[k] ? clang[k] : 1));
    printf("\n");
}

void report()
{
    std::array<uint32_t, code_size::KINDS> ours = {}, clang = {};

    printf(
        "\nv++ / clang -O2, of each kind of instruction (lower: less)\n%-20s",
        "");
    for (const char *kind : KIND_NAMES)
        printf(" %9s", kind);
    printf("\n");
    for (const Unit &unit : UNITS) {
        char *text = file_text(counts_path(unit.name), nullptr);
        const Counts *reference = reference_find(unit.name);
        if (!text || !reference)
            continue;
        Counts counts = {};
        for (size_t k = 0; k < counts.size(); k++) {
            counts[k] = static_cast<uint32_t>(strtoul(text, &text, 10));
            ours[k] += counts[k];
            clang[k] += (*reference)[k];
        }
        row_print(unit.name, counts, *reference);
    }
    row_print("all", ours, clang);
    printf("%-20s", "v++");
    for (uint32_t n : ours)
        printf(" %9u", n);
    printf("\n%-20s", "clang");
    for (uint32_t n : clang)
        printf(" %9u", n);
    printf("\n");
}

int references_write(const Host &h)
{
    char *path = text_format("%s/src/bin/vtest/suite-code-size-references.h",
                             h.source_root);
    char *text = text_dup("");
    for (const Unit &unit : UNITS) {
        Counts counts;
        if (char *why = unit_count(unit.name, "clang++", &counts)) {
            fprintf(stderr, "%s: %s\n", unit.name, why);
            return 1;
        }
        text = text_format("%s    {.name = \"%s\",\n     .counts = {", text,
                           unit.name);
        for (size_t k = 0; k < counts.size(); k++) {
            const char *separator = "";
            if (k)
                separator = ", ";
            text = text_format("%s%s%u", text, separator, counts[k]);
        }
        text = text_format("%s}},\n", text);
    }
    FILE *f = fopen(path, "w");
    if (!f) {
        fprintf(stderr, "cannot write %s\n", path);
        return 1;
    }
    fprintf(f,
            "/* Written by `vtest code-size --bless`. */\n"
            "#ifndef VCC_BIN_VTEST_SUITE_CODE_SIZE_REFERENCES_H\n"
            "#define VCC_BIN_VTEST_SUITE_CODE_SIZE_REFERENCES_H\n\n"
            "#include \"suite-code-size-data.h\"\n\n"
            "namespace vtest_suite::code_size\n{\n\n"
            "const auto REFERENCES = std::to_array<Reference>({\n%s});\n\n"
            "} // namespace vtest_suite::code_size\n\n#endif\n",
            text);
    fclose(f);
    return 0;
}

int run_code_size(const Host &h, const Options &o)
{
    Collector collector;
    for (const Unit &unit : UNITS)
        collector.test(text_format("v8/%s", unit.name)).timeout(180000);
    if (o.list)
        return collector_run("code-size", collector, judge_code_size, nullptr,
                             o, true);

    code_size_run.sources =
        text_format("%s/testsuites/v8-units", work_directory(h));
    const char *scratch = text_format("%s/build", h.source_root);
    if (o.out_directory)
        scratch = o.out_directory;
    code_size_run.scratch = text_format("%s/code-size", scratch);
    if (system(text_format("mkdir -p '%s'", code_size_run.scratch)))
        return 1;
    struct stat st = {};
    if (stat(code_size_run.sources, &st)) {
        /* ("needs": `vtest` counts the suite as skipped) */
        fprintf(stderr, "code-size: needs %s (doc/TESTING.md)\n",
                code_size_run.sources);
        return 1;
    }
    if (o.bless)
        return references_write(h);

    /* (the v++ beside this vtest) */
    char *tools = own_executable();
    if (!tools)
        return 1;
    *strrchr(tools, '/') = 0;
    code_size_run.compiler = text_format("'%s/v++'", tools);
    for (const char *flag : o.vflags)
        code_size_run.compiler =
            text_format("%s '%s'", code_size_run.compiler, flag);
    for (const Unit &unit : UNITS)
        unlink(counts_path(unit.name));
    int status = collector_run("code-size", collector, judge_code_size, nullptr,
                               o, true);
    report();
    return status;
}

Suite code_size_suite = {
    .name = "code-size",
    .about = "how much code files of large programs become, and of what kind, "
             "against clang (work/; -O2)",
    .run = run_code_size};
SuiteRegistration code_size_registration(&code_size_suite);

} // namespace

} // namespace vtest_suite
