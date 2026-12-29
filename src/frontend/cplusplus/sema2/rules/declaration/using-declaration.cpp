/*
 * [namespace.udecl]: using-declarations outside a class.
 *
 *     using-declaration:
 *         using using-declarator-list ;
 *     using-declarator:
 *         typename_opt nested-name-specifier unqualified-id
 *
 * [namespace.udecl]/1: "Each using-declarator in a using-declaration
 * introduces a set of declarations into the declarative region in which
 * the using-declaration appears."  The old analysis's rules
 * (sema/declaration/using-declaration.cpp) come across here for a
 * namespace's or a block's members; a class's are
 * rules/class/member-using.cpp.
 */
module;

#include <array>
#include <stdint.h>

module cplusplus;

import :internal;
import :rules_declaration;
import :rules_module;
import :rules_basic;
import :rules_template;
import :syntax;

extern "C++" {

namespace cplusplus::sema2
{

void using_attribute_extension(Context &context, SyntaxElement written)
{
    if (written && syntax::lists_standard_attribute(written))
        context.extension_warning(context.location(written),
                                  "cxx-attribute-extension",
                                  "ISO C++ does not allow an attribute list "
                                  "to appear here");
}

Checked UsingRules::using_declaration(UsingDeclaration written)
{
    using_attribute_extension(context,
                              syntax::using_leading_attributes(written));
    /* (of each using-declarator) */
    AttributeEffects leading;
    leading.of_using_declarator = true;
    if (Checked checked =
            attributes(context, syntax::using_leading_attributes(written),
                       AttributeSubject::Declared, leading);
        !checked)
        return checked;
    ScratchFrame<syntax::ListedUsing> declarators(context.scratch);
    syntax::using_declarators(written, &declarators);
    if (declarators.empty())
        return context.not_yet(written, "namespace.udecl",
                               "this using-declaration");
    /* (each using-declarator a recovery point of its own) */
    Checked result = done;
    for (syntax::ListedUsing listed : declarators) {
        UsingDeclarator d = listed.written;
        /* [temp.variadic]/5: no pack is named outside a template's class */
        if (listed.pack) {
            result = context.ill_formed(d, "temp.variadic",
                                        "pack expansion does not contain any "
                                        "unexpanded parameter packs");
            continue;
        }
        auto if_exists = using_if_exists(listed, leading);
        if (!if_exists) {
            result = if_exists.failure();
            continue;
        }
        if (Checked declared = using_declarator(
                d, syntax::using_declarator_typename(d), *if_exists);
            !declared)
            result = declared;
    }
    return result;
}

Analysed<bool> UsingRules::using_if_exists(const syntax::ListedUsing &listed,
                                           const AttributeEffects &leading)
{
    for (uint32_t i = 0; i < listed.attribute_count; i++)
        using_attribute_extension(context, listed.attributes[i]);
    AttributeEffects effects = leading;
    Failures failures;
    for (uint32_t i = 0; i < listed.attribute_count; i++)
        failures.add(attributes(context, listed.attributes[i],
                                AttributeSubject::Declared, effects));
    if (failures)
        return failures.failed();
    if (listed.more || !effects.asks_nothing_else() || effects.condition_count)
        return context.not_yet(listed.written, "namespace.udecl",
                               "an attribute of a using-declarator other "
                               "than using_if_exists");
    return effects.if_exists;
}

Checked UsingRules::using_declarator(UsingDeclarator written, bool typename_,
                                     bool if_exists)
{
    SyntaxElement id = written.identifier();
    if (!id)
        id = written.unqualified_id();
    /* [namespace.udecl]/7: a conversion function is a class member */
    if (id && syntax::conversion_declarator_id(id))
        return context.ill_formed(id, "namespace.udecl",
                                  "using declaration cannot refer to class "
                                  "member");
    if (!id ||
        (!id.is_identifier() && !OperatorFunctionId::accepts(id.kind()) &&
         !LiteralOperatorId::accepts(id.kind())))
        return template_id_named(written);
    auto region =
        nested_name_specifier(context, written.nested_name_specifier());
    if (!region)
        return region.failure();
    Name name = context.name(id);
    /* (in a block, what it brings is told at its use: NameLookup::tell_brought) */
    Context::Searching searching;
    if (context.watch() && context.scope().is_block())
        searching = context.searching_with({.waits = true});
    Restore<Context::Searching> searched(context.searching, searching);
    auto found = QualifiedNameRules(context).introduced(*region, name,
                                                        context.location(id));
    if (!found)
        return found.failure();
    /* [basic.scope.hiding]/2: the class or enumeration a name of the
       namespace hides is introduced with it */
    if (!found->empty() && region->kind() != QualifiedRegion::Kind::Class) {
        auto types = QualifiedNameRules(context).lookup(*region, name, id,
                                                        LookupFor::Type);
        if (!types)
            return types.failure();
        if (auto type = types->first();
            type && !(*type == *found->first()) &&
            (type->as_class() || type->as_enumeration()))
            if (auto introduced = introduce(context.location(id), *type);
                !introduced)
                return introduced.failure();
    }
    /* [namespace.udecl]/1: the unqualified-id names a member of the
       nominated region (clang's words) */
    if (found->empty()) {
        /* [ext:clang_using_declarator_attributes]: with using_if_exists a
           using-declarator that names nothing is ignored */
        if (if_exists) {
            auto introduced = unresolved_introduced(context.location(id), name);
            if (!introduced)
                return introduced.failure();
            return done;
        }
        if (region->kind() == QualifiedRegion::Kind::Global)
            return context.ill_formed(id, "namespace.udecl",
                                      "no member named '{}' in the global "
                                      "namespace",
                                      name);
        if (region->kind() == QualifiedRegion::Kind::Namespace)
            return context.ill_formed(id, "namespace.udecl",
                                      "no member named '{}' in namespace "
                                      "'{}'",
                                      name, *region->members().owner());
        return context.ill_formed(id, "namespace.udecl",
                                  "no member named '{}' in '{}'", name,
                                  *region->members().owner());
    }
    /* [namespace.udecl]/7: "A using-declaration that names a class member
       other than an enumerator shall be a member-declaration." */
    if (region->kind() == QualifiedRegion::Kind::Class &&
        !found->first()->as_enumerator())
        return context.ill_formed(id, "namespace.udecl",
                                  "using declaration cannot refer to class "
                                  "member");
    for (Declaration target : *found) {
        /* [namespace.udecl]/3's note: "a using-declaration cannot name a
           namespace" (clang's words) */
        if (target.as_namespace()) {
            Failed failed = context.ill_formed(
                id, "namespace.udecl",
                "using declaration cannot refer to a namespace");
            context.note(context.location(written.nested_name_specifier()),
                         "did you mean 'using namespace'?");
            return failed;
        }
        /* [namespace.udecl]/10: "If a using-declarator uses the keyword
           typename and specifies a dependent name ([temp.dep.type]), the
           name introduced by the using-declaration is treated as a
           typedef-name"; one that names no type (clang's words) */
        bool type = target.as_class() || target.as_enumeration() ||
                    target.as_type_alias();
        if (typename_ && !type) {
            Failed failed = context.ill_formed(
                id, "namespace.udecl", "'typename' keyword used on a non-type");
            context.note(target.where(), "target of using declaration");
            return failed;
        }
        if (Checked exported = ModuleRules(context).exported_target(id, target);
            !exported)
            return exported.failure();
        if (auto introduced = introduce(context.location(id), target);
            !introduced)
            return introduced.failure();
    }
    return done;
}

/* a using_if_exists using-declarator that names nothing still declares its
   name, beside no other declaration of it */
Analysed<Optional<Declaration>> UsingRules::unresolved_introduced(Location at,
                                                                  Name name)
{
    LookupResult here = context.declarations_here(name);
    if (auto earlier = here.first()) {
        if (earlier->kind() == DeclarationKind::UnresolvedUsing)
            return Optional<Declaration>();
        Failed failed = context.ill_formed(
            at, "namespace.udecl",
            "target of using declaration conflicts with declaration already "
            "in scope");
        context.note(earlier->where(), "conflicting declaration");
        return failed;
    }
    return Optional<Declaration>(context.declare_unresolved_using(at, name));
}

Failed UsingRules::template_id_named(UsingDeclarator written)
{
    return context.ill_formed(written, "namespace.udecl",
                              "using declaration cannot refer to a template "
                              "specialization");
}

/* [namespace.udecl]/1: `target` introduced in the current scope */
Analysed<Optional<Declaration>> UsingRules::introduce(Location id,
                                                      Declaration target)
{
    LookupResult here = context.declarations_here(target.name());
    /* (a class or enumeration another name of the scope hides) */
    if (target.as_class() || target.as_enumeration())
        if (auto hidden = context.scope().class_or_enumeration(target.name())) {
            Declaration earlier = LookupEntry(*hidden).target();
            if (!(earlier == target)) {
                Failed failed = context.ill_formed(
                    id, "namespace.udecl",
                    "target of using declaration conflicts with declaration "
                    "already in scope");
                context.note(target.where(), "target of using declaration");
                context.note(earlier.where(), "conflicting declaration");
                return failed;
            }
            context.export_again(*hidden);
            return Optional<Declaration>();
        }
    for (auto entry = here.begin(); entry != here.end(); ++entry) {
        Declaration earlier = *entry;
        /* [namespace.udecl]/9: "A using-declaration is a declaration and
           can therefore be used repeatedly where (and only where) multiple
           declarations are allowed": the same entity again */
        if (earlier == target || NameLookup::same_entity(earlier, target)) {
            context.declared_again(entry.entry().introduction(), id);
            context.export_again(entry.entry().introduction());
            return Optional<Declaration>();
        }
        if (earlier.kind() == DeclarationKind::UnresolvedUsing &&
            target.kind() == DeclarationKind::UnresolvedUsing)
            return Optional<Declaration>();
        /* [basic.scope.hiding]/2: a class's or enumeration's name beside a
           variable's, function's or enumerator's is hidden by it */
        if (NameLookup::hides(target, earlier) ||
            NameLookup::hides(earlier, target))
            continue;
        auto function = target.as_function();
        auto other = earlier.as_function();
        /* [temp.dep]: a dependent using-declaration may introduce functions
           that overload these */
        auto dependent = earlier.as_base_using();
        auto overloads = target.as_template();
        if (dependent && !dependent->typename_ &&
            (function || (overloads &&
                          overloads->templated() == DeclarationKind::Function)))
            continue;
        /* two using-declarations may introduce functions of one signature:
           a call of them is ambiguous */
        if (entry.entry().is_using() && function && other)
            continue;
        /* [namespace.udecl]/14: functions of other parameter-type-lists
           overload one another */
        if (function && other &&
            !(function->parameters() == other->parameters()))
            continue;
        /* ([class.conv.fct]/1: conversion functions of other types) */
        if (function && other && target.name().is_conversion() &&
            !(function->declared_return_type() ==
              other->declared_return_type()))
            continue;
        /* [temp.over.link]/1: a function and a function template are
           never one; two function templates are one when equivalent
           ([temp.over.link]/7) */
        auto target_template = target.as_template();
        auto earlier_template = earlier.as_template();
        bool target_function_template =
            target_template &&
            target_template->templated() == DeclarationKind::Function;
        bool earlier_function_template =
            earlier_template &&
            earlier_template->templated() == DeclarationKind::Function;
        if ((target_function_template && other) ||
            (earlier_function_template && function))
            continue;
        if (target_function_template && earlier_function_template) {
            Equivalence equivalence = TemplateRules(context).equivalent(
                *target_template, *earlier_template);
            /* (as two functions introduced, in a class) */
            if (entry.entry().is_using() && context.scope().owner() &&
                context.scope().owner()->as_class())
                continue;
            if (equivalence == Equivalence::Unknown)
                return context.not_yet(id, "temp.over.link",
                                       "a using-declaration of a function "
                                       "template whose signature has this "
                                       "dependent expression");
            if (equivalence == Equivalence::Different)
                continue;
        }
        /* (clang's words, of any other declaration of the name in the
           region) */
        Failed failed = context.ill_formed(
            id, "namespace.udecl",
            "target of using declaration conflicts with declaration already "
            "in scope");
        context.note(target.where(), "target of using declaration");
        if (entry.entry().is_using())
            context.note(entry.entry().introduction().where(),
                         "conflicting declaration");
        else
            context.note(earlier.where(), "conflicting declaration");
        return failed;
    }
    return Optional<Declaration>(context.declare_using(id, target));
}

} // namespace cplusplus::sema2

} // extern "C++"
