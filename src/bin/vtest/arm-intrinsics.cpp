/*
 * arm64's intrinsics: the rows of a pattern of src/headers/arm-intrinsics.txt, and an intrinsic in C, which
 * for most of them is one instruction in an asm statement.
 */
#include "check.h"
#include "intrinsic-table.h"
#include <array>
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

/* an element type as the intrinsics' names write it: s8 ... p128 */
struct Element {
    char kind = 0;
    int bits = 0;
    bool half = false; /* `!`: with the half-precision extension */
};

/* one row of a pattern: `$t` is `element`, `$o` is `other` */
struct Row {
    Element element, other;
    char shape = '-'; /* d, q, 1: a scalar; -: the pattern does not use it */
};

const char *kind_name(char kind)
{
    switch (kind) {
    case 's':
        return "int";
    case 'u':
        return "uint";
    case 'p':
        return "poly";
    case 'f':
        return "float";
    default:
        return "bfloat";
    }
}

/* the letter of a register, or of a lane, of so many bits */
char size_letter(int bits)
{
    switch (bits) {
    case 8:
        return 'b';
    case 16:
        return 'h';
    case 32:
        return 's';
    case 64:
        return 'd';
    default:
        return 'q';
    }
}

/* the C name of a vector of `bytes`; 0: of the element */
void type_append(common::Buffer *out, const Element &element, int bytes)
{
    buffer_format_append(out, "%s%d", kind_name(element.kind), element.bits);
    if (bytes)
        buffer_format_append(out, "x%d", bytes * 8 / element.bits);
}

bool element_read(const char **at, Element *out)
{
    const char *c = *at;
    out->kind = *c++;
    if (out->kind == 'b' && *c == 'f')
        c++;
    if (!out->kind || !strchr("supfb", out->kind) || *c < '0' || *c > '9')
        return false;
    char *end = nullptr;
    out->bits = static_cast<int>(strtol(c, &end, 10));
    out->half = *end == '!';
    *at = end + out->half;
    return true;
}

/* "s8-s32,u8,f16!" up to a `<`, a `/` or the end */
bool elements_read(const char **at, common::vector<Element> *out)
{
    for (;;) {
        Element first;
        if (!element_read(at, &first))
            return false;
        Element last = first;
        if (**at == '-') {
            ++*at;
            if (!element_read(at, &last) || last.kind != first.kind)
                return false;
        }
        for (; first.bits <= last.bits; first.bits *= 2)
            if (first.kind != 'p' || first.bits != 32) /* (there is none) */
                out->push_back(first);
        if (**at != ',')
            return true;
        ++*at;
    }
}

int vector_bytes(char shape)
{
    if (shape == '1')
        return 0;
    return shape == 'q' ? 16 : 8;
}

