/*
 * The debug-info suite: what -g describes (src/test/debug-info, the old src/scripts/debug-info.py).
 * Each program is compiled at -O0 for x86-64 and arm64 Linux and for WebAssembly of both widths;
 * every function's signature (result,
 * parameters, the types under them, members and enumerators included), rendered from the DIEs
 * llvm-dwarfdump prints, is the line of the checked-in expectation, which is clang's rendering
 * (made once by the Python this replaces).  llvm-dwarfdump verifies the object, and no debug
 * section relocates against a function's symbol (a weak copy may be another object's); a failure
 * is a line "FAIL ..." in the text.  A program marked inline-frames is also compiled at -O2: its
 * inlined calls (callee, call line and column, nested) are listed after the signatures.
 * Needs llvm-dwarfdump and llvm-readelf (collection drops the suite without them).
 */
#include "collect.h"
#include "collector.h"
#include <algorithm>
#include <array>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace vtest_suite
{

namespace
{

char *dwarfdump_command = nullptr;
char *readelf_command = nullptr;

struct Attribute {
    char *name = nullptr;
    char *value = nullptr;
};

struct Entry {
    char *tag = nullptr;
    uint64_t offset = 0;
    common::vector<Attribute> attributes;
    common::vector<int> children;
};

struct Dies {
    common::vector<Entry> entries;
    int unit = -1;
};

const char *attribute(const Dies &d, int entry, const char *name)
{
    for (int i = 0; i < std::ssize(d.entries[entry].attributes); i++)
        if (!strcmp(d.entries[entry].attributes[i].name, name))
            return d.entries[entry].attributes[i].value;
    return nullptr;
}

/* "DW_AT_name (\"x\")" lines of `llvm-dwarfdump --debug-info`: the entries, children by depth */
Dies dies_read(const char *object)
{
    Dies d;
    char *dump = command_output(
        text_format("%s --debug-info '%s'", dwarfdump_command, object));
    common::vector<int> open_entries;
    int current = -1;
    for (char *line = dump; dump && *line;) {
        char *end = strchr(line, '\n');
        if (end)
            *end = 0;
        unsigned long long offset = 0;
        int consumed = 0;
        if (sscanf(line, "0x%llx:%n", &offset, &consumed) == 1) {
            const char *p = line + consumed;
            int depth = 0;
            while (*p == ' ') {
                depth++;
                p++;
            }
            depth /= 2;
            if (!strncmp(p, "DW_TAG_", 7)) {
                int length = 0;
                while (p[length] == '_' ||
                       (p[length] >= 'a' && p[length] <= 'z') ||
                       (p[length] >= 'A' && p[length] <= 'Z') ||
                       (p[length] >= '0' && p[length] <= '9'))
                    length++;
                Entry &e = d.entries.emplace_back();
                e.tag = strndup(p + 7, static_cast<size_t>(length - 7));
                e.offset = offset;
                current = static_cast<int>(d.entries.size()) - 1;
                open_entries.resize(static_cast<size_t>(
                    std::min(depth, static_cast<int>(open_entries.size()))));
                if (!open_entries.empty())
                    d.entries[open_entries.back()].children.push_back(current);
                else
                    d.unit = current;
                open_entries.push_back(current);
            }
        } else if (current >= 0) {
            const char *p = line;
            while (*p == ' ' || *p == '\t')
                p++;
            if (!strncmp(p, "DW_AT_", 6)) {
                int length = 0;
                while (p[6 + length] == '_' ||
                       (p[6 + length] >= 'a' && p[6 + length] <= 'z') ||
                       (p[6 + length] >= '0' && p[6 + length] <= '9'))
                    length++;
                const char *open = strchr(p + 6 + length, '(');
                const char *close = strrchr(p, ')');
                if (open && close && close > open) {
                    Attribute &a = d.entries[current].attributes.emplace_back();
                    a.name = strndup(p + 6, static_cast<size_t>(length));
                    a.value = strndup(open + 1,
                                      static_cast<size_t>(close - open - 1));
                }
            }
        }
        if (!end)
            break;
        line = end + 1;
    }
    return d;
}

int entry_at(const Dies &d, const char *reference)
{
    unsigned long long offset = strtoull(reference, nullptr, 16);
    for (int i = 0; i < std::ssize(d.entries); i++)
        if (d.entries[i].offset == offset)
            return i;
    return -1;
}

char *number(const char *value)
{
    if (!value)
        return text_dup("");
    return text_format("%lld", strtoll(value, nullptr, 0));
}

/* a name without its quotes */
char *unquoted(const char *value)
{
    if (!value)
        return text_dup("");
    char *text = text_dup(value);
    size_t n = strlen(text);
    if (n && text[n - 1] == '"')
        text[--n] = 0;
    if (text[0] == '"')
        return text + 1;
    return text;
}

char *render(const Dies &d, int index,
             const common::vector<const char *> &seen);

char *under(const Dies &d, int index, const common::vector<const char *> &seen)
{
    const char *type = attribute(d, index, "type");
    if (!type)
        return text_dup("void");
    int target = entry_at(d, type);
    if (target < 0)
        return text_dup("?");
    return render(d, target, seen);
}

/* the tag without its "_type" */
char *stem(const char *tag)
{
    size_t n = strlen(tag);
    return strndup(tag, n - 5);
}

char *render(const Dies &d, int index, const common::vector<const char *> &seen)
{
    const Entry &e = d.entries[index];
    const char *tag = e.tag;
    const char *name_attribute = attribute(d, index, "name");
    char *name = unquoted(name_attribute);
    if (!name_attribute)
        name = text_dup("");
    if (!strcmp(tag, "base_type"))
        return text_format("%s:%s:%s", name, attribute(d, index, "encoding"),
                           number(attribute(d, index, "byte_size")));
    if (!strcmp(tag, "pointer_type") || !strcmp(tag, "const_type") ||
        !strcmp(tag, "volatile_type") || !strcmp(tag, "restrict_type") ||
        !strcmp(tag, "atomic_type"))
        return text_format("%s(%s)", stem(tag), under(d, index, seen));
    if (!strcmp(tag, "typedef"))
        return text_format("typedef %s=%s", name, under(d, index, seen));
    if (!strcmp(tag, "array_type")) {
        char *text = under(d, index, seen);
        for (int i = 0; i < std::ssize(e.children); i++)
            text = text_format("%s[%s]", text,
                               number(attribute(d, e.children[i], "count")));
        return text;
    }
    if (!strcmp(tag, "subroutine_type")) {
        char *parameters = text_dup("");
        for (int i = 0; i < std::ssize(e.children); i++) {
            const char *separator = ",";
            if (!i)
                separator = "";
            parameters = text_format("%s%s%s", parameters, separator,
                                     render(d, e.children[i], seen));
        }
        return text_format("(%s)->%s", parameters, under(d, index, seen));
    }
    if (!strcmp(tag, "formal_parameter"))
        return under(d, index, seen);
    if (!strcmp(tag, "unspecified_parameters"))
        return text_dup("...");
    if (!strcmp(tag, "structure_type") || !strcmp(tag, "union_type")) {
        if (*name)
            for (int i = 0; i < std::ssize(seen); i++)
                if (!strcmp(seen[i], name))
                    return text_format("%s %s", stem(tag), name);
        common::vector<const char *> inner;
        for (int i = 0; i < std::ssize(seen); i++)
            inner.push_back(seen[i]);
        inner.push_back(name);
        char *members = text_dup("");
        bool first = true;
        for (int i = 0; i < std::ssize(e.children); i++) {
            int c = e.children[i];
            if (strcmp(d.entries[c].tag, "member"))
                continue;
            const char *separator = ";";
            if (first)
                separator = "";
            first = false;
            const char *member_name = attribute(d, c, "name");
            const char *label = "";
            if (member_name)
                label = member_name; /* (as printed, quotes included) */
            members =
                text_format("%s%s%s:%s@%s/%s/%s", members, separator, label,
                            render(d, c, inner),
                            number(attribute(d, c, "data_member_location")),
                            number(attribute(d, c, "data_bit_offset")),
                            number(attribute(d, c, "bit_size")));
        }
        return text_format("%s %s{%s}%s", stem(tag), name, members,
                           number(attribute(d, index, "byte_size")));
    }
    if (!strcmp(tag, "member"))
        return under(d, index, seen);
    if (!strcmp(tag, "enumeration_type")) {
        char *values = text_dup("");
        for (int i = 0; i < std::ssize(e.children); i++) {
            const char *separator = ",";
            if (!i)
                separator = "";
            int c = e.children[i];
            values = text_format("%s%s%s=%s", values, separator,
                                 attribute(d, c, "name"),
                                 number(attribute(d, c, "const_value")));
        }
        return text_format("enum %s:%s{%s}", name, under(d, index, seen),
                           values);
    }
    return text_format("?%s", tag);
}

struct Signature {
    char *name = nullptr;
    char *text = nullptr;
};

int compare_signatures(const void *a, const void *b)
{
    return strcmp(static_cast<const Signature *>(a)->name,
                  static_cast<const Signature *>(b)->name);
}

char *signatures_text(const Dies &d)
{
    common::vector<Signature> found;
    common::vector<const char *> none;
    if (d.unit < 0)
        return text_dup("");
    const Entry &unit = d.entries[d.unit];
    for (int i = 0; i < std::ssize(unit.children); i++) {
        int s = unit.children[i];
        if (strcmp(d.entries[s].tag, "subprogram") ||
            !attribute(d, s, "low_pc"))
            continue;
        char *parameters = text_dup("");
        bool first = true;
        const Entry &subprogram = d.entries[s];
        for (int k = 0; k < std::ssize(subprogram.children); k++) {
            int c = subprogram.children[k];
            if (strcmp(d.entries[c].tag, "formal_parameter") &&
                strcmp(d.entries[c].tag, "unspecified_parameters"))
                continue;
            const char *separator = ", ";
            if (first)
                separator = "";
            first = false;
            const char *parameter_name = attribute(d, c, "name");
            if (!parameter_name)
                parameter_name = "";
            parameters = text_format("%s%s%s:%s", parameters, separator,
                                     parameter_name, render(d, c, none));
        }
        char *result = under(d, s, none);
        char *name = unquoted(attribute(d, s, "name"));
        char *text = text_format("(%s) -> %s", parameters, result);
        bool replaced = false;
        for (int k = 0; k < std::ssize(found); k++)
            if (!strcmp(found[k].name, name)) {
                found[k].text = text;
                replaced = true;
            }
        if (!replaced) {
            Signature &sig = found.emplace_back();
            sig.name = name;
            sig.text = text;
        }
    }
    if (!found.empty())
        qsort(found.data(), found.size(), sizeof(Signature),
              compare_signatures);
    char *text = text_dup("");
    for (int i = 0; i < std::ssize(found); i++)
        text = text_format("%s%s %s\n", text, found[i].name, found[i].text);
    return text;
}

int compare_lines(const void *a, const void *b)
{
    return strcmp(*static_cast<char *const *>(a),
                  *static_cast<char *const *>(b));
}

/* each inlined call as the chain from its function: callee:call line:column per level, one line each, sorted */
char *inline_text(const Dies &d)
{
    common::vector<char *> chains;
    /* depth-first from the unit; path: the inlined calls open */
    common::vector<int> path;
    struct Walker {
        const Dies *d;
        common::vector<char *> *chains;
        common::vector<int> *outer;
        static void walk(Walker *w, int entry)
        {
            const Entry &e = w->d->entries[entry];
            bool inlined = !strcmp(e.tag, "inlined_subroutine");
            if (inlined) {
                char *chain = text_dup("");
                w->outer->push_back(entry);
                for (int i = 0; i < std::ssize(*w->outer); i++) {
                    int x = (*w->outer)[i];
                    const char *origin = attribute(*w->d, x, "abstract_origin");
                    char *callee = text_dup("None");
                    if (origin) {
                        const char *quote = strchr(origin, '"');
                        if (quote) {
                            callee = text_dup(quote + 1);
                            char *end = strchr(callee, '"');
                            if (end)
                                *end = 0;
                        }
                    }
                    const char *line = attribute(*w->d, x, "call_line");
                    const char *column = attribute(*w->d, x, "call_column");
                    if (!line)
                        line = "None";
                    if (!column)
                        column = "None";
                    const char *separator = " > ";
                    if (!i)
                        separator = "";
                    chain = text_format("%s%s%s:%s:%s", chain, separator,
                                        callee, line, column);
                }
                w->outer->pop_back();
                w->chains->push_back(chain);
                w->outer->push_back(entry);
            }
            for (int i = 0; i < std::ssize(e.children); i++)
                walk(w, e.children[i]);
            if (inlined)
                w->outer->pop_back();
        }
    };
    Walker w = {.d = &d, .chains = &chains, .outer = &path};
    if (d.unit >= 0)
        Walker::walk(&w, d.unit);
    if (!chains.empty())
        qsort(chains.data(), chains.size(), sizeof(char *), compare_lines);
    char *text = text_dup("");
    for (int i = 0; i < std::ssize(chains); i++)
        text = text_format("%sinlined %s\n", text, chains[i]);
    return text;
}

/* "FAIL ..." lines: debug relocations against a function's symbol, and --verify */
char *failures_text(const char *object)
{
    char *text = text_dup("");
    char *verify = command_output(
        text_format("%s --verify '%s' 2>&1 || echo 'verify failed'",
                    dwarfdump_command, object));
    if (!verify || strstr(verify, "verify failed"))
        text = text_dup("FAIL llvm-dwarfdump --verify\n");
    char *symbols =
        command_output(text_format("%s -sW '%s'", readelf_command, object));
    common::vector<char *> functions;
    for (char *line = symbols; symbols && *line;) {
        char *end = strchr(line, '\n');
        if (end)
            *end = 0;
        std::array<char *, 9> field = {};
        int count = 0;
        char *rest = line;
        for (char *word = nullptr; count < 8 && (word = strsep(&rest, " \t"));)
            if (*word)
                field[static_cast<size_t>(count++)] = word;
        if (count >= 8 && !strcmp(field[3], "FUNC"))
            functions.push_back(text_dup(field[7]));
        if (!end)
            break;
        line = end + 1;
    }
    char *relocations =
        command_output(text_format("%s -rW '%s'", readelf_command, object));
    char *section = text_dup("");
    for (char *line = relocations; relocations && *line;) {
        char *end = strchr(line, '\n');
        if (end)
            *end = 0;
        if (!strncmp(line, "Relocation section '", 20)) {
            section = text_dup(line + 20);
            char *quote = strchr(section, '\'');
            if (quote)
                *quote = 0;
        } else if (!strncmp(section, ".rela.debug", 11)) {
            std::array<char *, 6> field = {};
            int count = 0;
            char *copy = text_dup(line);
            char *rest = copy;
            for (char *word = nullptr;
                 count < 5 && (word = strsep(&rest, " \t"));)
                if (*word)
                    field[static_cast<size_t>(count++)] = word;
            if (count >= 5)
                for (int i = 0; i < std::ssize(functions); i++)
                    if (!strcmp(functions[i], field[4]))
                        text = text_format("%sFAIL debug relocation in %s "
                                           "against function %s\n",
                                           text, section, field[4]);
        }
        if (!end)
            break;
        line = end + 1;
    }
    return text;
}

char *debug_info_render(const char *base, const char *)
{
    char *object = text_format("%s.obj", base);
    char *optimized = text_format("%s.alt.obj", base);
    char *text = failures_text(object);
    text = text_format("%s%s", text, signatures_text(dies_read(object)));
    if (file_exists(optimized))
        text = text_format("%s%s", text, inline_text(dies_read(optimized)));
    return text;
}

void collect_debug_info(const Host &h, const Options &o, Collected *out)
{
    dwarfdump_command = tool_path("llvm-dwarfdump");
    readelf_command = tool_path("llvm-readelf");
    if (!dwarfdump_command || !readelf_command)
        return;
    char *directory = text_format("%s/src/test/debug-info", h.source_root);
    common::vector<char *> names;
    for (const char *suffix : {".c", ".cpp"}) {
        char **found = nullptr;
        const int n = directory_names(directory, suffix, &found);
        for (int i = 0; i < n; i++)
            names.push_back(found[i]);
    }
    Collector collector;
    for (int i = 0; i < std::ssize(names); i++) {
        char *path = text_format("%s/%s", directory, names[i]);
        size_t length = 0;
        char *source = file_text(path, &length);
        bool inlines = source && strstr(source, "inline-frames");
        /* (the others in C++ are debug-info-cxx's) */
        if (names[i][strlen(names[i]) - 1] == 'p' && !inlines)
            continue;
        for (const char *target :
             {"x86_64-linux-gnu", "aarch64-linux-gnu",
              "wasm32-unknown-emscripten", "wasm64-unknown-emscripten"}) {
            Test &test = collector.test(text_format("%s %s", names[i], target))
                             .source(path)
                             .directory(directory);
            for (int level = 0; level < 1 + inlines; level++) {
                const bool rendered = level == static_cast<int>(inlines);
                const char *expect = "";
                if (rendered)
                    expect = text_format("%s/%s.%s.expect", directory, names[i],
                                         target);
                ProbeFormat format = ProbeFormat::Stderr;
                if (rendered)
                    format = ProbeFormat::Rendered;
                auto *render =
                    static_cast<char *(*)(const char *, const char *)>(nullptr);
                if (rendered)
                    render = debug_info_render;
                test.probe(
                    {.argv = {"v++", text_format("--target=%s", target),
                              "-nostdinc", "-isystem",
                              text_format("%s/freestanding", h.headers), "-g",
                              choose_text(level != 0, "-O2", "-O0"), "-w", "-c",
                              names[i], "-o",
                              choose_text(level != 0, "@ALT_OBJECT@",
                                          "@OBJECT@")},
                     .format = format,
                     .expectation = expect,
                     .render = render});
            }
        }
    }
    collector_cases("debug-info", collector, h, o, out);
}

Suite debug_info_suite = {.name = "debug-info",
                          .covers = "src/test/debug-info",
                          .about =
                              "what -g describes: function signatures and "
                              "types, inlined calls (needs llvm-dwarfdump)",
                          .collect = collect_debug_info,
                          .snapshot = true};
SuiteRegistration debug_info_registration(&debug_info_suite);

} // namespace

} // namespace vtest_suite
