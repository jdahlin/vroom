/*
 * assembly-checks.cpp: [ext:gnu_asm_statements] what clang checks of a whole asm
 * statement: the operands its template names, the inputs tied to outputs, the
 * clobbers against the operands' registers.  The rules of the strings are the
 * C front end's too (frontend/assembly-constraint.h).
 */
module;

#include <array>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "common/fail.h"

module cplusplus;

import :internal;
import :rules_statement;
import :model;
import :rules_expression;

extern "C++" {

namespace cplusplus::sema2
{

/* clang's message of a reference's fault */
static const char *fault_message(frontend::AssemblyFault fault)
{
    switch (fault) {
    case frontend::AssemblyFault::Unterminated:
        return "unterminated symbolic operand name in inline assembly string";
    case frontend::AssemblyFault::Empty:
        return "empty symbolic operand name in inline assembly string";
    case frontend::AssemblyFault::Escape:
    case frontend::AssemblyFault::None:
        break;
    }
    return "invalid % escape in inline assembly string";
}

/* the characters of `units`, null-terminated */
static void text_of(const Context &context, StringUnits units, OwnedBuffer &out)
{
    context.characters(units, out.get());
    common::buffer_append(out.get(), "", 1);
}

bool AssemblyChecks::has_embedded_null(const Context &context,
                                       StringUnits written)
{
    for (uint32_t i = 0; i < written.count; i++)
        if (!context.code_unit(written, i))
            return true;
    return false;
}

uint32_t AssemblyChecks::outputs() const
{
    uint32_t count = 0;
    for (AssemblyPart part : parts)
        count += part.kind == AssemblyPartKind::Output;
    return count;
}

uint32_t AssemblyChecks::numbered() const
{
    uint32_t count = 0;
    for (AssemblyPart part : parts)
        count += part.kind != AssemblyPartKind::Clobber;
    return count;
}

uint32_t AssemblyChecks::read_outputs() const
{
    uint32_t count = 0;
    for (AssemblyPart part : parts)
        count += part.kind == AssemblyPartKind::Output &&
                 part.constraint.count &&
                 context.code_unit(part.constraint, 0) == '+';
    return count;
}

AssemblyPart AssemblyChecks::numbered_part(uint32_t number) const
{
    for (AssemblyPart part : parts) {
        if (part.kind == AssemblyPartKind::Clobber)
            continue;
        if (!number--)
            return part;
    }
    VBUG("an asm operand of no such number");
}

Optional<uint32_t>
AssemblyChecks::named(const frontend::AssemblyReference &reference) const
{
    if (!reference.name) {
        if (reference.number < numbered() + read_outputs())
            return reference.number;
        return none_value;
    }
    uint32_t number = 0;
    for (AssemblyPart part : parts) {
        if (part.kind == AssemblyPartKind::Clobber)
            continue;
        if (!(part.name == Name(0))) {
            size_t length = 0;
            const char *name = context.spelling(part.name, &length);
            if (length == reference.length &&
                !memcmp(name, reference.name, length))
                return number;
        }
        number++;
    }
    return none_value;
}

const char *AssemblyChecks::fault() const
{
    if (!form.extended)
        return "";
    OwnedBuffer buffer;
    text_of(context, form.text, buffer);
    const char *text = buffer.data();
    frontend::AssemblyReference reference;
    while (frontend::assembly_reference_next(text, reference)) {
        if (reference.fault != frontend::AssemblyFault::None)
            return fault_message(reference.fault);
        if (named(reference))
            continue;
        if (reference.name)
            return "unknown symbolic operand name in inline assembly string";
        return "invalid operand number in inline asm string";
    }
    return "";
}

bool AssemblyChecks::prints(uint32_t number) const
{
    OwnedBuffer buffer;
    text_of(context, form.text, buffer);
    const char *text = buffer.data();
    frontend::AssemblyReference reference;
    while (frontend::assembly_reference_next(text, reference))
        if (auto found = named(reference); found && *found == number)
            return true;
    return false;
}

Checked AssemblyChecks::references(Location at)
{
    const char *message = fault();
    if (*message)
        return context.ill_formed(at, "ext:gnu_asm_statements", "{}", message);
    return done;
}

Optional<uint32_t> AssemblyChecks::tied_output(StringUnits constraint) const
{
    OwnedBuffer buffer;
    text_of(context, constraint, buffer);
    const char *c = buffer.data();
    if (strpbrk(c, "#Y"))
        return none_value; /* (a comment's or a name's digits) */
    c += strcspn(c, "[0123456789");
    if (!*c)
        return none_value;
    frontend::AssemblyReference reference;
    if (*c == '[') {
        reference.name = c + 1;
        reference.length = strcspn(c + 1, "]");
    }
    for (; *c >= '0' && *c <= '9' && reference.number < parts.size(); c++)
        reference.number =
            reference.number * 10 + static_cast<uint32_t>(*c - '0');
    auto output = named(reference);
    if (output && *output < outputs())
        return output;
    return none_value;
}

frontend::AssemblyTied AssemblyChecks::tied(uint32_t number) const
{
    Type type = numbered_part(number).operand->type();
    frontend::AssemblyTied made = {.printed = prints(number)};
    if (type.is_integral() || type.is_unscoped_enumeration() ||
        type.as_pointer())
        made.domain = frontend::AssemblyDomain::Integer;
    else if (type.is_floating_point())
        made.domain = frontend::AssemblyDomain::Floating;
    if (auto layout = context.layout(type))
        made.size = layout->size;
    return made;
}

Checked AssemblyChecks::tie(uint32_t input, uint32_t output)
{
    Expression given = *numbered_part(input).operand;
    AssemblyPart to = numbered_part(output);
    if (given.is_type_dependent() || to.operand->is_type_dependent() ||
        given.is_value_dependent())
        return done;
    /* (an input is a value, and no array) */
    if (!to.operand->type().as_array() && !given.type().as_array() &&
        given.type().unqualified() == to.operand->type().unqualified())
        return done;
    auto value = ConstantExpressionRules(context).evaluate(
        given, ConstantExpressionRules::Report::Nothing);
    const bool constant = value && *value;
    OwnedBuffer constraint;
    text_of(context, to.constraint, constraint);
    const frontend::AssemblyTie valid = frontend::assembly_tie(
        tied(input), tied(output),
        frontend::assembly_output_in_register(constraint.data()), constant);
    if (valid == frontend::AssemblyTie::Valid)
        return done;
    if (valid == frontend::AssemblyTie::Impossible)
        return context.ill_formed(to.operand->where(), "ext:gnu_asm_statements",
                                  "impossible constraint in asm: cannot store "
                                  "value into a register");
    return context.ill_formed(given.where(), "ext:gnu_asm_statements",
                              "unsupported inline asm: input with type '{}' "
                              "matching output with type '{}'",
                              given.type(), to.operand->type());
}

Checked AssemblyChecks::ties()
{
    /* (clang checks the template before them) */
    if (*fault())
        return done;
    const uint32_t first = outputs();
    uint32_t number = 0;
    for (AssemblyPart part : parts) {
        if (part.kind == AssemblyPartKind::Clobber || part.label)
            break;
        const uint32_t input = number++;
        if (input < first)
            continue;
        auto output = tied_output(part.constraint);
        if (!output)
            continue;
        for (uint32_t before = first; before < input; before++) {
            auto other = tied_output(numbered_part(before).constraint);
            if (other && *other == *output)
                return context.ill_formed(
                    part.operand->where(), "ext:gnu_asm_statements",
                    "more than one input constraint matches the same output "
                    "'{}'",
                    ModelInteger{.value = *output, .is_signed = false});
        }
        if (Checked checked = tie(input, *output); !checked)
            return checked;
    }
    return done;
}

bool AssemblyChecks::operand_register(const AssemblyPart &part,
                                      common::Buffer *name) const
{
    Expression operand = *part.operand;
    if (operand.kind() == ExpressionKind::LvalueToRvalue)
        operand = operand.operand();
    if (auto declared = operand.declaration())
        if (auto variable = declared->as_variable();
            variable &&
            variable->storage_duration() == StorageDuration::Automatic)
            if (auto label = variable->symbol_attributes().asm_label) {
                size_t length = 0;
                const char *spelled = context.spelling(*label, &length);
                common::buffer_append(name, spelled, length);
                common::buffer_append(name, "", 1);
                return true;
            }
    OwnedBuffer constraint;
    text_of(context, part.constraint, constraint);
    const char *letters = frontend::assembly_letter_register(
        context.is_x86_64(), constraint.data());
    if (!letters)
        return false;
    common::buffer_append(name, letters, strlen(letters) + 1);
    return true;
}

Checked AssemblyChecks::clobber(SyntaxElement string)
{
    const bool x64 = context.is_x86_64();
    const StringUnits units = context.string_literal_units(string);
    if (has_embedded_null(context, units))
        return context.ill_formed(string, "ext:gnu_asm_statements",
                                  "clobber contains an embedded null "
                                  "character");
    OwnedBuffer name;
    text_of(context, units, name);
    if (!strcmp(name.data(), "memory") || !strcmp(name.data(), "cc") ||
        !strcmp(name.data(), "unwind"))
        return done;
    if (!frontend::assembly_register_is_known(x64, name.data()))
        return context.ill_formed(string, "ext:gnu_asm_statements",
                                  "unknown register name '{}' in asm",
                                  name.data());
    std::array<char, 8> clobber_number{}, operand_number{};
    const char *spelled =
        frontend::assembly_register_spelling(x64, name.data(), clobber_number);
    for (AssemblyPart part : parts) {
        OwnedBuffer own;
        if (!part.operand || !operand_register(part, own.get()))
            continue;
        const char *operand = frontend::assembly_register_spelling(
            x64, own.data(), operand_number);
        if (frontend::assembly_same_register(x64, spelled, operand))
            return context.ill_formed(string, "ext:gnu_asm_statements",
                                      "asm-specifier for input or output "
                                      "variable conflicts with asm clobber "
                                      "list");
    }
    return done;
}

Checked AssemblyChecks::immediate(Context &context, Expression input,
                                  const char *constraint)
{
    const frontend::AssemblyImmediate wanted =
        frontend::assembly_immediate(context.is_x86_64(), constraint);
    Type type = input.type();
    /* [ext:microsoft_declspec]: the loader knows where an imported one is */
    Optional<Declaration> addressed;
    if (input.kind() == ExpressionKind::AddressOf ||
        (input.kind() == ExpressionKind::Conversion && type.as_pointer()))
        addressed = input.operand().declaration();
    if ((wanted.required || strcmp(constraint, "i") == 0) && addressed &&
        context.is_imported(*addressed))
        return context.ill_formed(input.where(), "ext:gnu_asm_statements",
                                  "invalid operand for inline asm constraint "
                                  "'{}'",
                                  constraint);
    if (!wanted.required || input.is_type_dependent() ||
        input.is_value_dependent() ||
        (!type.is_integral() && !type.is_unscoped_enumeration()))
        return done;
    auto value = ConstantExpressionRules(context).evaluate(
        input, ConstantExpressionRules::Report::Nothing);
    if (!value)
        return value.failure();
    if (!*value)
        return done;
    auto number =
        static_cast<common::Int128>(static_cast<int64_t>((*value)->low));
    uint32_t bits = 0;
    if (auto layout = context.layout(type))
        bits = static_cast<uint32_t>(layout->size * 8);
    if (bits > 64)
        number = static_cast<common::Int128>((*value)->bits());
    if (wanted.admits(number, bits))
        return done;
    return context.ill_formed(
        input.where(), "ext:gnu_asm_statements",
        "value '{}' out of range for constraint '{}'",
        ModelInteger{.value = (*value)->low, .is_signed = true}, constraint);
}

} // namespace cplusplus::sema2

} // extern "C++"