/* a variable after its `$`; null: there is none so called */
const char *variable_append(common::Buffer *out, const char *at, const Row &row)
{
    Element element = row.element;
    const int own = vector_bytes(row.shape);
    const int lane = element.bits;
    if (!strncmp(at, "splat", 5)) {
        const int lanes = own * 8 / lane;
        buffer_string_append(out, "(");
        type_append(out, element, own);
        buffer_string_append(out, "_t){");
        for (int i = 0; i < lanes; i++)
            buffer_format_append(out, "%svalue", i ? ", " : "");
        buffer_string_append(out, "}");
        return at + 5;
    }
    if (!strncmp(at, "same", 4)) {
        for (int i = 0; i < own * 8 / lane; i++)
            buffer_format_append(out, "%slane", i ? ", " : "");
        return at + 4;
    }
    if (at[0] == 'l' && at[1] && strchr("dqv", at[1])) {
        int bytes = own;
        if (at[1] != 'v')
            bytes = vector_bytes(at[1]);
        buffer_format_append(out, "%d", bytes * 8 / lane - 1);
        return at + 2;
    }
    switch (*at) {
    case 'i':
        buffer_format_append(out, "%c", element.kind);
        return at + 1;
    case 'q':
        if (row.shape == 'q')
            buffer_string_append(out, "q");
        if (row.shape == '1')
            buffer_format_append(out, "%c", size_letter(lane));
        return at + 1;
    case 'y':
        buffer_format_append(out, "%db", own);
        return at + 1;
    case 'c':
        buffer_format_append(out, "%d", lane - 1);
        return at + 1;
    case 'h':
        buffer_format_append(out, "%d", lane / 2);
        return at + 1;
    case 'B':
        buffer_format_append(out, "%d", lane / 8);
        return at + 1;
    default:
        break;
    }
    if (*at == 'b' && !strchr("VDQ", at[1])) {
        buffer_format_append(out, "%d", lane);
        return at + 1;
    }
    for (;; at++) {
        if (*at == 'o')
            element = row.other;
        else if (*at == 'w')
            element.bits *= 2;
        else if (*at == 'n')
            element.bits /= 2;
        else if (*at == '4')
            element.bits /= 4;
        else if (*at == 'b')
            element = {.kind = 'b', .bits = 16};
        else if (*at == 'u' || *at == 's' || *at == 'f')
            element.kind = *at;
        else
            break;
    }
    int bytes = 0;
    switch (*at++) {
    case 't':
        buffer_format_append(out, "%c%s%d", element.kind,
                             element.kind == 'b' ? "f" : "", element.bits);
        return at;
    case 'l':
        buffer_format_append(out, "%c", size_letter(element.bits));
        return at;
    case 'e':
        break;
    case 'V':
        bytes = own;
        break;
    case 'D':
        bytes = 8;
        break;
    case 'Q':
        bytes = 16;
        break;
    default:
        /* `$o` alone is the other type's name */
        if (at[-2] != 'o')
            return nullptr;
        at--;
        buffer_format_append(out, "%c%s%d", element.kind,
                             element.kind == 'b' ? "f" : "", element.bits);
        return at;
    }
    type_append(out, element, bytes);
    if (*at >= '2' && *at <= '4')
        buffer_format_append(out, "x%c", *at++);
    buffer_string_append(out, "_t");
    return at;
}

const char *row_append(const char *pattern, const Row &row,
                       common::vector<Intrinsic> *out)
{
    common::Buffer text = {};
    for (const char *at = pattern; *at;) {
        if (*at != '$') {
            buffer_format_append(&text, "%c", *at++);
            continue;
        }
        at = variable_append(&text, at + 1, row);
        if (!at)
            return "an unknown variable";
    }
    Intrinsic &intrinsic = out->emplace_back();
    intrinsic.half = row.element.half;
    return intrinsic_read(text_format("%.*s", static_cast<int>(text.n), text.p),
                          &intrinsic);
}

/* an operand as the instruction writes it */
struct Operand {
    const IntrinsicParameter *parameter = nullptr; /* null: the result */
    ArmType type;
    int number = 0; /* its first in the asm statement */
};

/* the asm statement that is written */
struct Statement {
    const Intrinsic &intrinsic;
    const char *prefix = nullptr; /* of the parameters' names */
    ArmType result;
    common::vector<Operand> operands;
    const IntrinsicParameter *tied = nullptr; /* the result begins as it */
};

/* the operand called so, or null; `length` of `at` */
const Operand *operand_at(const Statement &s, const char *at, size_t length)
{
    if (length == 1 && *at == 'r' && s.result.kind)
        return &s.operands[0];
    for (const Operand &operand : s.operands)
        if (operand.parameter && strlen(operand.parameter->name) == length &&
            !memcmp(operand.parameter->name, at, length))
            return &operand;
    return nullptr;
}

size_t word_length(const char *at)
{
    size_t length = 0;
    while (is_word(at[length]))
        length++;
    return length;
}

/* the bytes a load or a store reaches: each vector of `type`, or one lane or element of each */
int memory_bytes(const char *meaning, const ArmType &type)
{
    const size_t mnemonic = word_length(meaning);
    const bool one = strstr(meaning, "}.") || meaning[mnemonic - 1] == 'r';
    return type.count * (one ? type.bits / 8 : type.bytes());
}

bool in_list(const char *meaning, const char *name)
{
    return strstr(meaning, text_format("{%s}", name)) ||
           strstr(meaning, text_format("{%s=", name)) ||
           strstr(meaning, text_format("=%s}", name));
}

