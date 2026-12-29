/*
 * An instruction about to be written together with the ones just before it:
 * a value widened and narrowed again, a comparison with zero, a comparison
 * turned around, a result nobody reads.  The code is text (lowering.out), and
 * so is what is looked at.  The last lines are always this instruction's
 * operands: anything that branches or ends a block is a line of its own.
 */
module;

#include <array>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <string_view>

module codegen;

import :internal;
import :wasm_lowering;

extern "C++" {

namespace codegen::wasm
{

namespace
{
struct Inverse {
    std::string_view one;
    std::string_view other;
};

static constexpr std::array<Inverse, 5> inverses = {
    {{.one = "eq", .other = "ne"},
     {.one = "lt_s", .other = "ge_s"},
     {.one = "gt_s", .other = "le_s"},
     {.one = "lt_u", .other = "ge_u"},
     {.one = "gt_u", .other = "le_u"}}};
} // namespace

std::string_view last_line(const Lowering *lowering)
{
    const common::Buffer *out = lowering->out;

    if (!out->n)
        return {};
    size_t start = out->n - 1;
    while (start && out->p[start - 1] != '\n')
        start--;
    return {out->p + start, out->n - start};
}

/* `i64.const N`, the last line, made an i32's */
static bool constant_narrow(Lowering *lowering)
{
    constexpr std::string_view constant = "\ti64.const\t";
    const std::string_view last = last_line(lowering);

    if (!last.starts_with(constant))
        return false;
    /* (a number, not a symbol's address) */
    char *end = nullptr;
    const int64_t value = strtoll(last.data() + constant.size(), &end, 10);
    if (*end != '\n')
        return false;
    code_drop(lowering, last);
    integer_constant(lowering, 'i', value);
    return true;
}

/* `i64.load32_u`, `i64.load8_s` and the like, the last line, made an i32's */
static bool load_narrow(Lowering *lowering)
{
    constexpr std::string_view load = "\ti64.load", word = "\ti64.load32_u",
                               word_load = "\ti32.load";
    const std::string_view last = last_line(lowering);

    if (!last.starts_with(load) || last[load.size()] == '\t')
        return false;
    /* (written over the longer one) */
    char *start = lowering->out->p + (last.data() - lowering->out->p);
    if (last[load.size()] == '3') {
        const size_t less = word.size() - word_load.size();
        memmove(start + word_load.size(), start + word.size(),
                last.size() - word.size());
        code_shorten(lowering, less);
    }
    memcpy(start, word_load.data(), word_load.size());
    return true;
}

/* the comparison of integers that is the last line, turned around */
static bool comparison_invert(Lowering *lowering)
{
    const std::string_view last = last_line(lowering);
    constexpr size_t name = std::string_view("\ti32.").size();

    if (last.size() <= name || last[1] != 'i' || last[name - 1] != '.')
        return false;
    std::array<char, 16> text{};
    memcpy(text.data(), last.data() + 1, name - 1);
    const std::string_view operation(last.data() + name,
                                     last.size() - name - 1);
    for (const Inverse &pair : inverses) {
        std::string_view inverse;

        if (operation == pair.one)
            inverse = pair.other;
        else if (operation == pair.other)
            inverse = pair.one;
        else
            continue;
        memcpy(text.data() + name - 1, inverse.data(), inverse.size());
        code_drop(lowering, last);
        line(lowering, text.data());
        return true;
    }
    return false;
}

bool line_combine(Lowering *lowering, std::string_view text)
{
    const auto widened = [&]() {
        return code_drop(lowering, "\ti64.extend_i32_u\n") ||
               code_drop(lowering, "\ti64.extend_i32_s\n");
    };

    if (text == "i32.wrap_i64")
        return widened() || constant_narrow(lowering) || load_narrow(lowering);
    if (text == "i32.eq" && code_drop(lowering, "\ti32.const\t0\n")) {
        line(lowering, "i32.eqz");
        return true;
    }
    if (text == "i64.eq" && code_drop(lowering, "\ti64.const\t0\n")) {
        line(lowering, "i64.eqz");
        return true;
    }
    if (text == "i32.eqz")
        return comparison_invert(lowering);
    if (text == "i64.eqz" && (widened() || load_narrow(lowering))) {
        line(lowering, "i32.eqz");
        return true;
    }
    if (text == "drop") {
        while (widened() || code_drop(lowering, "\ti32.wrap_i64\n")) {
        }
        const std::string_view last = last_line(lowering);
        if (last.starts_with("\tlocal.get\t") ||
            last.starts_with("\ti32.const\t") ||
            last.starts_with("\ti64.const\t"))
            return code_drop(lowering, last);
    }
    return false;
}

void condition_shorten(Lowering *lowering)
{
    while (code_drop(lowering, "\ti32.const\t0\n\ti32.ne\n") ||
           code_drop(lowering, "\ti32.eqz\n\ti32.eqz\n")) {
    }
}
} // namespace codegen::wasm

} // extern "C++"
