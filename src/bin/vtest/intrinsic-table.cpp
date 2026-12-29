/* The tables of the intrinsics: their reader, and the headers they make. */
#include "intrinsic-table.h"
#include "common/buffer.h"
#include "check.h"
#include <stdlib.h>
#include <string.h>

namespace vtest_suite
{

namespace
{

bool is_word(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           (c >= '0' && c <= '9') || c == '_';
}

/* "TYPE NAME" or "TYPE *NAME"; false: neither */
bool declaration_split(char *text, char **type, char **name)
{
    size_t at = strlen(text);
    while (at && is_word(text[at - 1]))
        at--;
    if (!at || !text[at])
        return false;
    *name = text_dup(text + at);
    while (at && text[at - 1] == ' ')
        at--;
    *type = text_format("%.*s", static_cast<int>(at), text);
    return at != 0;
}

/* the meaning with its operands in place: `__NAME` in a function; in a macro the argument, in parentheses
   and converted to the parameter's type */
void meaning_append(common::Buffer *out, const Intrinsic &intrinsic)
{
    const char *at = intrinsic.meaning;
    bool quoted = false;
    while (*at) {
        if (*at == '"')
            quoted = !quoted;
        size_t length = 0;
        while (is_word(at[length]))
            length++;
        if (!length || quoted) {
            buffer_format_append(out, "%c", *at++);
            continue;
        }
        const IntrinsicParameter *operand = nullptr;
        for (const IntrinsicParameter &parameter : intrinsic.parameters)
            if (strlen(parameter.name) == length &&
                !memcmp(parameter.name, at, length))
                operand = &parameter;
        if (!operand)
            buffer_format_append(out, "%.*s", static_cast<int>(length), at);
        else if (!intrinsic.macro())
            buffer_format_append(out, "__%s", operand->name);
        else if (operand->constant)
            buffer_format_append(out, "(%s)", operand->name);
        else
            buffer_format_append(out, "(%s)(%s)", operand->type, operand->name);
        at += length;
    }
}

void macro_append(common::Buffer *out, const Intrinsic &intrinsic)
{
    buffer_format_append(out, "#define %s(", intrinsic.name);
    const char *comma = "";
    for (const IntrinsicParameter &parameter : intrinsic.parameters) {
        buffer_format_append(out, "%s%s", comma, parameter.name);
        comma = ", ";
    }
    buffer_format_append(out, ") \\\n    ((%s)(", intrinsic.result);
    meaning_append(out, intrinsic);
    buffer_format_append(out, "))\n");
}

void function_append(common::Buffer *out, const Intrinsic &intrinsic)
{
    const bool pointer = strchr(intrinsic.result, '*') != nullptr;
    buffer_format_append(out, "__VCC_INTRINSIC %s%s%s(", intrinsic.result,
                         pointer ? "" : " ", intrinsic.name);
    if (intrinsic.parameters.empty())
        buffer_format_append(out, "void");
    const char *comma = "";
    for (const IntrinsicParameter &parameter : intrinsic.parameters) {
        const size_t length = strlen(parameter.type);
        const char *space = " ";
        if (parameter.type[length - 1] == '*')
            space = "";
        buffer_format_append(out, "%s%s%s__%s", comma, parameter.type, space,
                             parameter.name);
        comma = ", ";
    }
    buffer_format_append(out, ")\n");
    if (*intrinsic.meaning == '{') {
        meaning_append(out, intrinsic);
        buffer_format_append(out, "\n");
        return;
    }
    buffer_format_append(out, "{ ");
    if (strcmp(intrinsic.result, "void") != 0)
        buffer_format_append(out, "return (%s)(", intrinsic.result);
    meaning_append(out, intrinsic);
    if (strcmp(intrinsic.result, "void") != 0)
        buffer_format_append(out, ")");
    buffer_format_append(out, "; }\n");
}

/* what the functions of a target feature begin with */
void attributes_append(common::Buffer *out, const char *name,
                       const char *target)
{
    buffer_format_append(out,
                         "#define %s static __inline__ "
                         "__attribute__((__always_inline__, __nodebug__",
                         name);
    if (strcmp(target, "-") != 0)
        buffer_format_append(out, ", __target__(\"%s\")", target);
    buffer_format_append(out, "))\n");
}

} // namespace

const char *intrinsic_read(char *line, Intrinsic *out)
{
    if (*line == '[') {
        char *end = strstr(line, "] ");
        if (!end)
            return "a note without its end";
        *end = 0;
        out->note = line + 1;
        line = end + 2;
    }
    char *open = strchr(line, '(');
    char *close = strstr(line, ") = ");
    if (!open || !close || close < open)
        return "not `TYPE NAME(PARAMETERS) = MEANING`";
    *open = 0;
    *close = 0;
    out->meaning = close + 4;
    if (!declaration_split(line, &out->result, &out->name))
        return "no type or no name";
    char *rest = open + 1;
    while (rest && *rest) {
        char *one = strsep(&rest, ",");
        while (*one == ' ')
            one++;
        IntrinsicParameter parameter;
        if (!declaration_split(one, &parameter.type, &parameter.name))
            return "a parameter without type or name";
        parameter.scale = !strcmp(parameter.type, "scale");
        parameter.constant = parameter.scale;
        if (!strncmp(parameter.type, "imm", 3)) {
            parameter.constant = true;
            parameter.last = (1 << atoi(parameter.type + 3)) - 1;
        }
        if (*parameter.type == '[') {
            char *last = strchr(parameter.type, ':');
            if (!last)
                return "a constant that is not `[FIRST:LAST] NAME`";
            parameter.constant = true;
            parameter.first = atoi(parameter.type + 1);
            parameter.last = atoi(last + 1);
        }
        out->parameters.push_back(parameter);
    }
    if (out->macro() && *out->meaning == '{')
        return "a macro is an expression";
    return nullptr;
}

char *intrinsic_table_read(char *text, IntrinsicTable *table)
{
    int number = 0;
    IntrinsicHeader *header = nullptr;
    bool target = false; /* a row belongs to the last section */
    for (char *line = nullptr; (line = strsep(&text, "\n"));) {
        number++;
        if (!*line || *line == '#')
            continue;
        if (!strncmp(line, "@header ", 8)) {
            header = &table->headers.emplace_back();
            header->name = line + 8;
            header->about = strsep(&text, "\n");
            number++;
            target = false;
            continue;
        }
        if (!header)
            return text_format("line %d: outside a header", number);
        if (!strcmp(line, "@text")) {
            char *end = nullptr;
            if (text)
                end = strstr(text, "\n@end");
            if (!end)
                return text_format("line %d: @text without @end", number);
            *end = 0;
            header->sections.emplace_back().text = text;
            for (const char *c = text; *c; c++)
                number += *c == '\n';
            number += 2;
            text = end + 5;
            target = false;
            continue;
        }
        if (!strncmp(line, "@target ", 8)) {
            IntrinsicSection &section = header->sections.emplace_back();
            section.target = line + 8;
            section.first = static_cast<int>(table->intrinsics.size());
            target = true;
            continue;
        }
        if (!target)
            return text_format("line %d: a row without @target", number);
        const char *why = nullptr;
        if (table->arm)
            why = arm_pattern_read(line, &table->intrinsics);
        else
            why = intrinsic_read(line, &table->intrinsics.emplace_back());
        if (why)
            return text_format("line %d: %s", number, why);
        IntrinsicSection &section =
            header->sections[header->sections.size() - 1];
        section.count =
            static_cast<int>(table->intrinsics.size()) - section.first;
    }
    return nullptr;
}

char *intrinsic_header_text(const IntrinsicTable &table,
                            const IntrinsicHeader &header)
{
    common::Buffer owned = {};
    common::Buffer *out = &owned;
    buffer_format_append(out,
                         "/* %s.\n   Generated by vtest --gen intrinsics from "
                         "src/headers/%s-intrinsics.txt. */\n",
                         header.about, table.arm ? "arm" : "x86");
    char *guard = text_format("__VCC_%s", header.name);
    for (char *c = guard; *c; c++) {
        if (*c == '.')
            *c = '_';
        if (*c >= 'a' && *c <= 'z')
            *c = static_cast<char>(*c - 'a' + 'A');
    }
    buffer_format_append(out, "#ifndef %s\n#define %s\n", guard, guard);
    for (const IntrinsicSection &section : header.sections) {
        if (section.text) {
            buffer_format_append(out, "\n%s\n", section.text);
            continue;
        }
        buffer_string_append(out, "\n");
        attributes_append(out, "__VCC_INTRINSIC", section.target);
        if (table.arm)
            attributes_append(out, "__VCC_INTRINSIC_HALF", "+fp16");
        for (int i = 0; i < section.count; i++) {
            const Intrinsic &intrinsic = table.intrinsics[section.first + i];
            if (table.arm)
                arm_intrinsic_append(out, intrinsic);
            else if (intrinsic.macro())
                macro_append(out, intrinsic);
            else
                function_append(out, intrinsic);
        }
        buffer_format_append(out, "#undef __VCC_INTRINSIC\n");
        if (table.arm)
            buffer_format_append(out, "#undef __VCC_INTRINSIC_HALF\n");
    }
    buffer_format_append(out, "\n#endif\n");
    return text_format("%.*s", static_cast<int>(out->n), out->p);
}

} // namespace vtest_suite