/* the registers of a list are four in a row, so their variables name them */
constexpr std::array list_register{"v16", "v17", "v18", "v19"};

/* `%N`, with what follows the operand's name: an arrangement, a lane, or the width of a scalar */
const char *register_append(common::Buffer *out, const Operand &operand,
                            int number, const char *at, bool list)
{
    if (*at == '.' && is_word(at[1])) {
        const size_t length = word_length(at + 1);
        if (length > 1 || at[2] == '[') {
            buffer_format_append(out, "%%%d%.*s", number,
                                 static_cast<int>(length + 1), at);
            return at + 1 + length;
        }
        buffer_format_append(out, "%%%c%d", at[1], number);
        return at + 2;
    }
    /* (a vector of one lane is a scalar register, but in a list) */
    if (operand.type.lanes > 1 || (operand.type.lanes && list))
        buffer_format_append(out, "%%%d.%d%c", number, operand.type.lanes,
                             size_letter(operand.type.bits));
    else
        buffer_format_append(out, "%%%c%d", size_letter(operand.type.bits),
                             number);
    return at;
}

/* `NAME` or `r=NAME` in the instruction; returns what follows, past a tie and a list's lane letter */
const char *operand_append(common::Buffer *out, const Statement &s,
                           const char *at)
{
    const Operand &operand = *operand_at(s, at, word_length(at));
    at += word_length(at);
    if (*at == '=' || *at == '}') { /* the registers of a list, or a tie */
        const char *after = at;
        if (*after == '=')
            after += 1 + word_length(after + 1);
        if (*after == '}') {
            char lane = 0;
            if (after[1] == '.')
                lane = after[2];
            for (int i = 0; i < operand.type.count; i++) {
                if (i)
                    buffer_string_append(out, ", ");
                if (lane)
                    buffer_format_append(out, "%%%d.%c", operand.number + i,
                                         lane);
                else
                    register_append(out, operand, operand.number + i, "", true);
            }
            buffer_string_append(out, "}");
            return after + 1 + (lane ? 2 : 0);
        }
    }
    at = register_append(out, operand, operand.number, at, false);
    if (*at == '[') { /* a lane: a number, or a constant */
        const Operand *lane = operand_at(s, at + 1, word_length(at + 1));
        if (lane) {
            buffer_format_append(out, "[%%%d]", lane->number);
        }
        const char *end = strchr(at, ']') + 1;
        if (!lane)
            buffer_format_append(out, "%.*s", static_cast<int>(end - at), at);
        at = end;
    }
    if (*at == '=')
        at += 1 + word_length(at + 1);
    return at;
}

/* the instruction with its operands in place; a constant's factor goes to `factor` */
void instruction_append(common::Buffer *out, const Statement &s, int *factor)
{
    const char *at = s.intrinsic.meaning;
    const size_t mnemonic = word_length(at);
    buffer_format_append(out, "%.*s", static_cast<int>(mnemonic), at);
    at += mnemonic;
    while (*at) {
        const size_t length = word_length(at);
        const Operand *operand = nullptr;
        if (length)
            operand = operand_at(s, at, length);
        if (operand && at[-1] == '[' &&
            !operand->parameter->constant) { /* an address: with its brackets */
            out->n--;
            buffer_format_append(out, "%%%d", operand->number);
            at += length + 1;
        } else if (operand && operand->parameter &&
                   operand->parameter->constant) {
            buffer_format_append(out, "%%%d", operand->number);
            at += length;
            if (*at == '*') {
                *factor = atoi(at + 1);
                at += 1 + word_length(at + 1);
            }
        } else if (operand) {
            at = operand_append(out, s, at);
        } else if (length) {
            buffer_format_append(out, "%.*s", static_cast<int>(length), at);
            at += length;
        } else {
            buffer_format_append(out, "%c", *at++);
        }
    }
}

/* the element of a vector register numbered below 16: a multiplication by a lane of 16 bits */
const char *vector_constraint(const Statement &s, const char *name)
{
    if (!strstr(s.intrinsic.meaning, text_format("%s.h[", name)))
        return "w";
    for (const char *any : {"dup ", "ins ", "umov ", "smov ", "fcmla "})
        if (!strncmp(s.intrinsic.meaning, any, strlen(any)))
            return "w";
    return "x";
}

