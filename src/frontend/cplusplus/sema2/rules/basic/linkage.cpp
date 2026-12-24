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

/* a local class or enumeration, or an unnamed one that no typedef names for
   linkage
   ([abi:closure-types]: a closure type of an inline function or variable is
   the same one in every translation unit) */
static bool lacks_linkage(Type type)
{
    auto named = named_type(type);
    if (!named || (!(named->name() == Name(0)) && !named->local_type()))
        return false;
    if (auto c = named->as_class(); c && c->is_closure())
        return !Context::closure_numbered(*c->closure());
    auto local = named->local_type();
    /* (one that is a class's member has the class's) */
    if (!local)
        return named->scope().kind() != ScopeKind::Class;
    auto function = local->scope().function();
    if (function)
        if (auto owner = Declaration(*function).scope().owner())
            if (auto c = owner->as_class(); c && c->is_closure())
                return !Context::closure_numbered(*c->closure());
    return !function ||
           (!function->is_inline() && !function->specialization() &&
            !function->instantiated_from());
}

static bool is_unnamed(Type type)
{
    auto named = named_type(type);
    return named && named->name() == Name(0) && lacks_linkage(type);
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

/* [dcl.link]/5: "If two declarations declare functions with the same name
   and parameter-type-list to be members of the same namespace ... and the
   declarations give the names different language linkages, the program is
   ill-formed" (clang's words); one without a linkage-specification takes the
   earlier's */
Checked LinkageRules::redeclared(SyntaxElement id, Function earlier)
{
    Declaration before(earlier);
    if (before.has_internal_linkage())
        return done;
    bool c = before.has_c_language_linkage();
    if (c == context.c_linkage() || (c && !context.cxx_linkage_written()))
        return done;
    Failed failed = context.ill_formed(
        id, "dcl.link", "declaration of '{}' has a different language linkage",
        earlier.name());
    context.note(earlier.where(), "previous declaration is here");
    return failed;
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
        function && (function->is_implicit() || function->is_defaulted() ||
                     function->is_deleted() || function->is_pure() ||
                     function->instantiated_from() ||
                     (function->specialization() && !lacks_definition(used))))
        return;
    /* ([basic.def.odr]/4: a constant's value is no odr-use) */
    if (auto variable = used.as_variable();
        variable &&
        (variable->specialization() || variable->instantiated_from() ||
         (variable->is_potentially_constant() && variable->initializer())))
        return;
    context.undefined_uses.append({.entity = used.index(), .at = at});
}

/* the definition `entity`, a function template's specialization, would be
   made from was not found yet */
bool LinkageRules::lacks_definition(Declaration entity)
{
    auto function = entity.as_function();
    if (!function || !function->specialization())
        return !entity.is_defined();
    auto pattern = function->specialization()->of().origin().pattern();
    return pattern && pattern->as_function() && !pattern->is_defined() &&
           !entity.is_defined();
}

/* [basic.link]/8: the type of `entity`, or an argument it is a
   specialization for, has no linkage */
bool LinkageRules::type_without_linkage(Declaration entity)
{
    if (entity.has_c_language_linkage())
        return false;
    if (auto variable = entity.as_variable())
        return lacks_linkage(variable->type());
    auto function = entity.as_function();
    bool in_signature = false;
    if (function) {
        in_signature = lacks_linkage(function->return_type());
        for (Parameter parameter : function->parameters())
            in_signature = in_signature || lacks_linkage(parameter.type);
    }
    return function && function->specialization() &&
           !of_unnamed_class(entity) && in_signature;
}

bool LinkageRules::of_unnamed_class(Declaration entity)
{
    auto owner = entity.scope().owner();
    return owner && owner->as_class() &&
           lacks_linkage(Type::of_class(*owner->as_class()));
}

/* [impl.clang] ... only the arguments, or the class it is a member of:
   the specialization has internal linkage */
bool LinkageRules::arguments_without_linkage(Declaration entity) const
{
    auto function = entity.as_function();
    if (!function || !function->specialization())
        return false;
    bool without = of_unnamed_class(entity);
    for (TemplateArgument argument : function->specialization()->arguments())
        without = without || (argument.kind == TemplateArgumentKind::Type &&
                              lacks_linkage(context.bound_type(argument.type)));
    return without;
}

/* (clang's words, once for each entity, at its declaration) */
void LinkageRules::undefined(Declaration entity, Location at,
                             bool without_linkage)
{
    bool function = entity.as_function().has_value();
    const char *kind = "variable";
    if (function)
        kind = "function";
    if (entity.has_internal_linkage() && !function)
        without_linkage = false;
    if (without_linkage)
        (void)context.ill_formed(
            entity.where(), "basic.link",
            "{} '{}' is used but not defined in this translation unit, "
            "and cannot be defined in any other translation unit because its "
            "type does not have linkage",
            kind, entity);
    else if (function && (entity.has_internal_linkage() ||
                          arguments_without_linkage(entity)))
        context.extension_warning(
            entity.where(), "undefined-internal",
            "function '{}' has internal linkage but is not defined", entity);
    else if (entity.has_internal_linkage())
        context.extension_warning(
            entity.where(), "undefined-internal",
            "variable '{}' has internal linkage but is not defined", entity);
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
        if (earlier || !lacks_definition(entity))
            continue;
        bool without_linkage = type_without_linkage(entity);
        for (DeclarationIndex one : context.without_linkage)
            without_linkage = without_linkage || one == use.entity;
        bool inline_ = false;
        if (auto function = entity.as_function())
            inline_ = function->is_inline() && !function->specialization();
        if (auto variable = entity.as_variable())
            inline_ = variable->is_inline();
        if (without_linkage || inline_ || entity.has_internal_linkage() ||
            arguments_without_linkage(entity))
            undefined(entity, use.at, without_linkage);
    }
}

} // namespace cplusplus::sema2
