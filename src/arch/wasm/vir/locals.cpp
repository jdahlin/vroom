/*
 * The function's locals, numbered once its body is written: the ones that
 * nothing reads are none (their `local.set` a `drop`), and the others are in
 * runs of one type, which is one entry of the code section each, the most
 * read types and locals first, whose numbers are one byte.
 */
#include <algorithm>
#include <array>

#include "lowering-internal.h"

namespace codegen::wasm
{

namespace
{
constexpr uint32_t no_local = UINT32_MAX;

/* a local as it was numbered: how often it is read and named */
struct Usage {
    uint32_t reads = 0;
    uint32_t uses = 0;
    uint32_t number = no_local;
};

struct TypeUsage {
    char letter = 0;
    uint32_t uses = 0;
};
} // namespace

VPRIV void local_line_record(Lowering *lowering, const char *text,
                             uint64_t local)
{
    constexpr std::string_view prefix = "local.";
    const auto start = static_cast<uint32_t>(lowering->out->n);

    if (!std::string_view(text).starts_with(prefix))
        return;
    lowering->local_lines.push_back({.start = start,
                                     .local = static_cast<uint32_t>(local),
                                     .operation = text[prefix.size()]});
}

VPRIV void locals_number(Lowering *lowering)
{
    const uint32_t parameters = lowering->parameter_count;
    const uint32_t count = lowering->local_types.size();
    static thread_local common::vector<Usage> usage;
    static thread_local common::vector<uint32_t> order;
    std::array<TypeUsage, 8> types{};
    uint32_t type_count = 0;

    lowering->local_numbers.clear();
    for (uint32_t k = 0; k < parameters + count; k++)
        lowering->local_numbers.push_back(k);
    if (lowering->has_assembly) /* (its text names them) */
        return;
    usage.assign(count, {});
    order.clear();
    for (const LocalLine &line : lowering->local_lines) {
        if (line.local < parameters)
            continue;
        Usage &of = usage[line.local - parameters];
        of.uses++;
        of.reads += static_cast<uint32_t>(line.operation == 'g');
    }
    for (uint32_t k = 0; k < count; k++) {
        if (!usage[k].reads)
            continue;
        order.push_back(k);
        uint32_t t = 0;
        while (t < type_count && types[t].letter != lowering->local_types[k])
            t++;
        if (t == type_count)
            types[type_count++].letter = lowering->local_types[k];
        types[t].uses += usage[k].uses;
    }
    auto type_uses = [&](uint32_t k) {
        for (uint32_t t = 0; t < type_count; t++)
            if (types[t].letter == lowering->local_types[k])
                return types[t];
        return TypeUsage{};
    };
    std::sort(order.begin(), order.end(), [&](uint32_t a, uint32_t b) {
        const TypeUsage of_a = type_uses(a), of_b = type_uses(b);
        if (of_a.letter != of_b.letter) {
            if (of_a.uses != of_b.uses)
                return of_a.uses > of_b.uses;
            return of_a.letter < of_b.letter;
        }
        if (usage[a].uses != usage[b].uses)
            return usage[a].uses > usage[b].uses;
        return a < b;
    });
    for (uint32_t k = 0; k < count; k++)
        lowering->local_numbers[parameters + k] = no_local;
    static thread_local common::vector<char> letters;
    letters.clear();
    for (const uint32_t k : order) {
        lowering->local_numbers[parameters + k] = parameters + letters.size();
        letters.push_back(lowering->local_types[k]);
    }
    lowering->local_types.clear();
    for (const char letter : letters)
        lowering->local_types.push_back(letter);
}

VPRIV void body_append(const Lowering *lowering, common::Buffer *out)
{
    const common::Buffer *body = lowering->out;
    size_t from = 0;

    for (const LocalLine &line : lowering->local_lines) {
        const uint32_t number = lowering->local_numbers[line.local];
        if (number == line.local)
            continue;
        common::vtext_append(out, body->p + from, line.start - from);
        from = line.start;
        while (body->p[from++] != '\n') {
        }
        if (number != no_local) {
            const char *text = "\tlocal.get\t";
            if (line.operation == 's')
                text = "\tlocal.set\t";
            else if (line.operation == 't')
                text = "\tlocal.tee\t";
            common::vtext_string_append(out, text);
            common::vtext_unsigned_append(out, number);
            common::vtext_char_append(out, '\n');
        } else if (line.operation == 's') {
            /* (nor is the result widened) */
            constexpr std::string_view widened = "\ti64.extend_i32_u\n";
            if (std::string_view(out->p, out->n).ends_with(widened))
                out->n -= widened.size();
            common::vtext_string_append(out, "\tdrop\n");
        }
    }
    common::vtext_append(out, body->p + from, body->n - from);
}
} // namespace codegen::wasm