/* `, ` before each but the first */
void separate(common::Buffer *out, bool *first)
{
    if (!*first)
        buffer_string_append(out, ", ");
    *first = false;
}

void statement_append(common::Buffer *out, const Statement &s)
{
    const Intrinsic &intrinsic = s.intrinsic;
    const char *meaning = intrinsic.meaning;
    const Operand &result = s.operands[0];
    const bool list = s.result.kind && in_list(meaning, "r");
    const bool store = !s.result.kind;
    /* the variables: the result's, and those of a list's registers */
    if (list) {
        for (int i = 0; i < s.result.count; i++) {
            buffer_format_append(
                out, "register %.*sx%d_t __r%d __asm__(\"%s\")",
                static_cast<int>(strcspn(intrinsic.result, "x")),
                intrinsic.result, s.result.lanes, i,
                list_register[static_cast<size_t>(i)]);
            if (s.tied && s.result.count > 1)
                buffer_format_append(out, " = %s%s.val[%d]", s.prefix,
                                     s.tied->name, i);
            else if (s.tied)
                buffer_format_append(out, " = %s%s", s.prefix, s.tied->name);
            buffer_string_append(out, "; ");
        }
    } else if (!store) {
        buffer_format_append(out, "%s __ret", intrinsic.result);
        if (s.tied) {
            /* (an 8-byte vector goes into the low half) */
            const char *widen = "%s%s";
            if (arm_type_of(s.tied->type).bytes() < s.result.bytes())
                widen = "__VCC_LOW_HALF(%s%s)";
            buffer_format_append(out, " = (%s)", intrinsic.result);
            buffer_format_append(out, "%s",
                                 text_format(widen, s.prefix, s.tied->name));
        }
        buffer_string_append(out, "; ");
    }
    for (const Operand &operand : s.operands) {
        if (!operand.parameter || operand.type.count == 1 ||
            operand.parameter == s.tied)
            continue;
        for (int i = 0; i < operand.type.count; i++)
            buffer_format_append(
                out,
                "register %.*sx%d_t __l%d __asm__(\"%s\") = %s%s.val[%d]; ",
                static_cast<int>(strcspn(operand.parameter->type, "x")),
                operand.parameter->type, operand.type.lanes, i,
                list_register[static_cast<size_t>(i)], s.prefix,
                operand.parameter->name, i);
    }

    int factor = 1;
    buffer_string_append(out, "__asm__(\"");
    instruction_append(out, s, &factor);
    buffer_string_append(out, "\" : ");
    /* the outputs */
    bool first = true;
    for (int i = 0; i < s.result.count && !store; i++) {
        separate(out, &first);
        const char *constraint = "w";
        if (strstr(meaning, " r.w,") || strstr(meaning, " r.x,"))
            constraint = "r";
        buffer_format_append(out, "\"%c%s\"(%s", s.tied ? '+' : '=', constraint,
                             list ? "__r" : "__ret");
        if (list)
            buffer_format_append(out, "%d", i);
        buffer_string_append(out, ")");
    }
    if (store)
        buffer_format_append(out, "\"=Q\"(*(__vcc_memory%d *)%s%s)",
                             memory_bytes(meaning, s.operands[1].type),
                             s.prefix, intrinsic.parameters[0].name);
    /* the inputs */
    first = true;
    for (const Operand &operand : s.operands) {
        const IntrinsicParameter *parameter = operand.parameter;
        if (!parameter || parameter == s.tied ||
            (store && parameter == &intrinsic.parameters[0]))
            continue;
        if (first)
            buffer_string_append(out, " : ");
        const char *name = parameter->name;
        if (parameter->constant) {
            separate(out, &first);
            if (factor != 1)
                buffer_format_append(out, "\"i\"((%s) * %d)", name, factor);
            else
                buffer_format_append(out, "\"i\"(%s)", name);
        } else if (strchr(parameter->type, '*')) {
            separate(out, &first);
            buffer_format_append(out, "\"Q\"(*(const __vcc_memory%d *)%s%s)",
                                 memory_bytes(meaning, result.type), s.prefix,
                                 name);
        } else if (operand.type.count > 1) {
            for (int i = 0; i < operand.type.count; i++) {
                separate(out, &first);
                buffer_format_append(out, "\"w\"(__l%d)", i);
            }
        } else {
            const char *constraint = vector_constraint(s, name);
            for (const char *general : {"w", "x"})
                if (strstr(meaning, text_format(" %s.%s", name, general)))
                    constraint = "r";
            separate(out, &first);
            buffer_format_append(out, "\"%s\"(%s%s)", constraint, s.prefix,
                                 name);
        }
    }
    buffer_string_append(out, "); ");
    if (list && s.result.count > 1) {
        buffer_format_append(out, "%s __ret; ", intrinsic.result);
        for (int i = 0; i < s.result.count; i++)
            buffer_format_append(out, "__ret.val[%d] = __r%d; ", i, i);
    }
}

