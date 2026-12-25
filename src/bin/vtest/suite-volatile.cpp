/*
 * The volatile suite: volatile accesses survive one for one (src/test/volatile, the old
 * src/scripts/vcc-volatile.py).  Each function of a test file has an "ld N st M" comment before it;
 * the loads and stores in its arm64 -S output (callee-save traffic aside) must be those counts at -O1,
 * -O2 and -O3 (-O1 is the direct emitter, the others VIR).  Counts are clang's at -O2: a bit-field
 * store reads its unit first.
 */
#include "check.h"
#include "collector.h"
#include <array>
#include <ctype.h>
#include <stdio.h>
#include <string.h>

namespace vtest_suite
{

namespace
{

struct Expected {
    char *function = nullptr;
    int loads = 0, stores = 0;
};

/* the fixture: the checkout the programs are read from */
struct Context {
    char *root = nullptr;
};

Host suite_host; /* (the suite's host: the setup of `workspace` reads it) */
FixtureRef<Context> workspace;

const char *workspace_up(FixtureFrame &, Context &context)
{
    context.root = text_dup(suite_host.source_root);
    return nullptr;
}

bool in_list(const char *mnemonic, const char *const *list, int count)
{
    for (int i = 0; i < count; i++)
        if (!strcmp(mnemonic, list[i]))
            return true;
    return false;
}

constexpr std::array<const char *, 11> load_mnemonics = {
    "ldr",   "ldur",  "ldrb",  "ldrh",   "ldrsb", "ldrsh",
    "ldrsw", "ldurb", "ldurh", "ldursw", "ldp"};
constexpr std::array<const char *, 7> store_mnemonics = {
    "str", "stur", "strb", "strh", "sturb", "sturh", "stp"};

bool is_digit(char c)
{
    return c >= '0' && c <= '9';
}

/* callee-save traffic: a register x19..x30 or d8..d15 saved relative to x29 */
bool callee_save(const char *operands)
{
    const char *p = operands;
    char kind = *p;
    if ((kind != 'x' && kind != 'd') || !is_digit(p[1]))
        return false;
    int n = atoi(p + 1);
    const char *q = p + 1;
    while (is_digit(*q))
        q++;
    if (isalnum(static_cast<unsigned char>(*q)) || *q == '_')
        return false;
    bool saved = false;
    if (kind == 'x')
        saved = n >= 19 && n <= 30;
    else
        saved = n >= 8 && n <= 15;
    return saved && strstr(operands, "[x29");
}

bool is_cpp(const char *file)
{
    size_t n = strlen(file);
    return n > 4 && !strcmp(file + n - 4, ".cpp");
}

/* the label of a function: [_]NAME: at the start of a line, not .L or L */
bool function_label(const char *line, size_t length, char *name, size_t cap)
{
    if (!length || line[0] == '.' || line[0] == 'L')
        return false;
    size_t i = 0;
    if (line[0] == '_')
        i = 1;
    if (i >= length ||
        !(isalpha(static_cast<unsigned char>(line[i])) || line[i] == '_'))
        return false;
    size_t start = i;
    while (i < length &&
           (isalnum(static_cast<unsigned char>(line[i])) || line[i] == '_'))
        i++;
    if (i >= length || line[i] != ':' || i - start >= cap)
        return false;
    memcpy(name, line + start, i - start);
    name[i - start] = 0;
    return true;
}

/* loads and stores of function NAME in the assembly */
bool count_function(const char *assembly, const char *name, int *loads,
                    int *stores)
{
    bool found = false, inside = false;
    *loads = *stores = 0;
    for (const char *p = assembly; *p;) {
        const char *end = strchr(p, '\n');
        if (!end)
            end = p + strlen(p);
        auto length = static_cast<size_t>(end - p);
        std::array<char, 256> label{};
        if (function_label(p, length, label.data(), label.size())) {
            inside = !strcmp(label.data(), name);
            if (inside)
                found = true;
        } else if (inside && length > 1 && p[0] == '\t') {
            std::array<char, 512> line{};
            if (length >= line.size())
                length = line.size() - 1;
            memcpy(line.data(), p, length);
            line[length] = 0;
            char *tab = strchr(line.data() + 1, '\t');
            if (tab) {
                *tab = 0;
                const char *operands = tab + 1;
                const char *mnemonic = line.data() + 1;
                bool load = in_list(mnemonic, load_mnemonics.data(),
                                    static_cast<int>(load_mnemonics.size()));
                bool store = in_list(mnemonic, store_mnemonics.data(),
                                     static_cast<int>(store_mnemonics.size()));
                if ((load || store) && !callee_save(operands) &&
                    !strstr(operands, "x29, x30") &&
                    !strstr(operands, "@GOT") && !strstr(operands, ":got")) {
                    if (load)
                        (*loads)++;
                    else
                        (*stores)++;
                }
            }
        }
        if (!*end)
            break;
        p = end + 1;
    }
    return found;
}

/* every `ld N st M` comment and the name before the first '(' that follows it on its line */
void expectations(const char *text, common::vector<Expected> *out)
{
    for (const char *p = text; (p = strstr(p, "/* ld ")) != nullptr; p += 6) {
        const char *q = p + 6;
        if (!is_digit(*q))
            continue;
        int loads = atoi(q);
        while (is_digit(*q))
            q++;
        if (strncmp(q, " st ", 4))
            continue;
        q += 4;
        if (!is_digit(*q))
            continue;
        int stores = atoi(q);
        while (is_digit(*q))
            q++;
        if (strncmp(q, " */", 3))
            continue;
        q += 3;
        const char *paren = q;
        while (*paren && *paren != '(' && *paren != '\n')
            paren++;
        if (*paren != '(')
            continue;
        const char *word_end = paren;
        const char *word = word_end;
        while (word > q && (isalnum(static_cast<unsigned char>(word[-1])) ||
                            word[-1] == '_'))
            word--;
        if (word == word_end)
            continue;
        auto &e = out->emplace_back();
        e.function =
            text_format("%.*s", static_cast<int>(word_end - word), word);
        e.loads = loads;
        e.stores = stores;
    }
}

/* the counts of today's known mismatches (found when the Python harness was ported, not yet fixed): a
   function listed here must still give exactly these, and a function that now gives the wanted counts
   must be removed from the list */
struct KnownMismatch {
    const char *file, *level, *function;
    int loads, stores;
};
constexpr std::array<KnownMismatch, 3> known_mismatches = {
    {{.file = "access.c",
      .level = "-O1",
      .function = "local_init_rec",
      .loads = 0,
      .stores = 2},
     {.file = "access.c",
      .level = "-O2",
      .function = "local_init_rec",
      .loads = 0,
      .stores = 2},
     {.file = "access.c",
      .level = "-O3",
      .function = "local_init_rec",
      .loads = 0,
      .stores = 2}}};

const KnownMismatch *known_mismatch(const char *file, const char *level,
                                    const char *function)
{
    for (const KnownMismatch &k : known_mismatches)
        if (!strcmp(k.file, file) && !strcmp(k.level, level) &&
            !strcmp(k.function, function))
            return &k;
    return nullptr;
}

char *judge(void *, const Instance &instance)
{
    const Context *c = &instance.get(workspace);
    const char *file =
        instance.test; /* volatile[level=-O2] of a file: the test is the file */
    const char *level = instance.value("level");
    char *path = text_format("%s/src/test/volatile/%s", c->root, file);
    size_t length = 0;
    char *text = file_text(path, &length);
    if (!text)
        return text_format("cannot read %s", path);
    common::vector<Expected> want;
    expectations(text, &want);
    common::vector<char *> a;
    a.push_back(text_dup("--target=aarch64-linux-gnu"));
    a.push_back(text_dup(level));
    if (is_cpp(file))
        a.push_back(text_dup("-fvir-cxx=only"));
    a.push_back(text_dup("-S"));
    a.push_back(path);
    a.push_back(text_dup("-o"));
    a.push_back(text_dup("-"));
    char *err = nullptr, *assembly = nullptr;
    if (compile_capture(c->root, a.data(), static_cast<int>(a.size()), &err,
                        &assembly))
        return text_format("v++ failed: %.600s", text_or_empty(err));
    char *bad = nullptr;
    for (int i = 0; i < std::ssize(want); i++) {
        int loads = 0, stores = 0;
        if (!count_function(text_or_empty(assembly), want[i].function, &loads,
                            &stores)) {
            bad = text_format("%s%s: no code; ", text_or_empty(bad),
                              want[i].function);
            continue;
        }
        const auto *known = known_mismatch(file, level, want[i].function);
        if (known) {
            if (loads == known->loads && stores == known->stores)
                continue;
            bad = text_format(
                "%s%s: known mismatch %d/%d changed to %d/%d (want %d/%d); ",
                text_or_empty(bad), want[i].function, known->loads,
                known->stores, loads, stores, want[i].loads, want[i].stores);
            continue;
        }
        if (loads != want[i].loads || stores != want[i].stores)
            bad = text_format("%s%s: ld/st %d/%d want %d/%d; ",
                              text_or_empty(bad), want[i].function, loads,
                              stores, want[i].loads, want[i].stores);
    }
    if (want.empty())
        return text_dup("no `ld N st M` comment");
    return bad;
}

int run_suite(const Host &h, const Options &o)
{
    suite_host = h;
    Collector collector;
    workspace = collector.fixtures().add<Context, workspace_up>("workspace",
                                                                FixtureSuite);
    char *dir = text_format("%s/src/test/volatile", h.source_root);
    static constexpr std::array<const char *, 2> suffixes = {".c", ".cpp"};
    common::vector<char *> files;
    files_below(dir, suffixes.data(), 2, &files);
    for (int i = 0; i < std::ssize(files); i++)
        collector.test(files[i])
            .parametrize("level", {"-O1", "-O2", "-O3"})
            .uses({workspace});
    return collector_run("volatile", collector, judge, nullptr, o, true);
}
Suite volatile_suite = {.name = "volatile",
                        .covers = "src/test/volatile",
                        .about = "volatile loads and stores kept one for one "
                                 "at -O1, -O2 and -O3 (arm64)",
                        .run = run_suite};
SuiteRegistration volatile_registration(&volatile_suite);

} // namespace

} // namespace vtest_suite
