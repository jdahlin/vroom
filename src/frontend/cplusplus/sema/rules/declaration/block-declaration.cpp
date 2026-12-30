/*
 * block-declaration.cpp: [basic.link]/6: a function or an extern variable
 * declared in a block.
 *
 * "The name of a function declared in block scope and the name of a variable
 * declared by a block scope extern declaration have linkage.  If there is a
 * visible declaration of an entity with linkage having the same name and
 * type, ignoring entities declared outside the innermost enclosing namespace
 * scope, the block scope declaration declares that same entity and receives
 * the linkage of the previous declaration."; /7: "When a block scope
 * declaration of an entity with linkage is not found to refer to some other
 * declaration, then that entity is a member of the innermost enclosing
 * namespace.  However such a declaration does not introduce the member name
 * in its namespace scope."
 */
module;

module cplusplus;

import :internal;
import :rules_basic;
import :rules_declaration;

extern "C++" {

namespace cplusplus::sema
{

static Scope innermost_namespace(Scope region)
{
    while (region.kind() != ScopeKind::Namespace)
        region = *region.enclosing();
    return region;
}

/* the name of `entity` introduced in the block; [basic.scope.declarative]/4:
   another entity's name there */
static Checked block_name(Context &context, Location id, Declaration entity)
{
    LookupResult here = context.declarations_here(entity.name());
    for (auto entry = here.begin(); entry != here.end(); ++entry) {
        Declaration earlier = *entry;
        if (earlier == entity)
            return done;
        auto introduced = earlier.as_function();
        auto declared = entity.as_function();
        if (entry.entry().is_using() && introduced && declared &&
            introduced->parameters() == declared->parameters() &&
            !(earlier.has_c_language_linkage() &&
              entity.has_c_language_linkage()))
            return using_conflict(context, id, entry.entry());
        if (earlier.as_function() && entity.as_function())
            continue;
        if (NameLookup::hides(entity, earlier))
            continue;
        Failed failed = context.ill_formed(
            id, "basic.scope.declarative",
            "redefinition of '{}' as different kind of symbol", entity.name());
        context.note(earlier.where(), "previous definition is here");
        return failed;
    }
    context.declare_in_block(id, entity);
    return done;
}

Optional<Function> FunctionRules::earlier_function(Scope target, Name name,
                                                   ParameterList parameters)
{
    Optional<Function> earlier;
    for (Declaration previous : context.declared_in(target, name))
        if (auto function = previous.as_function();
            function && function->parameters() == parameters)
            earlier = function;
    /* (a template's own, which each instantiation declares again, is found
       in its block alone; a friend declaration's scope is its class, whose
       members it does not declare again) */
    LookupResult here = context.declarations_here(name);
    if (context.scope().kind() != ScopeKind::Class)
        for (auto entry = here.begin(); entry != here.end(); ++entry)
            if (auto function = (*entry).as_function();
                function && !entry.entry().is_using() &&
                function->parameters() == parameters)
                earlier = function;
    if (!earlier)
        earlier = context.hidden_friend(target, name, parameters);
    return earlier;
}

static const char *constexpr_spelling(ConstexprKind kind)
{
    switch (kind) {
    case ConstexprKind::Constexpr:
        return "constexpr";
    case ConstexprKind::Consteval:
        return "consteval";
    default:
        return "non-constexpr";
    }
}

Checked same_constexpr(Context &context, SyntaxElement id, Function earlier,
                       ConstexprKind written)
{
    return same_constexpr(context, context.location(id), earlier, written);
}

Checked same_constexpr(Context &context, Location at, Function earlier,
                       ConstexprKind written)
{
    ConstexprKind before = earlier.constexpr_kind();
    /* (a defaulted default constructor, by what it calls:
       [dcl.fct.def.default]/3) */
    if (auto of = earlier.object_class();
        before == ConstexprKind::None && of && earlier.is_constructor() &&
        earlier.is_defaulted() && earlier.parameters().empty() &&
        of->is_defined() && of->has_constexpr_default_constructor())
        before = ConstexprKind::Constexpr;
    if (before == written)
        return done;
    Failed failed = context.ill_formed(
        at, "dcl.constexpr", "{} declaration of '{}' follows {} declaration",
        constexpr_spelling(written), Declaration(earlier),
        constexpr_spelling(before));
    context.note(earlier.where(), "previous declaration is here");
    return failed;
}

Checked FunctionRules::redeclares(SyntaxElement id, Function earlier,
                                  Type returns, ParameterList parameters,
                                  ConstexprKind constexpr_)
{
    if (Checked same = LinkageRules(context).redeclared(id, earlier); !same)
        return same;
    /* [over.load]/2.1: "Function declarations that differ only in the
       return type ... cannot be overloaded" (of a deduced one, the type
       written) */
    if (!(earlier.declared_return_type() == returns)) {
        Failed failed = context.ill_formed(
            id, "over.load",
            "functions that differ only in their return type cannot be "
            "overloaded");
        context.note(earlier.where(), "previous declaration is here");
        return failed;
    }
    if (Checked same = same_constexpr(context, id, earlier, constexpr_); !same)
        return same;
    /* [basic.link]/11: the types of its declarations are identical */
    return same_exception_specification(id, earlier, parameters);
}

/* [temp.dep.type]/9: whether the function's type is dependent */
bool FunctionRules::has_dependent_type(Function function)
{
    bool dependent = function.declared_return_type().is_dependent();
    for (Parameter parameter : function.parameters())
        dependent = dependent || parameter.type.is_dependent();
    return dependent;
}

/* whether a declaration of the current block is `function`'s */
bool FunctionRules::declared_here(Function function) const
{
    bool found = false;
    LookupResult here = context.declarations_here(function.name());
    for (auto entry = here.begin(); entry != here.end(); ++entry)
        found = found ||
                (*entry == Declaration(function) && !entry.entry().is_using());
    return found;
}

/* [temp.res]/8: whether a block-scope declaration of the type `type` in a
   template is compared with the earlier one of type `earlier` in each
   instantiation alone */
static bool compared_later(Type earlier, Type type)
{
    return (type.is_dependent() || earlier.is_dependent()) && earlier != type;
}

Analysed<Function>
FunctionRules::block_function(const DeclaratorMeaning &meaning, Type returns,
                              const DeclSpecifiers &specifiers)
{
    SyntaxElement id = meaning.id;
    if (specifiers.inline_)
        return context.ill_formed(specifiers.inline_, "dcl.inline",
                                  "inline declaration of '{}' not allowed in "
                                  "block scope",
                                  context.name(id));
    if (meaning.parameters.object_cv.any())
        return context.ill_formed(meaning.object_cv_written, "dcl.fct",
                                  "non-member function cannot have '{}' "
                                  "qualifier",
                                  cv_spelling(meaning.parameters.object_cv));
    ParameterList parameters = context.parameter_list(meaning.parameters);
    bool defaulted = false;
    for (Parameter parameter : parameters)
        defaulted = defaulted || parameter.has_default;
    /* (default arguments of a template's body are its pattern's alone: each
       instantiation makes its own) */
    bool pattern = defaulted && context.scope().is_templated();
    Scope target = innermost_namespace(context.scope());
    Name name = rules.declared_name(meaning);
    Optional<Function> earlier = earlier_function(target, name, parameters);
    if (pattern && earlier && !declared_here(*earlier))
        earlier = none_value;
    if (earlier && compared_later(earlier->declared_return_type(), returns))
        earlier = none_value;
    bool first = !earlier;
    if (first)
        earlier = context.declare_hidden_function(
            target, context.location(id), name, returns, meaning.parameters,
            specifiers.constexpr_.kind);
    if (first) {
        LinkageRules(context).declared(*earlier);
        if (Checked checked = alloca_declared(meaning, *earlier); !checked)
            return checked.failure();
    }
    if (first && pattern)
        Function(*earlier).mark_befriended_pattern(context);
    if (!first)
        if (Checked same = redeclares(id, *earlier, returns, parameters,
                                      specifiers.constexpr_.kind);
            !same)
            return same.failure();
    if (!pattern && !declared_here(*earlier))
        context.hide_default_arguments(*earlier, !first);
    if (Checked merged =
            merge_default_arguments(context, *earlier, meaning.parameters);
        !merged)
        return merged.failure();
    if (Checked introduced =
            block_name(context, context.location(id), *earlier);
        !introduced)
        return introduced.failure();
    if (context.scope().is_templated() &&
        (pattern || has_dependent_type(*earlier)))
        context.block_functions.append(earlier->index());
    return *earlier;
}

Analysed<Function>
FunctionRules::instantiated_block_function(Function pattern, Type returns,
                                           const FunctionParameters &made)
{
    Location at = pattern.where();
    ParameterList parameters = context.parameter_list(made);
    Scope target = innermost_namespace(context.scope());
    Optional<Function> function =
        earlier_function(target, pattern.name(), parameters);
    if (function && compared_later(function->declared_return_type(), returns))
        function = none_value;
    /* [over.load]/2.1 */
    if (function && !(function->return_type() == returns))
        return context.ill_formed(at, "over.load",
                                  "functions that differ only in their "
                                  "return type cannot be overloaded");
    bool first = !function;
    if (first)
        function =
            context.declare_hidden_function(target, at, pattern.name(), returns,
                                            made, pattern.constexpr_kind());
    /* [dcl.fct.default]/4 */
    if (!declared_here(*function))
        context.hide_default_arguments(*function, !first);
    if (Checked merged = add_default_arguments(context, *function, made);
        !merged)
        return merged.failure();
    if (Checked introduced = block_name(context, at, *function); !introduced)
        return introduced.failure();
    return *function;
}

Analysed<Variable>
VariableRules::block_variable(SyntaxElement id, Type type,
                              const DeclSpecifiers &specifiers)
{
    Name name = context.name(id);
    Scope target = innermost_namespace(context.scope());
    if (Checked checked = rules.parameter_not_redeclared(id); !checked)
        return checked.failure();
    if (type.is_void())
        return incomplete_variable(id, type);
    Optional<Variable> earlier;
    if (auto previous = context.declared_in(target, name).first())
        earlier = previous->as_variable();
    if (!earlier)
        earlier = context.hidden_variable(target, name);
    if (earlier && compared_later(earlier->type(), type)) {
        /* (in one block it is one name) */
        if (auto here = context.scope().find(name);
            here && *here == Declaration(*earlier))
            return *earlier;
        earlier = none_value;
    }
    if (earlier) {
        if (Checked checked = thread_redeclared(specifiers, id, *earlier);
            !checked)
            return checked.failure();
        auto again =
            variable_redeclaration(id, *earlier, type, false, false, false);
        if (!again)
            return again;
    } else {
        earlier = context.declare_hidden_variable(
            target, context.location(id), name, type,
            {.duration = StorageDuration::Static,
             .constexpr_ = false,
             .internal = false,
             .defined = false,
             .inline_ = false,
             .thread_ = specifiers.thread_storage()});
    }
    if (auto array = type.as_array(); array && !array->is_variable())
        context.block_arrays.append({.scope = context.scope(),
                                     .variable = *earlier,
                                     .bounded = array->has_bound()});
    if (Checked introduced =
            block_name(context, context.location(id), *earlier);
        !introduced)
        return introduced.failure();
    if (context.scope().is_templated() && type.is_dependent())
        context.block_functions.append(earlier->index());
    return *earlier;
}

Analysed<Variable> VariableRules::instantiated_block_variable(Variable pattern,
                                                              Type type)
{
    Location at = pattern.where();
    Name name = pattern.name();
    Scope target = innermost_namespace(context.scope());
    Optional<Variable> variable;
    if (auto previous = context.declared_in(target, name).first())
        variable = previous->as_variable();
    if (!variable)
        variable = context.hidden_variable(target, name);
    if (variable && compared_later(variable->type(), type))
        variable = none_value;
    /* [basic.link]/11 */
    if (variable && variable->type() != type &&
        !differ_in_bound(variable->type(), type))
        return context.ill_formed(at, "basic.link",
                                  "a variable redeclared with another type");
    if (!variable)
        variable = context.declare_hidden_variable(
            target, at, name, type,
            {.duration = StorageDuration::Static,
             .constexpr_ = false,
             .internal = false,
             .defined = false,
             .inline_ = false,
             .thread_ = pattern.thread_storage()});
    if (Checked introduced = block_name(context, at, *variable); !introduced)
        return introduced.failure();
    return *variable;
}

} // namespace cplusplus::sema

} // extern "C++"
