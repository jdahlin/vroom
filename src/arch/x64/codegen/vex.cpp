/* In a function whose target has AVX, the compiler's own SSE instructions are
 * written in their VEX forms, as clang writes them: a legacy SSE instruction
 * keeps bits 128 and up of its destination, which after 256- or 512-bit code
 * costs a dependency on them (a loop mixing the two ran three times slower).
 * The rewrite is of the printed text; the user's inline asm is not touched. */
module;

#include <array>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

module codegen;

import :internal;
import :x64;

extern "C++" {

namespace codegen
{

static constexpr int X64VexSame = 0, /* the same operands */
    X64VexThree = 1,                 /* the destination also the first source */
    X64VexMerge = 2; /* THREE between registers (movss) or on a load (movlps) */

struct VexForm {
    const char *name;
    int form;
};
static const auto x64_vex_forms = std::to_array<VexForm>({
// NOLINTNEXTLINE(cppcoreguidelines-macro-usage): the list that is included has one for each row
#define VEX_SAME(n) {n, X64VexSame},
// NOLINTNEXTLINE(cppcoreguidelines-macro-usage): the list that is included has one for each row
#define VEX_THREE(n) {n, X64VexThree},
// NOLINTNEXTLINE(cppcoreguidelines-macro-usage): the list that is included has one for each row
#define VEX_MERGE(n) {n, X64VexMerge},
#include "arch/x64/vexforms.h"
#undef VEX_SAME
#undef VEX_THREE
#undef VEX_MERGE
});

/* the form of the instruction name[0, length), -1: it has none */
static int x64_vex_form(const char *name, size_t length)
{
    for (const auto &row : x64_vex_forms)
        if (strlen(row.name) == length && !memcmp(row.name, name, length))
            return row.form;
    return -1;
}

/* whether the VEX form of an instruction, given as `name` or `name $immediate,`, takes a first
   source apart from its destination */
bool x64_vex_three_operands(const char *text)
{
    return x64_vex_form(text, strcspn(text, " \t")) == X64VexThree;
}

/* one line [line, end) appended to b, rewritten when it is an SSE instruction
   on xmm registers */
static void x64_vex_line(common::Buffer *b, const char *line, const char *end)
{
    const char *name = line, *stop = end;

    while (name < end && (*name == '\t' || *name == ' '))
        name++;
    const char *operands = name;

    while (operands < end && *operands != '\t' && *operands != ' ')
        operands++;
    auto length = static_cast<size_t>(operands - name);
    const char *comment = static_cast<const char *>(
        memchr(operands, '#', static_cast<size_t>(end - operands)));

    if (comment)
        stop = comment;
    while (stop > operands && (stop[-1] == ' ' || stop[-1] == '\t'))
        stop--;
    /* the operands: an xmm register among them, the commas outside
       parentheses, where the last one begins */
    bool xmm = false, memory = false, immediate = false;
    const char *last = operands;
    unsigned count = 1;
    int depth = 0;

    for (const char *p = operands; p < stop; p++) {
        if (*p == '(')
            depth++, memory = true;
        else if (*p == ')')
            depth--;
        else if (*p == ',' && !depth)
            count++, last = p + 1;
        else if (*p == '$')
            immediate = true;
        else if (stop - p >= 4 && !memcmp(p, "%xmm", 4))
            xmm = true;
    }
    int form = -1;

    if (xmm && length)
        form = x64_vex_form(name, length);
    if (form < 0) {
        common::vtext_append(b, line, static_cast<size_t>(end - line));
        return;
    }
    while (last < stop && (*last == ' ' || *last == '\t'))
        last++;
    if (form == X64VexMerge) {
        /* between registers, or a load into half a register */
        bool registers =
            !memory &&
            memchr(operands, '%', static_cast<size_t>(stop - operands));
        bool load = memory && last < stop && *last == '%';
        bool half = name[3] == 'l' || name[3] == 'h';

        form = X64VexSame;
        if (count == 2 && ((registers && !half) || (load && half)))
            form = X64VexThree;
    }
    /* (two operands, or three with an immediate first) */
    if (form == X64VexThree && count != 2u + immediate) {
        common::vtext_append(b, line, static_cast<size_t>(end - line));
        return;
    }
    common::vtext_append(b, line, static_cast<size_t>(name - line));
    common::vtext_char_append(b, 'v');
    common::vtext_append(b, name, static_cast<size_t>(stop - name));
    if (form == X64VexThree) {
        common::vtext_string_append(b, ", ");
        common::vtext_append(b, last, static_cast<size_t>(stop - last));
    }
    common::vtext_append(b, stop, static_cast<size_t>(end - stop));
}

/* the assembly b holds from `from`, in VEX forms */
void x64_vex_rewrite(common::Buffer *b, size_t from)
{
    size_t length = b->n - from;

    if (!length)
        return;
    common::AutoFree copy = static_cast<char *>(malloc(length));

    if (!copy)
        common::out_of_memory();
    memcpy(copy, b->p + from, length);
    b->n = from;
    for (const char *p = copy, *end = copy + length; p < end;) {
        const char *line = static_cast<const char *>(
            memchr(p, '\n', static_cast<size_t>(end - p)));
        const char *next = end;

        if (line)
            next = line + 1;
        else
            line = end;
        x64_vex_line(b, p, line);
        common::vtext_append(b, line, static_cast<size_t>(next - line));
        p = next;
    }
}
} // namespace codegen

} // extern "C++"
