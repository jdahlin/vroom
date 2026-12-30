/*
 * linkage.cpp: [basic.link] Program and linkage: types without linkage, and
 * the used entities that this translation unit must define.
 */
module;

module cplusplus;

import :internal;
import :rules_basic;

extern "C++" {

namespace cplusplus::sema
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
    /* (one declared internal can be defined here alone as it is) */
    if (!Declaration(function).has_c_language_linkage() &&
        !Declaration(function).has_internal_linkage())
        Declaration(function).mark_without_linkage(context);
    if (unnamed)
        Declaration(function).mark_internal(context);
}

/* [dcl.link]/6: "If two declarations declare functions with the same name
   and parameter-type-list to be members of the same namespace ... and the
   declarations give the names different language linkages, the program is
   ill-formed" (clang's words); one without a linkage-specification takes the
   earlier's */
Checked LinkageRules::redeclared(SyntaxElement id, Function earlier)
{
    Declaration before(earlier);
    context.declared_again(before, context.location(id));
    /* (/5: "A C language linkage is ignored in determining the language
       linkage of the names of class members", in or outside the class) */
    bool c = before.has_c_language_linkage();
    if (before.has_internal_linkage() || c)
        context.altered_by_first(before);
    if (before.has_internal_linkage() ||
        before.scope().kind() == ScopeKind::Class)
        return done;
    if (c == context.c_linkage() || (c && !context.cxx_linkage_written()))
        return done;
    Failed failed = context.ill_formed(
        id, "dcl.link", "declaration of '{}' has a different language linkage",
        earlier.name());
    context.note(earlier.where(), "previous declaration is here");
    return failed;
}

/* the declarations of `name` in the other namespaces that are, or are to be
   checked against, an entity with C language linkage */
static void c_candidates(const Context &context, Name name,
                         ScratchFrame<Declaration> &found)
{
    Scope global = context.global_scope();
    bool in_global = context.scope() == global;
    if (context.scope().kind() != ScopeKind::Namespace ||
        (!in_global && !context.c_linkage()))
        return;
    if (!in_global)
        for (Declaration d : context.declared_in(global, name))
            found.append(d);
    for (DeclarationIndex i : context.namespaced_c)
        if (Declaration d = context.declaration(i);
            d.name() == name && !(d.scope() == context.scope()))
            found.append(d);
}

/* [dcl.link]/6: "Two declarations for a function with C language linkage
   with the same function name (ignoring the namespace names that qualify
   it) that appear in different namespace scopes refer to the same function"; "An
   entity with C language linkage shall not be declared with the same name as
   a variable in global scope, unless both declarations denote the same
   entity" */
Checked LinkageRules::c_conflict(SyntaxElement id, Name name, bool function)
{
    ScratchFrame<Declaration> found(context.scratch);
    c_candidates(context, name, found);
    for (Declaration d : found) {
        bool other_function = d.as_function().has_value();
        if ((!other_function && !d.as_variable()) || d.has_internal_linkage() ||
            (function && other_function))
            continue;
        bool both = context.c_linkage() && d.has_c_language_linkage();
        if (both && function == other_function)
            continue;
        Optional<Failed> failed;
        if (both)
            failed = context.ill_formed(
                id, "dcl.link",
                "redefinition of '{}' as different kind of symbol", name);
        else if (context.c_linkage())
            failed = context.ill_formed(
                id, "dcl.link",
                "declaration of '{}' with C language linkage conflicts with "
                "declaration in global scope",
                name);
        else
            failed = context.ill_formed(
                id, "dcl.link",
                "declaration of '{}' in global scope conflicts with "
                "declaration with C language linkage",
                name);
        context.note(d.where(), "previous declaration is here");
        return *failed;
    }
    return done;
}

void LinkageRules::c_declared(Declaration made)
{
    if (context.c_linkage() && context.scope().kind() == ScopeKind::Namespace &&
        !(context.scope() == context.global_scope()) &&
        !made.has_internal_linkage())
        context.namespaced_c.append(made.index());
}

Checked LinkageRules::c_redefinition(SyntaxElement id, Declaration made)
{
    if (!made.has_c_language_linkage() || made.has_internal_linkage())
        return done;
    bool function = made.as_function().has_value();
    ScratchFrame<Declaration> found(context.scratch);
    c_candidates(context, made.name(), found);
    for (Declaration d : found) {
        if (d.as_function().has_value() != function ||
            !d.has_c_language_linkage() || d.has_internal_linkage() ||
            !d.is_defined())
            continue;
        Failed failed = context.ill_formed(id, "basic.def.odr",
                                           "redefinition of '{}'", made.name());
        context.note(d.where(), "previous definition is here");
        return failed;
    }
    return done;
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
    /* (the walk up the scopes last: most of what is used is defined) */
    if (context.within.unevaluated || context.nesting.discarded ||
        used.is_defined() || context.scope().is_templated())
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
    context.used_undefined(used, at);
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
    /* (a function declared internal is one, whatever its type is of) */
    if (entity.has_internal_linkage() &&
        !(function && entity.is_without_linkage()))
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
    for (Context::UndefinedUse use : context.undefined_uses) {
        Declaration entity = context.declaration(use.entity);
        if (!lacks_definition(entity))
            continue;
        bool without_linkage =
            entity.is_without_linkage() || type_without_linkage(entity);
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

} // namespace cplusplus::sema

} // extern "C++"
