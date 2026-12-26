/*
 * assembly-statement.cpp: [ext:gnu_asm_statements] (GCC manual 6.47, Using Assembly
 * Language with C) an asm statement, whose operands the template names.
 * Whether an operand suits its constraint is the lowering's to say.
 */
#include "../../context/statement-nodes.h"
#include "assembly-checks.h"
#include "statements.h"
#include "../../model/class.h"
#include "../expression/expressions.h"
#include "../initialization/initialization.h"
#include "frontend/assembly-constraint.h"
#include "frontend/cplusplus/owned.h"

#include <string.h>

namespace cplusplus::sema2
{

/* whether `constraint` lets the operand be in memory alone: then it is the
   lvalue itself, not its value ([impl.clang]) */
static bool memory_alone(const Context &context, StringUnits constraint)
{
    bool memory = false;
    for (uint32_t i = 0; i < constraint.count; i++) {
        switch (static_cast<char>(context.code_unit(constraint, i))) {
        /* arm64's memory for a pair, "Ump" and "Umq" */
        case 'U':
            return i + 1 < constraint.count &&
                   static_cast<char>(context.code_unit(constraint, i + 1)) ==
                       'm';
        case '#':
            /* (a comment, up to the next alternative) */
            while (i + 1 < constraint.count &&
                   context.code_unit(constraint, i + 1) != ',')
                i++;
            break;
        /* (modifiers) */
        case '?':
        case '!':
        case '*':
        case '=':
        case '+':
        case '&':
        case '%':
        case ',':
        case 'p':
            break;
        case 'm':
        case 'o':
        case 'V':
        case 'Q':
            memory = true;
            break;
        default:
            return false;
        }
    }
    return memory;
}

/* whether an object of `type` is const, or has a const member */
static bool is_read_only(Type type)
{
    if (type.is_const())
        return true;
    /* (clang looks into a member that is a class, not an array of them) */
    auto class_ = type.as_class();
    if (!class_)
        return false;
    bool found = false;
    for (Declaration d : class_->members())
        if (auto member = d.as_data_member())
            found = found || is_read_only(member->type());
    return found;
}

Analysed<Statement> StatementRules::assembly_statement(GnuAsmStatement written)
{
    ScratchFrame<syntax::AssemblyItem> items(context.scratch);
    syntax::AssemblyWords words = syntax::assembly_words(written, &items);
    AssemblyForm form{.text = context.string_literal_units(words.text),
                      .volatile_ = words.volatile_,
                      .inline_ = words.inline_,
                      .extended = words.extended};
    ScratchFrame<AssemblyPart> parts(context.scratch);
    /* (each operand's errors are its own) */
    Failures failed;
    for (syntax::AssemblyItem item : items) {
        AssemblyPart part;
        if (item.string)
            part.constraint = context.string_literal_units(item.string);
        if (item.expression &&
            AssemblyChecks::has_embedded_null(context, part.constraint)) {
            const char *side = "input";
            if (item.section == 1)
                side = "output";
            failed.add(context.ill_formed(
                item.string, "ext:gnu_asm_statements",
                "{} constraint contains an embedded null character", side));
            continue;
        }
        if (item.name)
            part.name = context.name(item.name);
        switch (item.section) {
        case 1:
            part.kind = AssemblyPartKind::Output;
            break;
        case 2:
            part.kind = AssemblyPartKind::Input;
            break;
        case 3:
            part.kind = AssemblyPartKind::Clobber;
            break;
        default:
            part.kind = AssemblyPartKind::Label;
            /* (clang: a label's name is one of the operands' too) */
            for (AssemblyPart other : parts)
                if (other.name == part.name) {
                    failed.add(context.ill_formed(
                        item.name, "ext:gnu_asm_statements",
                        "duplicate use of asm operand name \"{}\"", part.name));
                    break;
                }
            part.label =
                label_named(part.name, context.location(item.name), false);
            break;
        }
        if (item.expression) {
            auto operand = ExpressionRules(context).expression(item.expression);
            if (!operand) {
                failed.add(operand.failure());
                continue;
            }
            part.operand = *operand;
        }
        parts.append(part);
    }
    auto made = assembly(context.location(written), form, parts);
    failed.add(made);
    if (!failed) {
        AssemblyChecks checks(context, form, parts);
        for (syntax::AssemblyItem item : items)
            if (item.section == 3)
                if (Checked checked = checks.clobber(item.string); !checked) {
                    failed.add(checked.failure());
                    break; /* (clang: one per statement) */
                }
        if (Checked checked = checks.references(context.location(words.text));
            !checked)
            failed.add(checked.failure());
    }
    if (failed)
        return failed.failed();
    return made;
}

/* whether each number and each "[name]" in an input's `constraint` is an
   output's before it in `parts`, one that is not read too ("+") */
static bool matching_is_valid(const Context &context, const char *constraint,
                              const ScratchFrame<AssemblyPart> &parts)
{
    for (const char *c = constraint; *c; c++) {
        if (*c == '#') {
            c += strcspn(c, ",") - 1;
            continue;
        }
        if (c[0] == 'Y' && c[1] == '2') { /* (x86-64's "Y2") */
            c++;
            continue;
        }
        const bool numbered = *c >= '0' && *c <= '9';
        if (!numbered && *c != '[')
            continue;
        size_t length = strcspn(c, "]") - 1;
        uint32_t wanted = 0;
        if (numbered) {
            length = strspn(c, "0123456789");
            for (size_t i = 0; i < length && wanted < parts.size(); i++)
                wanted = wanted * 10 + static_cast<uint32_t>(c[i] - '0');
        }
        bool found = false;
        uint32_t number = 0;
        for (AssemblyPart part : parts) {
            if (part.kind != AssemblyPartKind::Output)
                continue;
            bool named = numbered && number == wanted;
            if (!numbered && !(part.name == Name(0))) {
                size_t spelled = 0;
                const char *name = context.spelling(part.name, &spelled);
                named = spelled == length && !memcmp(name, c + 1, length);
            }
            if (named && part.constraint.count)
                found = static_cast<char>(
                            context.code_unit(part.constraint, 0)) != '+';
            number++;
        }
        if (!found)
            return false;
        c += length;
        if (numbered)
            c--;
    }
    return true;
}

/* an output is a modifiable lvalue; an input a prvalue, or, in memory, an
   lvalue; a class's is an lvalue, whose bytes the lowering reads */
Analysed<Expression>
StatementRules::assembly_operand(const AssemblyPart &part,
                                 const ScratchFrame<AssemblyPart> &before)
{
    Expression operand = *part.operand;
    if (operand.is_type_dependent())
        return operand;
    Location at = operand.where();
    Type type = operand.type();
    OwnedBuffer constraint;
    context.characters(part.constraint, constraint.get());
    common::buffer_append(constraint.get(), "", 1);
    if (operand.kind() == ExpressionKind::Indirection &&
        !type.as_function_type() && !type.as_array() && !type.is_complete() &&
        (part.kind == AssemblyPartKind::Output || !type.is_void()))
        return context.ill_formed(at, "ext:gnu_asm_statements",
                                  "dereference of pointer to incomplete type "
                                  "'{}'",
                                  type);
    /* [class.bit]/3: a bit-field has no address */
    bool bit_field = operand.is_lvalue() && designated_bit_field(operand);
    const bool known = frontend::assembly_constraint_is_valid(
        context.is_x86_64(), constraint.data(),
        part.kind == AssemblyPartKind::Output);
    if (part.kind == AssemblyPartKind::Output) {
        if (!known) {
            return context.ill_formed(at, "ext:gnu_asm_statements",
                                      "invalid output constraint '{}' in asm",
                                      constraint.data());
        }
        if (!operand.is_lvalue() || type.as_function_type() ||
            is_read_only(type))
            return context.ill_formed(at, "ext:gnu_asm_statements",
                                      "invalid lvalue in asm output");
        if (bit_field && strpbrk(constraint.data(), "mogVQX"))
            return context.ill_formed(at, "ext:gnu_asm_statements",
                                      "reference to a bit-field in asm "
                                      "output with a memory constraint "
                                      "'{}'",
                                      constraint.data());
        return operand;
    }
    if (!known || !matching_is_valid(context, constraint.data(), before)) {
        return context.ill_formed(at, "ext:gnu_asm_statements",
                                  "invalid input constraint '{}' in asm",
                                  constraint.data());
    }
    if (bit_field && strpbrk(constraint.data(), "mogVQX"))
        return context.ill_formed(at, "ext:gnu_asm_statements",
                                  "reference to a bit-field in asm input "
                                  "with a memory constraint '{}'",
                                  constraint.data());
    if (memory_alone(context, part.constraint)) {
        if (operand.is_prvalue()) {
            return context.ill_formed(
                at, "ext:gnu_asm_statements",
                "invalid lvalue in asm input for constraint '{}'",
                constraint.data());
        }
        return operand;
    }
    if (type.is_void()) {
        return context.ill_formed(at, "ext:gnu_asm_statements",
                                  "invalid type '{}' in asm input for "
                                  "constraint '{}'",
                                  type, constraint.data());
    }
    if (type.as_class())
        return operand;
    auto value = InitializationRules(context).pointer_value(operand);
    if (value)
        if (Checked checked =
                AssemblyChecks::immediate(context, *value, constraint.data());
            !checked)
            return checked.failure();
    return value;
}

Analysed<Statement>
StatementRules::assembly(Location at, const AssemblyForm &form,
                         const ScratchFrame<AssemblyPart> &written)
{
    ScratchFrame<AssemblyPart> parts(context.scratch);
    Failures failed;
    for (AssemblyPart part : written) {
        /* asm goto: a jump from here to each of its labels
           ([stmt.dcl]/3) */
        if (part.label)
            context.pending_jumps.append({.at = at,
                                          .from = context.scope(),
                                          .before = context.next_declaration(),
                                          .to = *part.label,
                                          .assembly = true});
        if (part.operand) {
            /* (a list of a few, each compared with those before it) */
            for (AssemblyPart other : parts)
                if (!(part.name == Name(0)) && other.name == part.name) {
                    failed.add(context.ill_formed(
                        part.operand->where(), "ext:gnu_asm_statements",
                        "duplicate use of asm operand name \"{}\"", part.name));
                    context.note(other.operand->where(),
                                 "asm operand name \"{}\" first referenced "
                                 "here",
                                 part.name);
                    break;
                }
            auto operand = assembly_operand(part, parts);
            if (!operand) {
                failed.add(operand.failure());
                /* (the inputs count it) */
                parts.append(part);
                continue;
            }
            part.operand = *operand;
        }
        parts.append(part);
    }
    if (failed)
        return failed.failed();
    if (Checked checked = AssemblyChecks(context, form, parts).ties(); !checked)
        return checked.failure();
    return new (context) AssemblyNode(at, context.make_assembly(form, parts));
}

} // namespace cplusplus::sema2
