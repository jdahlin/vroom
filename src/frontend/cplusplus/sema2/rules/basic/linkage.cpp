/*
 * linkage.cpp: [basic.link] Program and linkage: types without linkage, and
 * the used entities that this translation unit must define.
 */
#include "linkage.h"

namespace cplusplus::sema2
{

/* the class or enumeration a type names, through pointers and references */
static Optional<Declaration> named_type(Type type)
{
    while (true) {
        if (auto pointer = type.as_pointer()) {
            type = pointer->pointee();
            continue;
        }
        if (auto reference = type.as_reference()) {
            type = reference->referred();
            continue;
        }
        break;
    }
    if (auto enumeration = type.as_enumeration())
        return Declaration(*enumeration);
    if (auto class_ = type.as_class())
        return Declaration(*class_);
    return none_value;
}

/* an unnamed class or enumeration that no typedef names for linkage
   ([abi:closure-types]: a closure type of an inline function or variable is
   the same one in every translation unit) */
static bool is_unnamed(Type type)
{
    auto named = named_type(type);
    if (!named || !(named->name() == Name(0)))
        return false;
    if (auto c = named->as_class(); c && c->is_closure())
        return !Context::closure_numbered(*c->closure());
    auto local = named->local_type();
    /* (one that is a class's member has the class's) */
    if (!local)
        return named->scope().kind() != ScopeKind::Class;
    auto function = local->scope().function();
    return !function ||
           (!function->is_inline() && !function->specialization() &&
            !function->instantiated_from());
}

static bool is_internal(Type type)
{
    auto named = named_type(type);
    return named && named->has_internal_linkage();
}

bool LinkageRules::has_unnamed_type(Type returns, ParameterList parameters)
{
    bool unnamed = is_unnamed(returns);
    for (Parameter parameter : parameters)
        unnamed = unnamed || is_unnamed(parameter.type);
    return unnamed;
}

void LinkageRules::declared(Function function)
{
    Type returns = function.declared_return_type();
    bool unnamed = has_unnamed_type(returns, function.parameters());
    bool internal = is_internal(returns);
    for (Parameter parameter : function.parameters())
        internal = internal || is_internal(parameter.type);
    if (!unnamed && !internal)
        return;
    if (!Declaration(function).has_c_language_linkage())
        context.without_linkage.append(function.index());
    if (unnamed)
        Declaration(function).mark_internal(context);
}

void LinkageRules::computed(Function used)
{
    auto specialization = used.specialization();
    if (!specialization)
        return;
    for (TemplateArgument argument : specialization->arguments()) {
        if (argument.kind != TemplateArgumentKind::Type)
            continue;
        auto named = named_type(context.bound_type(argument.type));
        while (named) {
            if (auto c = named->as_class();
                c && c->name() == Name(0) && !c->is_closure())
                context.linkage_computed.append(c->index());
            named = named->scope().owner();
        }
    }
}

Checked LinkageRules::named_by_typedef(Class of)
{
    bool computed = false;
    for (DeclarationIndex one : context.linkage_computed)
        computed = computed || one == of.index();
    if (!computed)
        return done;
    /* P1766R1: not a class C could have declared */
    bool c_compatible = of.bases().empty();
    for (Declaration member : of.members())
        if (auto function = member.as_function();
            function && !function->is_implicit())
            c_compatible = false;
    if (c_compatible)
        return context.ill_formed(
            of.where(), "dcl.typedef",
            "unsupported: anonymous type given name for linkage purposes by "
            "typedef declaration after its linkage was computed; add a tag "
            "name here to establish linkage prior to definition");
    return context.ill_formed(
        of.where(), "dcl.typedef",
        "anonymous non-C-compatible type given name for linkage purposes by "
        "typedef declaration after its linkage was computed; add a tag name "
        "here to establish linkage prior to definition");
}

void LinkageRules::use(Declaration used, Location at)
{
    if (context.within.unevaluated || context.nesting.discarded ||
        context.scope().is_templated() || used.is_defined())
        return;
    if (auto function = used.as_function();
        function &&
        (function->is_implicit() || function->is_defaulted() ||
         function->is_deleted() || function->is_pure() ||
         function->specialization() || function->instantiated_from()))
        return;
    if (auto variable = used.as_variable();
        variable &&
        (variable->specialization() || variable->instantiated_from()))
        return;
    context.undefined_uses.append({.entity = used.index(), .at = at});
}

/* (clang's words, once for each entity, at its declaration) */
void LinkageRules::undefined(Declaration entity, Location at,
                             bool without_linkage)
{
    bool function = entity.as_function().has_value();
    if (without_linkage)
        (void)context.ill_formed(
            entity.where(), "basic.link",
            "function '{}' is used but not defined in this translation unit, "
            "and cannot be defined in any other translation unit because its "
            "type does not have linkage",
            entity);
    else if (function && entity.has_internal_linkage())
        context.warning(entity.where(), "undefined-internal",
                        "function '{}' has internal linkage but is not defined",
                        entity);
    else if (entity.has_internal_linkage())
        context.warning(entity.where(), "undefined-internal",
                        "variable '{}' has internal linkage but is not defined",
                        entity);
    else if (function)
        context.warning(entity.where(), "undefined-inline",
                        "inline function '{}' is not defined", entity);
    else
        (void)context.ill_formed(entity.where(), "dcl.inline",
                                 "inline variable '{}' is not defined", entity);
    context.note(at, "used here");
}

/* [basic.def.odr]/10: "Every program shall contain exactly one definition of
   every non-inline function or variable that is odr-used in that program
   outside of a discarded statement; no diagnostic required." */
void LinkageRules::check_used()
{
    /* (after an error the definition may be one that was not made) */
    if (context.errors())
        return;
    for (uint32_t i = 0; i < context.undefined_uses.size(); i++) {
        Context::UndefinedUse use = context.undefined_uses[i];
        Declaration entity = context.declaration(use.entity);
        bool earlier = false;
        for (uint32_t j = 0; j < i; j++)
            earlier = earlier || context.undefined_uses[j].entity == use.entity;
        if (earlier || entity.is_defined())
            continue;
        bool without_linkage = false;
        for (DeclarationIndex one : context.without_linkage)
            without_linkage = without_linkage || one == use.entity;
        bool inline_ = false;
        if (auto function = entity.as_function())
            inline_ = function->is_inline();
        if (auto variable = entity.as_variable())
            inline_ = variable->is_inline();
        if (without_linkage || inline_ || entity.has_internal_linkage())
            undefined(entity, use.at, without_linkage);
    }
}

} // namespace cplusplus::sema2
