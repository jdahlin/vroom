/*
 * dynamic-cast.cpp: [expr.dynamic.cast] Dynamic cast.  Ported from the old
 * analysis's dynamic_cast rules (sema/expression/cast-expression.cpp).
 */
module;

module cplusplus;

import :internal;
import :context;
import :rules_initialization;
import :rules_template;
import :rules_expression;

extern "C++" {

namespace cplusplus::sema
{

Analysed<Expression> ExpressionRules::dynamic_cast_value(Location at, Type to,
                                                         Expression operand)
{
    /* /1: "T shall be a pointer or reference to a complete class type, or
       “pointer to cv void”." */
    auto pointer = to.as_pointer();
    auto reference = to.as_reference();
    if (!pointer && !reference)
        return context.ill_formed(at, "expr.dynamic.cast",
                                  "invalid target type '{}' for dynamic_cast; "
                                  "target type must be a reference or pointer "
                                  "type to a defined class",
                                  to);
    Type target = to;
    if (pointer)
        target = pointer->pointee();
    else
        target = reference->referred();
    auto c = target.as_class();
    bool to_void = pointer && target.is_void();
    if (!c && !to_void)
        return context.ill_formed(at, "expr.dynamic.cast",
                                  "'{}' is not a class type", target);
    if (Checked made = TemplateRules(context).complete(target); !made)
        return made.failure();
    if (c && !target.is_complete())
        return context.ill_formed(at, "expr.dynamic.cast",
                                  "'{}' is an incomplete type", target);
    /* /2: "If T is a pointer type, v shall be a prvalue of a pointer to
       complete class type"; "If T is an lvalue reference type, v shall be
       an lvalue of a complete class type"; "If T is an rvalue reference
       type, v shall be a glvalue having a complete class type" */
    InitializationRules initialization(
        context, {.kind = InitializedEntity::Kind::Temporary,
                  .written = {},
                  .place = at});
    Type source = operand.type();
    if (pointer) {
        auto value = initialization.pointer_value(operand);
        if (!value)
            return value.failure();
        operand = *value;
        auto from = operand.type().as_pointer();
        if (!from)
            return context.ill_formed(at, "expr.dynamic.cast",
                                      "cannot use dynamic_cast to convert from "
                                      "'{}' to '{}'",
                                      operand.type(), to);
        source = from->pointee();
    } else if (reference->is_lvalue() &&
               operand.category() != ValueCategory::Lvalue) {
        return context.ill_formed(at, "expr.dynamic.cast",
                                  "dynamic_cast from rvalue to reference type "
                                  "'{}'",
                                  to);
    } else if (operand.is_prvalue()) {
        operand = new (context) Materialize(operand);
    }
    auto d = source.as_class();
    if (!d)
        return context.ill_formed(at, "expr.dynamic.cast",
                                  "'{}' is not a class type", source);
    if (Checked made = TemplateRules(context).complete(source); !made)
        return made.failure();
    if (!source.is_complete())
        return context.ill_formed(at, "expr.dynamic.cast",
                                  "'{}' is an incomplete type", source);
    /* /1: "The dynamic_cast operator shall not cast away constness" */
    if ((source.is_const() && !target.is_const()) ||
        (source.is_volatile() && !target.is_volatile()))
        return context.ill_formed(at, "expr.dynamic.cast",
                                  "dynamic_cast from '{}' to '{}' casts away "
                                  "qualifiers",
                                  operand.type(), to);
    /* /3, /4: the same class or a base class: an implicit conversion */
    if (c && (*c == *d || d->derives_from(*c))) {
        if (pointer)
            return initialization.copy_initialize(to, operand);
        /* (of the type written, whose cv-qualifiers the operand's may lack) */
        if (*c == *d)
            return glvalue_cast(at, *reference, operand,
                                ConversionKind::Identity, WrittenCast::Static);
        if (Checked checked = upcast(at, WrittenCast::Static, *d, *c); !checked)
            return checked.failure();
        return glvalue_cast(at, *reference, operand,
                            ConversionKind::DerivedToBase, WrittenCast::Static);
    }
    /* /5 */
    if (!d->is_polymorphic())
        return context.ill_formed(at, "expr.dynamic.cast",
                                  "'{}' is not polymorphic", source);
    /* (the most derived object's address is in the virtual table without) */
    if (!context.rtti() && !to_void)
        return context.ill_formed(at, "impl.clang",
                                  "use of dynamic_cast requires -frtti");
    if (pointer)
        return new (context) DynamicCastNode(at, operand, to.unqualified(),
                                             ValueCategory::Prvalue);
    ValueCategory category = ValueCategory::Xvalue;
    if (reference->is_lvalue())
        category = ValueCategory::Lvalue;
    return new (context) DynamicCastNode(at, operand, target, category);
}

} // namespace cplusplus::sema

} // extern "C++"
