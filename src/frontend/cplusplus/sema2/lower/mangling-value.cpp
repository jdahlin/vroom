/*
 * mangling-value.cpp: [abi:mangle.template-arg] the values of non-type
 * template arguments (rules/template/non-type-arguments.cpp says what each
 * holds).
 *
 *     <template-arg> ::= X <expression> E
 *                    ::= <expr-primary>
 *
 * What the ABI's published text leaves open (a subobject's address, an
 * object of class type) is clang's [impl.clang], a later revision's.
 */
#include "mangling.h"

#include "../context/evaluation/subobject.h"

#include <bit>

namespace cplusplus::sema2
{
namespace
{

/* a subobject of a template parameter object: its values begin at
   `first` of its pack (Variable::parameter_object()) */
struct ValueElement {
    Type type;
    uint32_t first = 0;
    bool zero = false;
    /* a union's active member */
    Optional<Name> designated;
};

/* the subobjects of the object of `type` whose values begin at `next`,
   which is moved past them */
class ValueElements
{
  public:
    ValueElements(Specialization values, OwnedArray<ValueElement> &elements)
        : values(values), elements(elements)
    {
    }
    void walk(Type type, uint32_t &next)
    {
        if (auto array = type.as_array()) {
            for (uint32_t i = 0; i < array->bound(); i++)
                element(array->element(), next, none_value);
            return;
        }
        if (auto vector = type.as_vector()) {
            for (uint32_t i = 0; i < vector->lanes(); i++)
                element(vector->element(), next, none_value);
            return;
        }
        if (auto complex = type.as_complex()) {
            element(complex->part(), next, none_value);
            element(complex->part(), next, none_value);
            return;
        }
        Class c = *type.as_class();
        Optional<uint64_t> active;
        if (c.key() == ClassKey::Union)
            active = values.argument(next++).kept();
        for (BaseClass base : c.bases())
            element(Type::of_class(base.base), next, none_value);
        uint64_t position = 0;
        for (Declaration d : c.members()) {
            auto member = d.as_data_member();
            if (!member)
                continue;
            position++;
            if (!active)
                element(member->type(), next, none_value);
            else if (*active == position)
                element(member->type(), next, member->name());
        }
    }

