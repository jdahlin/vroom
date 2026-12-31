/*
 * non-type-arguments.cpp: [temp.arg.nontype] the arguments of non-type
 * template-parameters and [temp.param]/6 to /8 the types they have.
 *
 * A Value argument holds 64 bits: an integral or enumeration value, a
 * floating-point value as the double it is, the object or function a
 * pointer or reference designates (a ConstantAddress), and of a class
 * type the variable that is its template parameter object, one for each
 * value.  Two arguments are then equivalent ([temp.type]/2) when their
 * bits are the same.
 */
module;

#include <stdint.h>

module cplusplus;

import :internal;
import :rules_basic;
import :rules_declaration;
import :rules_template;
import :rules_overload;
import :context;
import :rules_expression;
import :rules_initialization;

extern "C++" {

namespace cplusplus::sema
{
namespace
{

using Base = ConstantAddress::Base;

/* the values of an object, subobject by subobject in the order of
   Variable::parameter_object() */
class ObjectValues
{
  public:
    ObjectValues(Context &context, const ConstantView &view,
                 ScratchFrame<TemplateArgument> &values)
        : context(context), view(view), values(values)
    {
    }
    void append(Type type, uint32_t offset)
    {
        if (auto c = type.as_class()) {
            append(*c, offset);
            return;
        }
        if (auto array = type.as_array()) {
            append(array->element(), offset, array->bound());
            return;
        }
        if (auto complex = type.as_complex()) {
            append(complex->part(), offset, 2);
            return;
        }
        if (auto vector = type.as_vector()) {
            append(vector->element(), offset, vector->lanes());
            return;
        }
        append_scalar(type, value_at(context, view, offset, type, none_value));
    }

  private:
    void append(Type element, uint32_t offset, uint64_t count)
    {
        auto size = static_cast<uint32_t>(context.layout(element)->size);
        for (uint32_t i = 0; i < count; i++)
            append(element, offset + i * size);
    }
    void append(Class c, uint32_t offset)
    {
        Optional<uint16_t> active;
        if (c.key() == ClassKey::Union) {
            active = view.active[unions++];
            append_scalar(Type::fundamental(FundamentalType::Int),
                          ConstantValue::of(*active));
        }
        for (BaseClass base : c.bases())
            append(base.base, offset + static_cast<uint32_t>(base.offset));
        uint16_t position = 0;
        for (Declaration d : c.members()) {
            auto member = d.as_data_member();
            if (!member)
                continue;
            position++;
            if (active && *active != position) {
                unions += union_objects(member->type()).value_or(0);
                continue;
            }
            uint32_t at = offset + static_cast<uint32_t>(member->offset());
            if (member->bit_width())
                append_scalar(member->type(), value_at(context, view, at,
                                                       member->type(), member));
            else
                append(member->type(), at);
        }
    }
    void append_scalar(Type type, ConstantValue value)
    {
        values.append(context.value_argument(type.unqualified(), value));
    }
    Context &context;
    const ConstantView &view;
    ScratchFrame<TemplateArgument> &values;
    uint32_t unions = 0;
};

} // namespace

/* /6: "A non-type template-parameter shall have one of the following
   (possibly cv-qualified) types: a structural type ..." */
Checked TemplateRules::structural(Type type, Location at, StructuralPlace place)
{
    if (type.is_dependent() || type.has_placeholder())
        return done;
    if (type.is_void())
        return context.ill_formed(at, "temp.param",
                                  "a non-type template parameter of type void");
    if (auto reference = type.as_reference();
        reference && !reference->is_lvalue())
        return context.ill_formed(
            at, "temp.param",
            "non-type template parameter has rvalue reference type '{}'", type);
    /* ([ext:clang_atomic]: an atomic type is no scalar type) */
    if (type.as_atomic())
        return context.ill_formed(
            at, "temp.param",
            "a non-type template parameter cannot have type '{}'", type);
    auto c = type.as_class();
    if (!c)
        return done;
    if (Checked checked = complete(*c); !checked)
        return checked.failure();
    if (!c->is_defined())
        return context.ill_formed(
            at, "temp.param",
            "non-type template parameter has incomplete type '{}'", type);
    if (!c->is_literal())
        return context.ill_formed(
            at, "temp.param",
            "non-type template parameter has non-literal type {}",
            WrittenType(context, type, place).text());
    if (!c->is_structural())
        return context.ill_formed(at, "temp.param",
                                  "type {} of non-type template parameter "
                                  "is not a structural type",
                                  WrittenType(context, type, place).text());
    return done;
}

/* [expr.const]/10: "the implicit conversion sequence contains only
   user-defined conversions, lvalue-to-rvalue conversions, array-to-pointer
   conversions, function-to-pointer conversions, qualification conversions,
   ..., null pointer conversions ([conv.ptr]) from std::nullptr_t, ... and
   function pointer conversions ([conv.fctptr]), and where the reference
   binding (if any) binds directly": the conversions around `value` in
   `converted` */
static bool allowed_conversions(Expression converted, Expression value)
{
    bool allowed = true;
    while (converted != value &&
           converted.kind() == ExpressionKind::Conversion) {
        Expression from = converted.operand();
        switch (converted.conversion()) {
        case ConversionKind::PointerToVoid:
        case ConversionKind::Boolean:
        case ConversionKind::FloatingPromotion:
        case ConversionKind::FloatingConversion:
        case ConversionKind::FloatingIntegral:
        /* (nor [conv.mem]/2, `B::*` to `D::*`) */
        case ConversionKind::MemberOfBase:
            allowed = false;
            break;
        case ConversionKind::NullPointer:
            allowed = allowed && from.type().fundamental_type() ==
                                     FundamentalType::StdNullptrT;
            break;
        case ConversionKind::DerivedToBase:
            allowed = allowed && !converted.is_prvalue();
            break;
        default:
            break;
        }
        converted = from;
    }
    return allowed;
}

/* [temp.dep.constexpr]/5: "the result of the evaluation refers to a
   templated entity that is an object with static or thread storage
   duration": a block's, each instantiation's its own */
bool TemplateRules::designates_templated_local(ConstantAddress address) const
{
    if (address.base() != Base::Variable)
        return false;
    Scope in = context.declaration(address.declaration()).scope();
    return in.is_block() && in.is_templated();
}

/* /3: "the reference or pointer value shall not refer to or be the address
   of (respectively): a temporary object ..., a string literal object ...,
   or a subobject ... of one of the above" */
Checked TemplateRules::designated(ConstantAddress address, Type type,
                                  Location at)
{
    const char *what = "pointer";
    if (type.as_reference())
        what = "reference";
    switch (address.base()) {
    case Base::StringLiteral:
        return context.ill_formed(at, "temp.arg.nontype",
                                  "{} to subobject of string literal is not "
                                  "allowed in a template argument",
                                  what);
    case Base::Object:
    case Base::Temporary:
        return context.ill_formed(at, "temp.arg.nontype",
                                  "{} to temporary object is not allowed in "
                                  "a template argument",
                                  what);
    case Base::Variable: {
        Variable v = *context.declaration(address.declaration()).as_variable();
        /* (a block's extern declaration: a namespace's entity, not met) */
        if (v.scope().is_block() && !v.is_defined())
            return context.not_yet(at, "temp.arg.nontype",
                                   "a template argument that designates a "
                                   "variable declared in a block");
        break;
    }
    case Base::TypeInfo:
        return context.ill_formed(at, "temp.arg.nontype",
                                  "{} to type_info object is not allowed in a "
                                  "template argument",
                                  what);
    case Base::Label:
        return context.not_yet(at, "ext:gnu_labels_as_values",
                               "a template argument that designates a label");
    case Base::Null:
    case Base::Function:
    case Base::VirtualTable:
        break;
    }
    return done;
}

/* [temp.param]/8: "An id-expression naming a non-type template-parameter
   of class type T denotes a static storage duration object of type const
   T, known as a template parameter object ... All such template parameters
   in the program of the same type with the same value denote the same
   template parameter object": the one of the kept object `block` */
Analysed<Variable> TemplateRules::parameter_object(Type type, uint32_t block,
                                                   Expression value,
                                                   Location at)
{
    ScratchFrame<TemplateArgument> values(context.scratch);
    values.append(TemplateArgument::of_type(type));
    ConstantView kept = context.constant_memory().kept(block);
    ObjectValues(context, kept, values).append(type, 0);
    for (TemplateArgument held : values) {
        if (held.kind != TemplateArgumentKind::Value)
            continue;
        Type of = context.bound_type(held.type);
        if (!of.as_pointer() && !of.as_reference())
            continue;
        if (Checked checked =
                designated(ConstantAddress::from_value(held.kept()), of, at);
            !checked)
            return checked.failure();
    }
    Specializations specializations(context);
    SpecializationIndex key = specializations.pack(values.span()).pack();
    if (auto made = specializations.parameter_object(key))
        return *made;
    Type object = context.qualified(type, {.const_ = true});
    Variable made = context.declare_hidden_variable(
        context.global_scope(), at, context.name_of(""), object,
        {.duration = StorageDuration::Static,
         .constexpr_ = true,
         .defined = true,
         .inline_ = true});
    context.initialize_variable(made, value);
    context.end_constant(made, Optional<uint64_t>(block));
    specializations.parameter_object(key, made);
    return made;
}

/* [temp.arg.nontype]/1: "If the type T of a template-parameter ([temp.param])
   contains a placeholder type ([dcl.spec.auto]) ..., the type of the
   parameter is the type deduced for the variable x in the invented
   declaration T x = template-argument ;" (T: `value`'s type is dependent) */
Analysed<Type> TemplateRules::placeholder_argument_type(Type type,
                                                        Expression value,
                                                        Location at)
{
    if (value.is_type_dependent())
        return type;
    Optional<Type> completed;
    {
        /* (the deduction's message is replaced by the one below) */
        Diagnostics::Trap trap(context);
        auto deduced =
            PlaceholderRules(context).deduced_type(at, none_value, type, value);
        if (deduced)
            completed = deduced->completed;
        else if (deduced.failure().why != Failure::Diagnosed || !trap.sprung())
            return deduced.failure();
        else
            trap.answered();
    }
    if (!completed)
        return context.ill_formed(
            at, "temp.arg.nontype",
            "non-type template parameter with type '{}' has incompatible "
            "initializer of type '{}'",
            type, value.type());
    StructuralPlace place{.how = StructuralPlace::How::Placeholder,
                          .argument = at};
    if (type.as_deduced_class())
        place.how = StructuralPlace::How::Deduced;
    if (Checked checked = structural(*completed, at, place); !checked)
        return checked.failure();
    return *completed;
}

/* [temp.arg.nontype]/2: a value-dependent argument's type is one a converted
   constant expression of type `type` may have; whether its value is one, and
   narrowed, is known at instantiation */
Checked TemplateRules::dependent_value_converts(Type type, Expression value,
                                                Location at)
{
    Type to = context.unqualified(type);
    /* (an integer's narrowing depends on its value, and so does an unscoped enumeration's) */
    const bool integral =
        value.type().is_integral() || value.type().is_unscoped_enumeration();
    if (context.unqualified(value.type()) == to ||
        (integral && to.is_integral()) ||
        OverloadedAddress::to_resolve(value, type))
        return done;
    if (auto c = to.as_class())
        if (Checked checked = complete(*c); !checked)
            return checked;
    auto converted = InitializationRules(context).copy_initialize(to, value);
    if (!converted)
        return converted.failure();
    if (to.as_reference() && converted->kind() == ExpressionKind::Materialize)
        return context.ill_formed(
            at, "temp.arg.nontype",
            "conversion from '{}' to '{}' in converted constant expression "
            "would bind reference to a temporary",
            value.type(), type);
    if (!allowed_conversions(*converted, value))
        return context.ill_formed(at, "temp.arg.nontype",
                                  "conversion from '{}' to '{}' is not "
                                  "allowed in a converted constant expression",
                                  value.type(), type);
    return done;
}

/* [temp.arg.nontype]/2: "A template-argument for a non-type
   template-parameter shall be a converted constant expression
   ([expr.const]) of the type of the template-parameter"; a dependent one
   is converted when the template-id is instantiated
   ([temp.dep.constexpr]) */
Analysed<TemplateArgument>
TemplateRules::non_type_argument(Type type, Expression value, Location at)
{
    if (type.has_placeholder()) {
        auto deduced = placeholder_argument_type(type, value, at);
        if (!deduced)
            return deduced.failure();
        type = *deduced;
    }
    /* [temp.param]/10: "A non-type template-parameter of type 'array of T'
       or of function type T is adjusted to be of type 'pointer to T'", one
       known to be so by the instantiation alone too */
    type = context.adjusted_parameter(type);
    if (value.is_type_dependent() || type.is_dependent())
        return TemplateArgument::of_expression(type, value.index());
    if (value.is_value_dependent()) {
        if (Checked checked = dependent_value_converts(type, value, at);
            !checked)
            return checked.failure();
        /* (what the parameter names is an object of the class) */
        if (type.as_class() &&
            !(context.unqualified(value.type()) == context.unqualified(type)))
            value = ExpressionRules(context).made_dependent(
                at, DependentForm::Cast,
                static_cast<uint8_t>(WrittenCast::Implicit),
                CheckedSpan<const Expression>(&value, 1),
                context.unqualified(type));
        return TemplateArgument::of_expression(type, value.index());
    }
    if (OverloadedAddress::to_resolve(value, type)) {
        auto chosen = OverloadedAddress(context).resolved(value, type);
        if (!chosen)
            return chosen.failure();
        value = *chosen;
    }
    Type to = context.unqualified(type);
    InitializationRules initialization(context);
    static constexpr const char *not_constant =
        "non-type template argument is not a constant expression";
    if (to.is_integral() || to.is_enumeration()) {
        auto constant = initialization.converted_constant(
            type, value, "non-type template argument");
        if (!constant)
            return constant.failure();
        if (!*constant)
            return context.ill_formed(at, "temp.arg.nontype", not_constant);
        return context.value_argument(to, **constant);
    }
    if (to.as_array() || to.as_function_type() || to.is_void() ||
        (!is_scalar_value(to) && !is_object_value(to) && !to.as_reference()) ||
        (to.as_vector() && is_bool_vector(*to.as_vector())))
        return context.not_yet(at, "temp.arg.nontype",
                               "a non-type template argument of this type");
    if (auto c = to.as_class())
        if (Checked checked = complete(*c); !checked)
            return checked.failure();
    /* [temp.param]/8: naming a parameter object is not a copy of it */
    if (value.kind() == ExpressionKind::Name)
        if (auto named = value.named().as_variable();
            named && named->parameter_object() &&
            context.unqualified(named->type()) == to)
            return context.value_argument(
                to, ConstantValue::of(
                        ConstantAddress::of_variable(named->index()).value()));
    auto converted = initialization.copy_initialize(to, value);
    if (!converted)
        return converted.failure();
    if (to.as_reference() && converted->kind() == ExpressionKind::Materialize)
        return context.ill_formed(
            at, "temp.arg.nontype",
            "conversion from '{}' to '{}' in converted constant expression "
            "would bind reference to a temporary",
            value.type(), type);
    if (!allowed_conversions(*converted, value))
        return context.ill_formed(at, "temp.arg.nontype",
                                  "conversion from '{}' to '{}' is not "
                                  "allowed in a converted constant expression",
                                  value.type(), type);
    ConstantExpressionRules constants(context);
    auto result =
        constants.result(*converted, ConstantExpressionRules::Report::Refusals);
    if (!result)
        return result.failure();
    if (!*result) {
        Failed failed =
            context.ill_formed(at, "temp.arg.nontype", not_constant);
        constants.explain(*converted, none_value);
        return failed;
    }
    if (is_object_value(to)) {
        /* [expr.const]/11, [temp.param]/8: "constant destruction" too, as
           a constexpr variable's */
        if (to.as_class() && to.as_class()->has_nontrivial_destructor()) {
            Variable probe = context.declare_hidden_variable(
                context.global_scope(), at, context.name_of(""),
                context.qualified(to, {.const_ = true}),
                {.duration = StorageDuration::Static,
                 .constexpr_ = true,
                 .defined = true});
            auto destroyed = constants.variable(probe, *converted);
            if (!destroyed)
                return destroyed.failure();
            if (!*destroyed) {
                Failed failed =
                    context.ill_formed(at, "temp.arg.nontype", not_constant);
                constants.explain(*converted, to);
                return failed;
            }
        }
        auto object = parameter_object(
            to, static_cast<uint32_t>((**result).low), *converted, at);
        if (!object)
            return object.failure();
        return context.value_argument(
            to, ConstantValue::of(
                    ConstantAddress::of_variable(object->index()).value()));
    }
    /* [impl.clang]: no reference past the end of an object */
    if (to.as_reference() &&
        ConstantAddress::from_value((**result).low).is_past_end())
        return context.ill_formed(at, "temp.arg.nontype", not_constant);
    if (to.as_pointer() || to.as_reference())
        if (designates_templated_local(
                ConstantAddress::from_value((**result).low)))
            return TemplateArgument::of_expression(type, value.index());
    if (to.as_pointer() || to.as_reference())
        if (Checked checked =
                designated(ConstantAddress::from_value((**result).low), to, at);
            !checked)
            return checked.failure();
    return context.value_argument(to, **result);
}

/* [temp.param]/8: what an id-expression naming a non-type
   template-parameter is with the argument: "a prvalue if it has non-class
   type", the template parameter object, or the object or function a
   reference is bound to; a dependent argument its expression */
Expression TemplateRules::argument_expression(const TemplateArgument &argument,
                                              Location at)
{
    if (argument.kind == TemplateArgumentKind::Expression)
        return context.expression(*argument.dependent);
    Type type = context.bound_type(argument.type);
    ConstantValue value = context.value_of(argument);
    auto reference = type.as_reference();
    if (!reference && !type.as_pointer() && !is_object_value(type)) {
        LiteralCategory category = LiteralCategory::Integer;
        if (type.fundamental_type() == FundamentalType::Bool)
            category = LiteralCategory::Boolean;
        else if (type.is_floating_point())
            category = LiteralCategory::Floating;
        else if (type.fundamental_type() == FundamentalType::StdNullptrT)
            category = LiteralCategory::Pointer;
        return new (context) LiteralExpression(at, type, value, category);
    }
    ConstantAddress address = ConstantAddress::from_value(value.low);
    if (address.is_null()) {
        Expression null = new (context) LiteralExpression(
            at, Type::fundamental(FundamentalType::StdNullptrT), 0,
            LiteralCategory::Pointer);
        return new (context)
            ConversionExpression(null, type, ConversionKind::NullPointer);
    }
    /* (the function or variable first, so that naming it uses it) */
    Declaration named = context.declaration(address.declaration());
    if (auto function = named.as_function()) {
        Expression name = new (context) FunctionName(at, *function);
        if (reference)
            return name;
        /* ([impl.clang]: of a pointer parameter, &f, as a symbol writes
           it) */
        Expression decayed = new (context) AddressOf(at, name);
        Type pointer = decayed.type();
        if (pointer == type)
            return decayed;
        return new (context) ConversionExpression(
            decayed, type, ConversionKind::FunctionPointer);
    }
    Expression name = new (context) VariableName(at, *named.as_variable());
    if (type.as_class())
        return name;
    /* (the value of one that is no class's: "a prvalue") */
    if (is_object_value(type))
        return new (context) LvalueToRvalue(name);
    if (reference && address.offset() == 0 &&
        name.type() == reference->referred())
        return name;
    if (reference)
        return new (context) ConstantResult(name, reference->referred(),
                                            ValueCategory::Lvalue, value);
    return new (context)
        ConstantResult(name, type, ValueCategory::Prvalue, value);
}

} // namespace cplusplus::sema

} // extern "C++"
