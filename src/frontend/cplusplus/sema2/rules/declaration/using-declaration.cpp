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
 * namespace's or a block's members; a class's (a base's members,
 * inheriting constructors) are not analysed yet.
 */

#include "declarations.h"
#include "../basic/qualified-lookup.h"
#include "../template/templates.h"
#include "../../syntax/syntax.h"

namespace cplusplus::sema2
{

Checked DeclarationRules::using_declaration(UsingDeclaration written)
{
    if (written.attribute_specifier_seq())
        return context.not_yet(written.attribute_specifier_seq(),
                               "namespace.udecl",
                               "an attribute of a using-declaration");
    ScratchFrame<UsingDeclarator> declarators(context.scratch);
    if (syntax::using_declarators(written, &declarators))
        return context.not_yet(written, "temp.variadic",
                               "a pack expansion in a using-declarator-list");
    if (declarators.empty())
        return context.not_yet(written, "namespace.udecl",
                               "this using-declaration");
    /* (each using-declarator a recovery point of its own) */
    Checked result = done;
    for (UsingDeclarator d : declarators) {
        if (Checked declared =
                using_declarator(d, syntax::using_declarator_typename(d));
            !declared)
            result = declared;
    }
    return result;
}

Checked DeclarationRules::using_declarator(UsingDeclarator written,
                                           bool typename_)
{
    SyntaxElement id = written.identifier();
    if (!id)
        return context.not_yet(written, "namespace.udecl",
                               "a using-declarator of an operator, "
                               "conversion or template-id");
    auto region =
        nested_name_specifier(context, written.nested_name_specifier());
    if (!region)
        return region.failure();
    Name name = context.name(id);
    auto found = QualifiedNameRules(context).lookup(*region, name, id);
    if (!found)
        return found.failure();
    /* [namespace.udecl]/1: the unqualified-id names a member of the
       nominated region (clang's words) */
    if (found->empty()) {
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
        if (auto introduced = introduce(context.location(id), target);
            !introduced)
            return introduced.failure();
    }
    return done;
}

/* [namespace.udecl]/1: `target` introduced in the current scope */
Analysed<Optional<Declaration>> DeclarationRules::introduce(Location id,
                                                            Declaration target)
{
    LookupResult here = context.declarations_here(target.name());
    for (auto entry = here.begin(); entry != here.end(); ++entry) {
        Declaration earlier = *entry;
        /* [namespace.udecl]/9: "A using-declaration is a declaration and
           can therefore be used repeatedly where (and only where) multiple
           declarations are allowed": the same entity again */
        if (earlier == target)
            return Optional<Declaration>();
        /* [basic.scope.declarative]/4: a class's or enumeration's name
           beside a variable's or function's (the class name hidden,
           [basic.scope.hiding]/2) is not analysed yet */
        bool target_type = target.as_class() || target.as_enumeration();
        bool earlier_type = earlier.as_class() || earlier.as_enumeration();
        if (target_type != earlier_type)
            return context.not_yet(id, "namespace.udecl",
                                   "a class or enumeration and a variable "
                                   "or function of one name");
        auto function = target.as_function();
        auto other = earlier.as_function();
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