  private:
    void element(Type type, uint32_t &next, Optional<Name> designated)
    {
        uint32_t first = next;
        bool zero = is_zero(type, next);
        elements.append({.type = type,
                         .first = first,
                         .zero = zero,
                         .designated = designated});
    }
    /* every value is zero, and a union's first member the active one */
    bool is_zero(Type type, uint32_t &next)
    {
        if (!is_object_value(type) && !type.as_array())
            return values.argument_value(next++) == ConstantValue{};
        bool zero = true;
        if (auto c = type.as_class(); c && c->key() == ClassKey::Union)
            zero = values.argument(next).kept() == 1;
        OwnedArray<ValueElement> inner;
        ValueElements(values, inner).walk(type, next);
        for (const ValueElement &e : inner)
            zero = zero && e.zero;
        return zero;
    }
    Specialization values;
    OwnedArray<ValueElement> &elements;
};

} // namespace

/* what an address argument's pointer or reference refers to, a `referent`:
   the whole of the object or function named or a subobject of it, and
   whether it is declared of that very type */
Mangler::Referent Mangler::referent(ConstantAddress address,
                                    Type referent) const
{
    Declaration named = context.declaration(address.declaration());
    if (auto function = named.as_function())
        return {.type = referent,
                .same_type = referent.as_function_type()->is_noexcept() ==
                             function->parameters().non_throwing()};
    Type declared = named.as_variable()->type().without_reference();
    auto array = declared.as_array();
    auto wanted = referent.as_array();
    bool whole = array && wanted;
    if (whole)
        whole = context.unqualified(array->element()) ==
                context.unqualified(wanted->element());
    else if (!array && !wanted)
        whole = declared.unqualified() == referent.unqualified();
    return {.type = referent,
            .whole = whole && !address.offset() && !address.is_past_end(),
            .same_type = declared == referent};
}

/* [abi:mangle.template-arg]: the argument of value `value` for a parameter
   of type `of`; `exact`: a function template's, whose parameter may be of
   another type than the argument: [impl.clang] converts it to `of` */
void Mangler::value_argument(Type of, ConstantValue held, bool exact)
{
    uint64_t value = held.low;
    bool compound = is_object_value(of);
    if (of.as_pointer() || of.as_member_pointer())
        compound = value != 0;
    if (auto reference = of.as_reference()) {
        Referent to =
            referent(ConstantAddress::from_value(value), reference->referred());
        compound = !to.whole || (exact && !to.same_type);
    }
    if (compound)
        writer.write(itanium::Terminal::XTemplateArgExpression);
    if (is_object_value(of)) {
        Variable object =
            *context
                 .declaration(ConstantAddress::from_value(value).declaration())
                 .as_variable();
        object_value(of, *object.parameter_object(), 1);
    } else {
        scalar_value(of, held, exact);
    }
    if (compound)
        writer.write(itanium::Terminal::EEnd);
}

/* a value of scalar or reference type ([abi:expressions]):
 *
 *     <expr-primary> ::= L <type> <value number> E
 *                    ::= L <type> <value float> E
 *                    ::= L _Z <encoding> E
 *
 * the address of an object ad before its name, of a subobject [impl.clang]
 * so <referent type> <expr> [<offset number>] <union-selector>* [p] E */
void Mangler::scalar_value(Type of, ConstantValue held, bool exact)
{
    if (of.is_floating_point()) {
        floating(of, held);
        return;
    }
    uint64_t value = held.low;
    /* (not null: its member's address, ad L _Z <encoding> E) */
    if (auto designator = of.as_member_pointer(); designator && value) {
        Declaration member = context.member_of_value(value);
        Optional<Type> named;
        if (auto function = member.as_function())
            named = context.type_of(*function);
        if (auto data = member.as_data_member())
            named = data->type();
        /* (as a member of another class than declares it) */
        Class owner = member.scope().owner()->as_class()->enclosing_named();
        bool converted = *designator->class_type().as_class() != owner;
        if (converted) {
            writer.write(itanium::Terminal::McMemberConversion);
            type(of);
        } else if (exact && named && !(*named == designator->member_type())) {
            writer.write(itanium::Terminal::CvCast);
            type(of);
        }
        writer.write(itanium::OperatorName::AdAddressOf);
        entity_reference(member);
        if (!converted)
            return;
        if (int64_t offset = context.member_adjustment(of, value, owner))
            writer.signed_number(offset);
        writer.write(itanium::Terminal::EEnd);
        return;
    }
    auto pointer = of.as_pointer();
    auto reference = of.as_reference();
    if (!reference && (!pointer || value == 0)) {
        expr_primary(of, held);
        return;
    }
    ConstantAddress address = ConstantAddress::from_value(value);
    Type referred = of;
    if (pointer)
        referred = pointer->pointee();
    else
        referred = reference->referred();
    Referent to = referent(address, referred);
    if (to.whole && exact && !to.same_type) {
        writer.write(itanium::Terminal::CvCast);
        type(of);
    }
    if (pointer)
        writer.write(itanium::OperatorName::AdAddressOf);
    if (!to.whole) {
        writer.write(itanium::Terminal::SoSubobject);
        type(to.type);
    }
    entity_reference(context.declaration(address.declaration()));
    if (to.whole)
        return;
    if (address.offset())
        writer.number(address.offset());
    union_selectors(address, to.type);
    if (address.is_past_end())
        writer.write(itanium::Terminal::PParameterOfLevel);
    writer.write(itanium::Terminal::EEnd);
}

/* [abi:expressions] <union-selector> ::= _ [<number>]: the member taken of
   each union on the way to the subobject of `type` at `address`, from the
   outermost, the first `_`, the second `_0` */
void Mangler::union_selectors(ConstantAddress address, Type type)
{
    Declaration named = context.declaration(address.declaration());
    if (!address.union_path() || !named.as_variable())
        return;
    Type root = named.as_variable()->type().without_reference();
    ScratchFrame<uint32_t> positions(context.scratch);
    uint32_t offset = address.offset();
    uint32_t left = address.union_path();
    while (left) {
        FoundSubobject found;
        if (!find_subobject(context, root, offset, type, none_value, found,
                            left) ||
            !found.holder)
            break;
        positions.append(found.holder_position);
        left -= found.holder_position;
        offset = found.holder_offset;
        type = Type::of_class(*found.holder);
    }
    for (uint32_t i = positions.size(); i-- > 0;) {
        writer.write(itanium::Terminal::Underscore);
        if (positions[i] > 1)
            writer.number(positions[i] - 2);
    }
}

/* [abi:expressions]: "tl <type> <braced-expression>* E", the values at the
   end that are zero left out; a union's active member di <field
   source-name> <braced-expression> */
void Mangler::object_value(Type of, Specialization values, uint32_t first)
{
    writer.write(itanium::Terminal::TlBracedCast);
    if (of.as_array())
        type(of);
    else
        type(of.unqualified());
    OwnedArray<ValueElement> elements;
    uint32_t next = first;
    ValueElements(values, elements).walk(of, next);
    uint32_t count = elements.size();
    if (auto c = of.as_class(); c && c->key() == ClassKey::Union) {
        if (values.argument(first).kept() == 1 && elements[0].zero)
            count = 0;
    } else {
        while (count && elements[count - 1].zero)
            count--;
    }
    for (uint32_t i = 0; i < count; i++) {
        const ValueElement e = elements[i];
        if (e.designated) {
            writer.write(itanium::Terminal::DiDesignator);
            source_name(*e.designated);
        }
        if (is_object_value(e.type) || e.type.as_array())
            object_value(e.type, values, e.first);
        else
            scalar_value(e.type.unqualified(), values.argument_value(e.first),
                         false);
    }
    writer.write(itanium::Terminal::EEnd);
}

/* [impl.clang] TA and the value as a template argument */
void Mangler::parameter_object(Variable object)
{
    writer.write(itanium::Terminal::TATemplateParameterObject);
    value_argument(
        object.type().unqualified(),
        ConstantValue::of(ConstantAddress::of_variable(object.index()).value()),
        false);
}

} // namespace cplusplus::sema2
