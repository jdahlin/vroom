/*
 * statement-declarations.cpp: the declarations that are part of a
 * statement: a condition's ([stmt.pre]) and a range-based for's
 * ([stmt.ranged]).
 *
 *     condition:
 *         attribute-specifier-seq_opt decl-specifier-seq declarator brace-or-equal-initializer
 *     for-range-declaration:
 *         attribute-specifier-seq_opt decl-specifier-seq declarator
 *         attribute-specifier-seq_opt decl-specifier-seq ref-qualifier_opt [ identifier-list ]
 */
#include "declarations.h"
#include "../class/access.h"
#include "../initialization/initialization.h"
#include "../template/templates.h"
#include "cleanup-attribute.h"
#include "placeholder-deduction.h"
#include "variables.h"

namespace cplusplus::sema2
{

/* [stmt.pre]/8, [stmt.ranged]/2: "each decl-specifier shall be either a
   type-specifier or constexpr" */
Checked DeclarationRules::only_type_specifiers(const DeclSpecifiers &specifiers,
                                               const char *what)
{
    SyntaxElement other;
    if (specifiers.storage.kind != StorageClass::None)
        other = specifiers.storage.at;
    else if (specifiers.inline_)
        other = specifiers.inline_;
    else if (specifiers.constinit_)
        other = specifiers.constinit_;
    else if (specifiers.constexpr_.kind == ConstexprKind::Consteval)
        other = specifiers.constexpr_.at;
    if (!other)
        return done;
    return context.ill_formed(other, "stmt.pre",
                              "only type-specifiers and constexpr in the "
                              "decl-specifier-seq of a {}",
                              what);
}

/* [stmt.pre]/4: "The declarator shall not specify a function or an
   array." */
Analysed<Variable>
VariableRules::condition_variable(ConditionDeclaration written)
{
    /* [stmt.pre]/4: "The decl-specifier-seq shall not define a class or
       enumeration." */
    if (Checked checked =
            rules.defines_no_type(written.decl_specifier_seq(), "a condition");
        !checked)
        return checked.failure();
    DeclSpecifiers specifiers;
    specifiers.placeholder_allowed = true;
    specifiers.class_template_allowed = true;
    specifiers.attributes = written.attribute_specifier_seq();
    auto specified = rules.decl_specifier_seq(written.decl_specifier_seq(),
                                              true, specifiers);
    if (!specified)
        return specified.failure();
    if (Checked checked = rules.only_type_specifiers(specifiers, "condition");
        !checked)
        return checked.failure();
    SyntaxElement declared = written.identifier();
    if (cplusplus::Declarator d = written.declarator())
        declared = d;
    auto meaning = rules.declarator(declared, *specified,
                                    {.specifiers = specifiers.written});
    if (!meaning)
        return meaning.failure();
    meaning =
        entity_attributes(context, specifiers.attributes, specifiers.effects,
                          {}, *meaning, meaning->declared(false, false));
    if (!meaning)
        return meaning.failure();
    DeclaratorMeaning aligned = *meaning;
    if (Checked taken =
            rules.take_alias(aligned, *specified, specifiers.alias, true);
        !taken)
        return taken.failure();
    meaning = aligned;
    /* [ext:gnu_attributes] cleanup alone of a condition's */
    AttributeEffects others = meaning->effects;
    SyntaxElement cleanup = others.take_cleanup();
    if (Checked checked = no_effects(context, others); !checked)
        return checked.failure();
    if (meaning->function || meaning->type.as_function_type())
        return context.ill_formed(meaning->id, "stmt.pre",
                                  "a condition cannot declare a function");
    if (meaning->type.as_array())
        return context.ill_formed(meaning->id, "stmt.pre",
                                  "an array type is not allowed here");
    auto made = variable_definition(meaning->id, meaning->type, specifiers,
                                    written.brace_or_equal_initializer());
    if (made && cleanup)
        if (Checked checked = CleanupRules(context).cleanup_of(*made, cleanup);
            !checked)
            return checked.failure();
    return made;
}

Analysed<RangeDeclaration>
DeclarationRules::range_declaration(cplusplus::ForRangeDeclaration written)
{
    DeclSpecifiers specifiers;
    specifiers.placeholder_allowed = true;
    specifiers.class_template_allowed = true;
    specifiers.attributes = written.attribute_specifier_seq();
    auto specified =
        decl_specifier_seq(written.decl_specifier_seq(), true, specifiers);
    if (!specified)
        return specified.failure();
    if (Checked checked =
            only_type_specifiers(specifiers, "for-range-declaration");
        !checked)
        return checked.failure();
    SyntaxElement declared = written.identifier();
    if (cplusplus::Declarator d = written.declarator())
        declared = d;
    auto meaning =
        declarator(declared, *specified, {.specifiers = specifiers.written});
    if (!meaning)
        return meaning.failure();
    meaning =
        entity_attributes(context, specifiers.attributes, specifiers.effects,
                          {}, *meaning, meaning->declared(false, false));
    if (!meaning)
        return meaning.failure();
    if (Checked checked = no_effects(context, meaning->effects); !checked)
        return checked.failure();
    if (kept_alias(*specified, meaning->type, specifiers.alias))
        return context.not_yet(meaning->id, "ext:gnu_attributes",
                               "a for-range-declaration of a type of another "
                               "alignment");
    if (meaning->function || meaning->type.as_function_type())
        return context.ill_formed(meaning->id, "stmt.ranged",
                                  "for range declaration must declare a "
                                  "variable");
    return RangeDeclaration{
        .id = meaning->id,
        .type = meaning->type,
        .placeholder = static_cast<bool>(specifiers.placeholder),
        .constexpr_ = specifiers.constexpr_.kind == ConstexprKind::Constexpr,
        .maybe_unused = meaning->effects.symbol.advice.maybe_unused};
}

/* [stmt.ranged]/1: for-range-declaration = *begin: the variable `name` of
   type `type` (a placeholder in it deduced from `element`), initialized
   with `element` */
Analysed<Variable>
VariableRules::initialized_variable(const NamedDeclaration &declared,
                                    Expression element)
{
    Type type = declared.type;
    if (declared.placeholder || type.as_deduced_class()) {
        auto deduced = PlaceholderRules(context).deduced_type(
            declared.at, declared.name, type, element);
        if (!deduced)
            return deduced.failure();
        if (Checked kept =
                alias_not_kept(declared.at, deduced->completed, element);
            !kept)
            return kept.failure();
        type = deduced->completed;
    }
    if (declared.constexpr_ && !type.as_reference())
        type = context.qualified(type, {.const_ = true});
    if (Checked made = TemplateRules(context).complete(type); !made)
        return made.failure();
    if (!type.is_complete() && !type.is_instantiation_dependent())
        return incomplete_variable_type(context, declared.at, type);
    Variable variable =
        context.declare_variable(declared.at, declared.name, type,
                                 {.duration = StorageDuration::Automatic,
                                  .constexpr_ = declared.constexpr_,
                                  .internal = false,
                                  .defined = true});
    if (declared.maybe_unused)
        context.reference(variable);
    context.local_declared(variable);
    if (auto destroyed = type.as_class())
        if (Checked checked = AccessRules(context).destructor_accessible(
                declared.at, *destroyed, AccessRules::Destroyed::Variable);
            !checked)
            return checked.failure();
    InitializationRules initialization(
        context, {.kind = InitializedEntity::Kind::Variable,
                  .written = declared.id,
                  .place = declared.at});
    auto value = initialization.copy_initialize(type, element);
    if (!value)
        return value.failure();
    if (Checked checked =
            initialization.check_constexpr(declared.at, variable, *value);
        !checked)
        return checked.failure();
    context.initialize_variable(variable, *value);
    return variable;
}

} // namespace cplusplus::sema2
