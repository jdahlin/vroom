/*
 * assembly.cpp: [ext:gnu_asm_statements] C's asm statements: their operands as the library's inline assembly has them
 * (codegen/assembly-code.h), which says where each is (doc/PLAN-c-lowering.md).
 */
#include <algorithm>
#include <optional>
#include <stdint.h>
#include <string.h>

#include "lowering.h"

namespace cc::lower
{

using codegen::gen::AssemblyCode;
using codegen::gen::AssemblyOperand;
using Kind = AstNodeKind;

/* the object that operand i is or is read from, or none.  An array that can be in memory alone is that, not the pointer
   to its first element */
Tree Lowering::designated_operand(AssemblyTree s, uint32_t i) const
{
    const Tree e = s.operand(i);
    if (e.kind() == Kind::Cast &&
        as<CastTree>(e).cast() == AstCastKind::ArrayDecay &&
        strpbrk(s.constraint(i), "moV") &&
        !strpbrk(s.constraint(i), "rgqQRpinXabcdSD0123456789["))
        return as<CastTree>(e).operand();
    switch (e.kind()) {
    case Kind::Variable:
    case Kind::Dereference:
    case Kind::CompoundLiteral:
        return e;
    case Kind::Index:
        if (as<IndexTree>(e).is_bit())
            return {};
        return e;
    case Kind::Member:
        if (as<MemberTree>(e).field().bitfield)
            return {};
        return e;
    default:
        return {};
    }
}

AssemblyOperand Lowering::assembly_operand(AssemblyTree s, uint32_t i)
{
    using Of = AssemblyOperand::Type;
    const Tree whole = designated_operand(s, i);
    Tree e = s.operand(i);
    if (whole)
        e = whole;
    const AstQualifiedType t = value_type(e.type());
    const Ctype &type = type_of(t);
    AssemblyOperand made{.constraint = s.constraint(i),
                         .name = s.name(i),
                         .is_output = s.is_output(i),
                         .type = Of::Object,
                         .size = type.size,
                         .align = std::max(type.align, 1U),
                         .has_address = static_cast<bool>(whole)};
    if (is_vector(t)) {
        if (type_of(type.base).kind != AstTypeKind::Bool)
            made.type = Of::Vector;
        made.scalar = scalar_of(type.base).value_or(Scalar::U64);
    } else if (const auto s_of = scalar_of(t)) {
        made.type = Of::Scalar;
        made.scalar = *s_of;
    } else if (const WideKind kind = wide_kind(t); kind != WideKind::None) {
        made.type = Of::Wide;
        made.wide = kind;
    } else if (is_scalable(t)) {
        made.type = Of::ScalableVector;
        /* (a predicate has a bit per byte) */
        if (type.size == 32)
            made.type = Of::ScalablePredicate;
    }
    if (e.kind() == Kind::Variable) {
        const Sym &y = symbol(as<VariableTree>(e).symbol());
        if (is_local(as<VariableTree>(e).symbol()) &&
            y.sc == AstStorageClass::Register && y.attrs &&
            unit->attr[y.attrs].asmname)
            made.register_name = unit->strs[unit->attr[y.attrs].asmname - 1].s;
    }
    if (made.is_output)
        return made;
    made.names_function = made.type == Of::Scalar &&
                          made.scalar == Scalar::Ptr &&
                          type_of(type.base).kind == AstTypeKind::Function;
    if (made.type == Of::Scalar && made.scalar != Scalar::Ptr &&
        !codegen::gen::scalar_is_float(made.scalar)) {
        if (const auto known = constant(s.operand(i)))
            made.constant = static_cast<int64_t>(*known);
    } else if (cc::Value v{}; codegen::gen::is_int128(made.wide) &&
                              eval(unit, e.number(), &v) &&
                              v.kind == ValueKind::Integer &&
                              v.i == static_cast<int64_t>(v.i)) {
        made.constant = static_cast<int64_t>(v.i);
    }
    return made;
}

/* the object of an operand.  The stack pointer's is a copy, and what the statement writes there is lost: it is
   named to say that the frame must be there ("+r"(current_stack_pointer)) */
Place Lowering::assembly_place(Tree e)
{
    if (e.kind() != Kind::Variable ||
        !is_stack_pointer(as<VariableTree>(e).symbol()))
        return lvalue(e);
    const Ctype &type = type_of(e.type());
    const Place copy = pointed_to(slot(type.size, type.align), e.type());
    b->store(copy, value(e));
    return copy;
}

void Lowering::assembly_statement(AssemblyTree s)
{
    common::Owned<common::vector<AssemblyOperand>> operands;
    for (uint32_t i = 0; i < s.operand_count(); i++)
        operands.push_back(assembly_operand(s, i));
    common::Owned<common::vector<const char *>> clobbers;
    for (uint32_t i = 0; i < s.clobber_count(); i++)
        clobbers.push_back(s.clobber(i));
    AssemblyCode code(*b, unit, target, registers.bytes);
    if (const char *why = code.plan(
            {.number = s.statement(),
             .text = s.text(),
             .operands = common::vspan(operands.data(), operands.size()),
             .clobbers = common::vspan(clobbers.data(), clobbers.size()),
             .label_count = s.label_count()})) {
        decline(why);
        return;
    }
    for (uint32_t i = 0; i < operands.size() && !is_declined(); i++) {
        const Tree e = s.operand(i);
        if (s.is_output(i))
            note_written(e);
        switch (code.needs(i)) {
        case AssemblyCode::Needs::Nothing:
            break;
        case AssemblyCode::Needs::Value: {
            const Value v = scalar_value(e);
            if (!is_declined())
                code.give(i, v);
            break;
        }
        case AssemblyCode::Needs::Place: {
            const Place p = assembly_place(e);
            if (!is_declined())
                code.give(i, p);
            break;
        }
        case AssemblyCode::Needs::Object: {
            Place p{.align = operands[i].align};
            if (const Tree whole = designated_operand(s, i))
                p = lvalue(whole);
            else if (operands[i].is_output)
                p = assembly_place(e);
            else
                p.address = object(e);
            if (!is_declined())
                code.give(i, p);
            break;
        }
        }
    }
    if (is_declined())
        return;
    b->location(s.location());
    if (const char *why = code.finish()) {
        decline(why);
        return;
    }
    for (uint32_t i = 0; i < s.label_count(); i++) {
        code.enter(i + 1);
        const Label to = jump_target(s.label(i));
        if (is_declined())
            return;
        b->branch(to);
    }
    if (s.label_count())
        code.enter(0);
}

} // namespace cc::lower
