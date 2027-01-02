/*
 * inline-assembly.cpp: [ext:gnu_asm_statements] (GCC manual 6.47) a statement's operands as the library's inline
 * assembly has them (codegen/assembly-code.h), which says where each is.
 */
module;

#include <array>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

module cplusplus;

import :internal;
import :lower;

extern "C++" {

namespace cplusplus::sema
{

using codegen::gen::AssemblyCode;
using codegen::gen::AssemblyOperand;
using codegen::gen::FunctionBuilder;
using codegen::gen::Place;
using codegen::gen::Scalar;
using codegen::gen::Value;
using codegen::gen::WideKind;

AssemblyLowering::AssemblyLowering(Lowering &lowering, FunctionBuilder &b,
                                   Statement written)
    : lowering(lowering), b(b), at(written.where()),
      assembly(written.assembly())
{
    lowering.debug.reported_at(at, b);
}

/* false, for the caller to return */
bool AssemblyLowering::refuse(const char *what)
{
    lowering.refuse(at, "ext:gnu_asm_statements", what);
    return false;
}

static Scalar integer_of_size(uint64_t size)
{
    switch (size) {
    case 1:
        return Scalar::U8;
    case 2:
        return Scalar::U16;
    case 4:
        return Scalar::U32;
    default:
        return Scalar::I64;
    }
}

/* appends the register `written` names, as the target spells it */
void AssemblyLowering::keep_register(const char *written, size_t length)
{
    OwnedBuffer name;
    common::buffer_append(name.get(), written, length);
    common::buffer_append(name.get(), "", 1);
    std::array<char, 8> numbered{};
    const char *spelled = frontend::assembly_register_spelling(
        lowering.back_end.target() == vir::Target::X8664linux, name.data(),
        numbered);
    common::buffer_append(pool.get(), spelled, strlen(spelled));
}

/* [ext:gnu_asm_labels]: ... the register of the local variable that e names, if it has one */
void AssemblyLowering::keep_variable_register(Expression e)
{
    if (e.kind() == ExpressionKind::LvalueToRvalue)
        e = e.operand();
    auto declared = e.declaration();
    if (!declared)
        return;
    auto variable = declared->as_variable();
    if (!variable || variable->storage_duration() != StorageDuration::Automatic)
        return;
    auto label = variable->symbol_attributes().asm_label;
    if (!label)
        return;
    size_t length = 0;
    const char *written = lowering.context.spelling(*label, &length);
    keep_register(written, length);
}

/* the statement as the code generator prints it, its number, and as the library reads it */
uint32_t AssemblyLowering::record()
{
    const Context &context = lowering.context;
    /* the strings in one buffer, which grows, a 0 behind each: they are looked at once all are in */
    OwnedArray<size_t> starts;
    AssemblyForm form = assembly.form();
    const auto keep = [&] { common::buffer_append(pool.get(), "", 1); };
    context.characters(form.text, pool.get());
    keep();
    for (AssemblyPart part : assembly.parts()) {
        starts.append(pool.size());
        if (part.operand && !(part.name == Name(0))) {
            size_t length = 0;
            const char *name = context.spelling(part.name, &length);
            common::buffer_append(pool.get(), name, length);
        }
        keep();
        starts.append(pool.size());
        context.characters(part.constraint, pool.get());
        keep();
        starts.append(pool.size());
        if (part.operand) {
            keep_variable_register(*part.operand);
        } else if (part.kind == AssemblyPartKind::Clobber) {
            OwnedBuffer name;
            context.characters(part.constraint, name.get());
            keep_register(name.data(), name.size());
        }
        keep();
    }
    const auto text_at = [&](size_t start) {
        return CheckedSpan<const char>(pool.data() + start,
                                       strlen(pool.data() + start));
    };
    BackEnd::AssemblyText text{.text = text_at(0),
                               .volatile_ = form.volatile_,
                               .inline_ = form.inline_,
                               .extended = form.extended};
    OwnedArray<BackEnd::AssemblyOperand> written_operands;
    OwnedArray<CheckedSpan<const char>> written_clobbers;
    OwnedArray<uint32_t> labels;
    uint32_t next = 0;
    for (AssemblyPart part : assembly.parts()) {
        const auto name = text_at(starts[next]);
        const auto constraint = text_at(starts[next + 1]);
        const char *reg = pool.data() + starts[next + 2];
        next += 3;
        switch (part.kind) {
        case AssemblyPartKind::Label:
            labels.append(lowering.label_number(*part.label));
            break;
        case AssemblyPartKind::Clobber:
            written_clobbers.append(constraint);
            clobbers.append(reg);
            break;
        case AssemblyPartKind::Output:
            text.outputs++;
            [[fallthrough]];
        case AssemblyPartKind::Input: {
            BackEnd::AssemblyOperand made{.name = name,
                                          .constraint = constraint};
            Type type = part.operand->type();
            if (type.as_vector())
                made.vector = true;
            else if (auto scalar = lowering.scalar_of(type))
                made.scalar = *scalar;
            else if (auto layout = context.layout(type))
                made.scalar = integer_of_size(layout->size);
            written_operands.append(made);
            expressions.append(*part.operand);
            AssemblyOperand described{.constraint = constraint.data(),
                                      .name = {name.data(), name.size()},
                                      .is_output = part.kind ==
                                                   AssemblyPartKind::Output};
            if (*reg)
                described.register_name = reg;
            operands.append(described);
            break;
        }
        }
    }
    label_count = labels.size();
    return lowering.back_end.assembly(text, written_operands, written_clobbers,
                                      labels);
}

/* the object that an operand is or is read from, if it is one */
Optional<Expression> AssemblyLowering::designated(Expression e)
{
    if (e.kind() == ExpressionKind::LvalueToRvalue)
        e = e.operand();
    else if (e.is_prvalue())
        return none_value;
    if (designated_bit_field(e))
        return none_value;
    return e;
}

void AssemblyLowering::describe(Expression e, AssemblyOperand &made)
{
    using Of = AssemblyOperand::Type;
    const Type type = e.type();
    if (auto layout = lowering.context.layout(type)) {
        made.size = layout->size;
        made.align = layout->alignment;
    }
    made.type = Of::Object;
    if (auto lanes = type.as_vector()) {
        if (!is_bool_vector(*lanes))
            made.type = Of::Vector;
        made.scalar =
            lowering.scalar_of(lanes->element()).value_or(Scalar::U64);
    } else if (auto scalar = lowering.scalar_of(type)) {
        made.type = Of::Scalar;
        made.scalar = *scalar;
    } else if (const WideKind wide = lowering.wide_kind(type);
               wide != WideKind::None) {
        made.type = Of::Wide;
        made.wide = wide;
    }
    made.has_address = bool(designated(e));
    if (made.is_output)
        return;
    made.names_function = lowering.designates_function(e);
    if (made.type != Of::Scalar || made.scalar == Scalar::Ptr ||
        codegen::gen::scalar_is_float(made.scalar))
        return;
    auto held = lowering.constant(e);
    /* (what must be a constant: of a constexpr function's call too) */
    if (!held && codegen::gen::assembly_needs_constant(
                     lowering.back_end.target(), made.constraint))
        held = lowering.initializer_constant(e);
    if (held)
        made.constant = *held;
}

/* the address of a temporary that holds prvalue `expression` */
Value AssemblyLowering::value_in_memory(Expression expression)
{
    Type type = expression.type();
    Value object = lowering.temporary(type, b);
    if (auto held = lowering.scalar_of(type)) {
        b.store({.address = object,
                 .scalar = *held,
                 .align = lowering.context.layout(type)->alignment},
                lowering.expression(expression, b));
        return object;
    }
    lowering.initialize_object(expression, object, false, b);
    /* [class.temporary]/4: destroyed at the statement's end */
    if (type.as_class() && !Lowering::trivially_destructible(type))
        lowering.live.append({.of = type, .at = object});
    return object;
}

/* an output's scalar */
Place AssemblyLowering::place(Expression e, const AssemblyOperand &o)
{
    const Value address = lowering.address(e, b);
    if (auto field = designated_bit_field(e); field && !lowering.failed) {
        Place made = lowering.bit_field_place(*field, address,
                                              e.type().is_volatile(), b);
        /* (one in nine bytes: those that its bits are in) */
        if (made.unit > 8)
            made.unit = 0;
        return made;
    }
    return {.address = address,
            .scalar = o.scalar,
            .align = codegen::gen::scalar_size(o.scalar),
            .is_volatile = e.type().is_volatile()};
}

/* the operand's object, or one that has its value */
Place AssemblyLowering::object(Expression e, const AssemblyOperand &o)
{
    Place made{.align = o.align};
    if (auto whole = designated(e)) {
        made.address = lowering.address(*whole, b);
        made.align = lowering.alignment_of(*whole, made.align);
        made.is_volatile = whole->type().is_volatile();
    } else if (e.type().as_vector()) {
        made.address = lowering.expression(e, b);
    } else {
        made.address = value_in_memory(e);
    }
    return made;
}

void AssemblyLowering::statement()
{
    const uint32_t number = record();
    for (const char *name : clobbers)
        if (!strcmp(name, "unwind")) {
            /* (it may throw, and has no unwind edge here) */
            refuse("an asm that may unwind");
            return;
        }
    for (uint32_t i = 0; i < operands.size(); i++)
        describe(expressions[i], operands[i]);
    AssemblyCode code =
        lowering.back_end.assembly_code(b, lowering.vectors.bytes);
    const char *why =
        code.plan({.number = number,
                   .text = pool.data(),
                   .operands = common::vspan(operands.data(), operands.size()),
                   .clobbers = common::vspan(clobbers.data(), clobbers.size()),
                   .label_count = label_count});
    if (why) {
        refuse(why);
        return;
    }
    const uint32_t mark = lowering.live.size();
    for (uint32_t i = 0; i < operands.size(); i++) {
        switch (code.needs(i)) {
        case AssemblyCode::Needs::Nothing:
            break;
        case AssemblyCode::Needs::Value: {
            const Value value = lowering.expression(expressions[i], b);
            if (!lowering.failed)
                code.give(i, value);
            break;
        }
        case AssemblyCode::Needs::Place: {
            const Place made = place(expressions[i], operands[i]);
            if (!lowering.failed)
                code.give(i, made);
            break;
        }
        case AssemblyCode::Needs::Object: {
            const Place made = object(expressions[i], operands[i]);
            if (!lowering.failed)
                code.give(i, made);
            break;
        }
        }
        if (lowering.failed)
            return;
    }
    why = code.finish();
    if (why) {
        refuse(why);
        return;
    }
    if (label_count) {
        uint32_t way_out = 1;
        for (AssemblyPart part : assembly.parts()) {
            if (!part.label)
                continue;
            code.enter(way_out++);
            lowering.goto_label(*part.label, b);
        }
        code.enter(0);
    }
    lowering.end_full_expression(mark, b);
}

} // namespace cplusplus::sema

} // extern "C++"