/* the operands' numbers: the outputs come first, a tied parameter has none of its own */
Statement statement_of(const Intrinsic &intrinsic, const char *prefix)
{
    Statement s = {.intrinsic = intrinsic,
                   .prefix = prefix,
                   .result = arm_type_of(intrinsic.result),
                   .operands = {}};
    const char *tie = strstr(intrinsic.meaning, "=");
    int number = 0;
    if (s.result.kind) {
        s.operands.push_back({.type = s.result});
        number = s.result.count;
    }
    for (const IntrinsicParameter &parameter : intrinsic.parameters) {
        Operand &operand = s.operands.emplace_back();
        operand.parameter = &parameter;
        if (!parameter.constant && !strchr(parameter.type, '*'))
            operand.type = arm_type_of(parameter.type);
        if (tie && word_length(tie + 1) == strlen(parameter.name) &&
            !strncmp(tie + 1, parameter.name, strlen(parameter.name))) {
            s.tied = &parameter;
            continue;
        }
        operand.number = number;
        number += operand.type.count;
    }
    return s;
}

/* an expression or a body in C, its parameters with their prefix */
void c_append(common::Buffer *out, const Intrinsic &intrinsic,
              const char *prefix)
{
    for (const char *at = intrinsic.meaning; *at;) {
        const size_t length = word_length(at);
        if (!length) {
            buffer_format_append(out, "%c", *at++);
            continue;
        }
        const bool member = at != intrinsic.meaning && at[-1] == '.';
        for (const IntrinsicParameter &parameter : intrinsic.parameters)
            if (!member && !parameter.constant &&
                strlen(parameter.name) == length &&
                !memcmp(parameter.name, at, length))
                buffer_string_append(out, prefix);
        buffer_format_append(out, "%.*s", static_cast<int>(length), at);
        at += length;
    }
}

} // namespace

ArmType arm_type_of(const char *name)
{
    ArmType type;
    if (!strcmp(name, "double"))
        return {.kind = 'f', .bits = 64};
    if (!strcmp(name, "float"))
        return {.kind = 'f', .bits = 32};
    for (const char kind : {'b', 's', 'u', 'p', 'f'}) {
        const size_t length = strlen(kind_name(kind));
        if (strncmp(name, kind_name(kind), length) != 0)
            continue;
        type.kind = kind;
        char *end = nullptr;
        type.bits = static_cast<int>(strtol(name + length, &end, 10));
        if (*end == 'x')
            type.lanes = static_cast<int>(strtol(end + 1, &end, 10));
        if (*end == 'x')
            type.count = static_cast<int>(strtol(end + 1, &end, 10));
        break;
    }
    return type;
}

