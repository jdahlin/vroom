/*
 * generic-selection.cpp: [ext:clang_generic_selection]: _Generic, which is
 * the expression of the association whose type is the controlling
 * expression's (C11 6.5.1.1/3).
 */
#include "../declaration/declarations.h"
#include "../initialization/initialization.h"
#include "../template/templates.h"
#include "expressions.h"

namespace cplusplus::sema2
{

/* C11 6.5.1.1/2: "The controlling expression of a generic selection is not
   evaluated"; a class object keeps its cv-qualifiers in C++ */
Analysed<Type> ExpressionRules::controlling_type(Expression control)
{
    if (control.is_type_dependent() || control.type().as_class())
        return control.type();
    auto value = InitializationRules(context).pointer_value(control);
    if (!value)
        return value.failure();
    return value->type();
}

Analysed<Expression>
ExpressionRules::generic_selection(ClangGenericSelection written)
{
    Location at = context.location(written);
    Failures failures;
    auto parts = syntax::generic_selection(written);
    Optional<Type> control;
    Optional<Expression> controlling;
    if (parts.control.is(SyntaxKind::TypeId)) {
        auto named = DeclarationRules(context).type_id(parts.control);
        if (!named)
            return named.failure();
        control = *named;
    } else {
        Restore<uint32_t> operand_of(context.within.unevaluated,
                                     context.within.unevaluated + 1);
        auto e = expression(parts.control);
        if (!e)
            return e.failure();
        auto type = controlling_type(*e);
        if (!type)
            return type.failure();
        control = *type;
        if (type->is_dependent())
            controlling = *e;
    }
    ScratchFrame<Expression> associations(context.scratch);
    for (SyntaxElement e : syntax::generic_associations(written)) {
        if (!e.is(SyntaxKind::ClangGenericAssociation))
            continue;
        auto association = syntax::generic_association(e);
        bool default_ = !association.type;
        Type type = context.dependent_type();
        Location place = context.location(e);
        if (!default_) {
            auto named = DeclarationRules(context).type_id(association.type);
            failures.add(named);
            if (!named)
                continue;
            type = *named;
        }
        auto result = expression(association.result);
        failures.add(result);
        if (!result)
            continue;
        std::array operands = {*result};
        associations.append(made_dependent(
            place, DependentForm::GenericAssociation,
            static_cast<uint8_t>(default_),
            CheckedSpan<const Expression>(operands.data(), operands.size()),
            type));
    }
    if (failures)
        return failures.failed();
    return generic_selection(at, *control, controlling, associations);
}

/* the selection among `associations` (DependentForm::GenericAssociation),
   which waits while a type of it is dependent: with `controlling`, when
   that is what a dependent `control` is the type of */
Analysed<Expression>
ExpressionRules::generic_selection(Location at, Type control,
                                   Optional<Expression> controlling,
                                   ScratchFrame<Expression> &associations)
{
    bool dependent = control.is_dependent();
    Optional<Expression> chosen;
    Optional<Expression> otherwise;
    for (uint32_t i = 0; i < associations.size(); i++) {
        Expression one = associations[i];
        if (one.dependent_operator()) {
            if (otherwise)
                return context.ill_formed(one.where(),
                                          "ext:clang_generic_selection",
                                          "duplicate default generic "
                                          "association");
            otherwise = one.operand(0);
            continue;
        }
        Type type = one.type();
        if (type.is_dependent()) {
            dependent = true;
            continue;
        }
        if (type.as_function_type() || type.as_reference())
            return context.ill_formed(
                one.where(), "ext:clang_generic_selection",
                "type '{}' in generic association not an object type", type);
        if (Checked complete = TemplateRules(context).complete(type); !complete)
            return complete.failure();
        if (!context.layout(type))
            return context.ill_formed(
                one.where(), "ext:clang_generic_selection",
                "type '{}' in generic association incomplete", type);
        /* C11 6.5.1.1/2: "No two generic associations in the same generic
           selection shall specify compatible types." */
        for (uint32_t k = 0; k < i; k++)
            if (!associations[k].dependent_operator() &&
                associations[k].type() == type) {
                auto refused = context.ill_formed(
                    one.where(), "ext:clang_generic_selection",
                    "type '{}' in generic association compatible with "
                    "previously specified type '{}'",
                    type, type);
                context.note(associations[k].where(),
                             "compatible type '{}' specified here", type);
                return refused;
            }
        if (type == control)
            chosen = one.operand(0);
    }
    if (dependent) {
        if (controlling)
            associations.append(*controlling);
        return made_dependent(
            at, DependentForm::GenericSelection,
            static_cast<uint8_t>(static_cast<bool>(controlling)),
            associations.span(), control);
    }
    if (!chosen)
        chosen = otherwise;
    if (!chosen)
        return context.ill_formed(at, "ext:clang_generic_selection",
                                  "controlling expression type '{}' not "
                                  "compatible with any generic association "
                                  "type",
                                  control);
    return *chosen;
}

} // namespace cplusplus::sema2