const char *arm_pattern_read(char *line, common::vector<Intrinsic> *out)
{
    char *note = nullptr;
    if (*line == '[') {
        note = line + 1;
        line = strstr(line, "] ");
        if (!line)
            return "a note without its end";
        *line = 0;
        line += 2;
    }
    const size_t before = out->size();
    char *pattern = strstr(line, ": ");
    if (!pattern || strchr(line, '(') < pattern) {
        if (const char *why = intrinsic_read(line, &out->emplace_back()))
            return why;
    } else {
        *pattern = 0;
        pattern += 2;
        for (const char *at = line; *at;) {
            common::vector<Element> elements, others;
            if (!elements_read(&at, &elements))
                return "not a list of types";
            if (*at == '<' && !elements_read(&++at, &others))
                return "not a list of types after `<`";
            if (*at++ != '/')
                return "types without their shapes";
            for (; *at && *at != ' '; at++)
                for (const Element &element : elements) {
                    const Row row = {.element = element, .shape = *at};
                    if (others.empty())
                        if (const char *why = row_append(pattern, row, out))
                            return why;
                    for (const Element &other : others) {
                        Row pair = row;
                        pair.other = other;
                        if (other.kind == element.kind &&
                            other.bits == element.bits)
                            continue;
                        if (const char *why = row_append(pattern, pair, out))
                            return why;
                    }
                }
            while (*at == ' ')
                at++;
        }
    }
    for (size_t i = before; i < out->size(); i++)
        (*out)[i].note = note;
    return nullptr;
}

void arm_intrinsic_append(common::Buffer *out, const Intrinsic &intrinsic)
{
    const bool in_c = strchr("({", *intrinsic.meaning) != nullptr;
    const bool macro = intrinsic.macro();
    /* an argument may be another of these macros, or a variable of the program: one prefix for the
       instructions, and one for the expressions that use them */
    const char *prefix = "__";
    if (macro)
        prefix = in_c ? "__w_" : "__v_";
    if (macro)
        buffer_format_append(out, "#define %s(", intrinsic.name);
    else
        buffer_format_append(out, "__VCC_INTRINSIC%s %s %s(",
                             intrinsic.half ? "_HALF" : "", intrinsic.result,
                             intrinsic.name);
    if (intrinsic.parameters.empty())
        buffer_string_append(out, "void");
    bool first = true;
    for (const IntrinsicParameter &parameter : intrinsic.parameters) {
        separate(out, &first);
        if (macro) {
            buffer_string_append(out, parameter.name);
            continue;
        }
        const char *space = " ";
        if (parameter.type[strlen(parameter.type) - 1] == '*')
            space = "";
        buffer_format_append(out, "%s%s__%s", parameter.type, space,
                             parameter.name);
    }
    buffer_string_append(out, ")");
    if (*intrinsic.meaning == '{') {
        buffer_string_append(out, " ");
        c_append(out, intrinsic, prefix);
        buffer_string_append(out, "\n");
        return;
    }
    if (macro) {
        buffer_string_append(out, " __extension__ ({ ");
        for (const IntrinsicParameter &parameter : intrinsic.parameters)
            if (!parameter.constant)
                buffer_format_append(out, "%s %s%s = (%s); ", parameter.type,
                                     prefix, parameter.name, parameter.name);
        /* (the assembler looks at an instruction's) */
        for (const IntrinsicParameter &parameter : intrinsic.parameters)
            if (parameter.constant && in_c)
                buffer_format_append(
                    out,
                    "_Static_assert((%s) >= %d && (%s) <= %d, \"%s must be %d "
                    "to %d\"); ",
                    parameter.name, parameter.first, parameter.name,
                    parameter.last, parameter.name, parameter.first,
                    parameter.last);
    } else {
        buffer_string_append(out, " { ");
    }
    const bool value = strcmp(intrinsic.result, "void") != 0;
    const char *give = macro ? "" : "return ";
    if (in_c) {
        buffer_format_append(out, "%s", value ? give : "");
        if (value)
            buffer_format_append(out, "(%s)", intrinsic.result);
        c_append(out, intrinsic, prefix);
        buffer_string_append(out, "; ");
    } else {
        const Statement s = statement_of(intrinsic, prefix);
        statement_append(out, s);
        if (value && s.result.count == 1 && in_list(intrinsic.meaning, "r"))
            buffer_format_append(out, "%s__r0; ", give);
        else if (value)
            buffer_format_append(out, "%s__ret; ", give);
    }
    buffer_string_append(out, macro ? "})\n" : "}\n");
}

} // namespace vtest_suite
