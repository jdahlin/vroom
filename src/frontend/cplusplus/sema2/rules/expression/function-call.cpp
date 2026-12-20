/*
 * function-call.cpp: [expr.call] Function call.
 *
 *     postfix-expression:
 *         postfix-expression ( expression-list_opt )
 */
#include "expressions.h"
#include "../basic/name-lookup.h"
#include "../class/access.h"
#include "../basic/qualified-lookup.h"
#include "../conversion/standard-conversions.h"
#include "../initialization/initialization.h"
#include "../overload/overload-resolution.h"

namespace cplusplus::sema2
{

/* [expr.post]: the postfix-expressions analysed so far */
Analysed<Expression>
ExpressionRules::postfix_operation(PostfixOperation written)
{
    if (auto call = written.call()) {
        if (call.callee().keyword() != StandardKeyword::None ||
            call.callee().extension_keyword() != ExtensionKeyword::None)
            return type_conversion(written, call.callee(), call.arguments());
        /* [expr.type.conv]/1: a simple-type-specifier followed by a
           parenthesized expression-list is a type conversion (of an
           enumeration or a typedef-name here; a class's is refused there) */
        if (call.callee().is_identifier()) {
            auto looked_up = NameLookup(context).unqualified(
                context.name(call.callee()), call.callee());
            if (!looked_up)
                return looked_up.failure();
            if (auto named = looked_up->first();
                named && (named->as_enumeration() || named->as_type_alias()))
                return type_conversion(written, call.callee(),
                                       call.arguments());
        }
        return function_call(call);
    }
    if (auto access = written.member_access())
        return member_access(access);
    if (auto cast = written.named_cast())
        return named_cast(written, cast);
    if (auto conversion = written.type_conversion()) {
        if (conversion.braced())
            return context.not_yet(written, "expr.type.conv",
                                   "a type conversion of a "
                                   "braced-init-list");
        return type_conversion(written, conversion.type(),
                               conversion.arguments());
    }
    return context.not_yet(written, "expr.post", "a postfix-expression");
}

/* [over.call.func]/1: "Of interest in [over.call.func] are only those
   function calls in which the postfix-expression ultimately contains an
   id-expression that denotes one or more functions.  Such a
   postfix-expression, perhaps nested arbitrarily deep in parentheses, has
   one of the following forms" (of them, a primary-expression that is an
   unqualified name; [basic.lookup.argdep]/1 looks up no more for one in
   parentheses).  Any other callee is [expr.call]/1's: a function lvalue or
   a prvalue of function pointer type, from sema/expression/
   postfix-expression.cpp's call */
Analysed<Expression>
ExpressionRules::function_call(PostfixOperationCall written)
{
    SyntaxElement callee = written.callee();
    SyntaxElement name_written = syntax::without_parentheses(callee);
    bool parenthesized = !(name_written == callee);

    ScratchFrame<SyntaxElement> written_arguments(context.scratch);
    syntax::expression_list_items(written.arguments(), &written_arguments);
    /* [over.call.func]/2: "In qualified function calls, the name to be
       resolved is an id-expression and is preceded by an -> or .
       operator.": the object and the member's lookup first (clang reports
       them before the arguments) */
    Optional<MemberLookup> member;
    if (!name_written.is_token() &&
        PostfixOperation::accepts(name_written.kind()))
        if (auto access = PostfixOperation(name_written).member_access()) {
            auto looked_up = member_lookup(access);
            if (!looked_up)
                return looked_up.failure();
            member = *looked_up;
        }
    ScratchFrame<Expression> arguments(context.scratch);
    if (Checked analysed = call_arguments(written_arguments, &arguments);
        !analysed)
        return analysed.failure();
    if (member) {
        bool functions = true;
        for (Declaration d : member->found)
            functions = functions && d.as_function();
        if (functions)
            return member_function_call(member->member, member->name,
                                        member->object, member->found,
                                        arguments, written_arguments,
                                        context.last_location(written.node));
        /* (a data member's value is called through: [expr.call]/1;
           its object, analysed already, is not analysed again) */
        if (!member->found.first()->as_data_member())
            return context.not_yet(member->member, "class.mem",
                                   "a call of a member other than a "
                                   "function or data member");
        auto target = member_expression(*member);
        if (!target)
            return target.failure();
        return call_through(written, *target, arguments, written_arguments);
    }

    if (name_written.is_identifier()) {
        /* [over.call.func]/3: "the name is looked up in the context of the
           function call following the normal rules for name lookup": the
           candidates are the functions it finds, in one scope */
        Name name = context.name(name_written);
        auto looked_up = NameLookup(context).unqualified(name, name_written);
        if (!looked_up)
            return looked_up.failure();
        LookupResult found = *looked_up;
        /* [basic.lookup.argdep]/3: "The set of declarations found by the
           lookup of the name is the union of X and Y": Y alone when X is
           empty */
        if (found.empty() && !parenthesized &&
            argument_dependent_functions(name, arguments))
            return named_call(name_written, name, found, true, arguments,
                              written_arguments);
        if (found.empty()) {
            /* [lex.name]/3: a reserved name is the implementation's: a
               builtin, which sema2 declares none of yet */
            if (context.is_reserved(name))
                return context.not_yet(name_written, "lex.name",
                                       "a builtin of the implementation");
            return undeclared(name_written, name);
        }
        /* [over.call.func]/3: "If the name resolves to a non-member
           function ... the function call is an ordinary unqualified
           function call": a name of functions; of an object, the call is
           through its value (below) */
        bool functions = true;
        for (Declaration d : found)
            functions = functions && (d.as_function() || d.as_template());
        /* [over.call.func]/3: "If the keyword this is in scope and refers
           to class T, or a derived class of T, then the implied object
           argument is (*this)" */
        if (functions && found.first()->as_function() &&
            found.first()->as_function()->member_of()) {
            auto object = implicit_object(name_written, *found.first());
            if (!object)
                return object.failure();
            return member_function_call(name_written, name, *object, found,
                                        arguments, written_arguments,
                                        context.last_location(written.node));
        }
        if (functions)
            return named_call(name_written, name, found, !parenthesized,
                              arguments, written_arguments);
    }
    /* [over.call.func]/3: "In unqualified function calls, the name is not
       qualified by an -> or . operator and has the more general form of a
       primary-expression.  The name is looked up in the context of the
       function call following the normal rules for name lookup in
       expressions ([basic.lookup])": a qualified-id's in the namespace it
       names ([namespace.qual]); no argument-dependent lookup follows
       ([basic.lookup.argdep]/1: "When the postfix-expression in a function
       call ([expr.call]) is an unqualified-id") */
    if (!name_written.is_token() && QualifiedId::accepts(name_written.kind())) {
        QualifiedId qualified_id(name_written);
        SyntaxElement identifier = qualified_id.identifier();
        if (identifier) {
            auto region = nested_name_specifier(
                context, qualified_id.nested_name_specifier());
            if (!region)
                return region.failure();
            Name name = context.name(identifier);
            auto found =
                QualifiedNameRules(context).lookup(*region, name, identifier);
            if (!found)
                return found.failure();
            if (found->empty())
                return not_found_in(context, identifier, *region, "member");
            if (region->kind() == QualifiedRegion::Kind::Class)
                return context.not_yet(identifier, "class.qual",
                                       "a qualified call of a member of a "
                                       "class");
            bool functions = true;
            for (Declaration d : *found)
                functions = functions && (d.as_function() || d.as_template());
            if (functions)
                return named_call(identifier, name, *found, false, arguments,
                                  written_arguments);
        }
    }
    return call_through(written, none_value, arguments, written_arguments);
}

/* [expr.call]/7: "When a function is called, each parameter shall be
   initialized with its corresponding argument": the arguments analysed,
   in order */
Checked ExpressionRules::call_arguments(
    const ScratchFrame<SyntaxElement> &written_arguments,
    ScratchFrame<Expression> *out)
{
    for (SyntaxElement argument : written_arguments) {
        if (argument.is(PreprocessingOpOrPunc::Ellipsis))
            return context.not_yet(argument, "temp.variadic",
                                   "a pack expansion");
        auto analysed = expression(argument);
        if (!analysed)
            return analysed.failure();
        /* [expr.call]/7, [conv.array]/1: an array argument is converted
           to a pointer (overload resolution compares the arguments'
           types as values; [over.ics.scs]/3: the array-to-pointer
           conversion is an Exact Match) */
        Type type = analysed->type();
        if (type.as_array()) {
            auto decayed =
                InitializationRules(context).pointer_value(*analysed);
            if (!decayed)
                return decayed.failure();
            analysed = *decayed;
            type = analysed->type();
        }
        out->append(*analysed);
    }

    return done;
}

/* [basic.lookup.argdep]/2: "If T is a class type (including unions), its
   associated entities are: the class itself; the class of which it is a
   member, if any; and its direct and indirect base classes.  Its associated
   namespaces are the innermost enclosing namespaces of its associated
   entities." (a class has no bases yet); "If T is an enumeration type, its
   associated namespace is the innermost enclosing namespace of its
   declaration"; "If T is a pointer to U or an array of U, its associated
   namespaces and entities are those associated with U."; "If T is a
   function type, its associated namespaces and entities are those
   associated with the function parameter types and those associated with
   the return type."; a fundamental type has none */
static void associated_namespaces(Type type, ScratchFrame<Scope> &out)
{
    /* (an expression's type is no reference, [expr.type]/1, but a
       function type's parameter or return type may be: its entities are
       those of the type referred to) */
    if (auto reference = type.as_reference()) {
        associated_namespaces(reference->referred(), out);
        return;
    }
    if (auto pointer = type.as_pointer()) {
        associated_namespaces(pointer->pointee(), out);
        return;
    }
    if (auto array = type.as_array()) {
        associated_namespaces(array->element(), out);
        return;
    }
    if (auto function = type.as_function_type()) {
        for (Type parameter : function->parameter_types())
            associated_namespaces(parameter, out);
        associated_namespaces(function->return_type(), out);
        return;
    }
    Optional<Declaration> declared;
    if (auto class_ = type.as_class())
        declared = *class_;
    else if (auto enumeration = type.as_enumeration())
        declared = *enumeration;
    if (!declared)
        return;
    Scope region = declared->scope();
    while (region.kind() != ScopeKind::Namespace)
        region = *region.enclosing();
    NameLookup::associated_namespace(region, out);
}

/* [basic.lookup.argdep]/3: "Let X be the lookup set produced by
   unqualified lookup ([basic.lookup.unqual]) and let Y be the lookup set
   produced by argument dependent lookup (defined as follows).  If X
   contains ... a block-scope function declaration that is not a
   using-declaration ... then Y is empty.  Otherwise Y is the set of
   declarations found in the namespaces associated with the argument types
   as described below.  The set of declarations found by the lookup of the
   name is the union of X and Y."  (X holds no class member and only
   functions here: named_call's caller saw to it.)  /4: "Any
   using-directives in N are ignored." and "All names except those of
   (possibly overloaded) functions and function templates are ignored." */
static bool block_scope_declaration(LookupResult found)
{
    bool block = false;
    for (Declaration d : found)
        block = block || d.scope().is_block();
    return block;
}

/* whether argument-dependent lookup of `name` finds a function */
bool ExpressionRules::argument_dependent_functions(
    Name name, const ScratchFrame<Expression> &arguments)
{
    ScratchFrame<Scope> namespaces(context.scratch);
    for (Expression argument : arguments)
        associated_namespaces(argument.type(), namespaces);
    bool function = false;
    for (Scope region : namespaces)
        for (Declaration d : context.lookup_in(region, name))
            function = function || d.as_function() || d.as_template();
    return function;
}

/* (a function is a member of one namespace, and each namespace is in the
   set once: only X's declarations can be found twice) */
Checked ExpressionRules::argument_dependent_lookup(
    SyntaxElement callee, Name name, LookupResult found,
    const ScratchFrame<Scope> &namespaces, OverloadResolution &resolution)
{
    for (Scope region : namespaces) {
        for (Declaration d : context.lookup_in(region, name)) {
            if (!d.as_function() && !d.as_template())
                continue;
            bool seen = false;
            for (Declaration earlier : found)
                seen = seen || earlier == d;
            if (seen)
                continue;
            if (d.as_template())
                return context.not_yet(callee, "temp.over",
                                       "a call of a function template");
            resolution.consider(*d.as_function());
        }
    }
    return done;
}

/* [over.call.func]/3: a call of the functions `found` names */
Analysed<Expression>
ExpressionRules::named_call(SyntaxElement callee, Name name, LookupResult found,
                            bool argument_dependent,
                            const ScratchFrame<Expression> &arguments,
                            const ScratchFrame<SyntaxElement> &written)
{
    /* (the associated namespaces first: the scratch frames are a stack) */
    ScratchFrame<Scope> namespaces(context.scratch);
    if (argument_dependent && !block_scope_declaration(found))
        for (Expression argument : arguments)
            associated_namespaces(argument.type(), namespaces);
    OverloadResolution resolution(context, context.location(callee), name,
                                  arguments);
    for (Declaration d : found) {
        if (d.as_template())
            return context.not_yet(callee, "temp.over",
                                   "a call of a function template");
        resolution.consider(*d.as_function());
    }
    auto added =
        argument_dependent_lookup(callee, name, found, namespaces, resolution);
    if (!added)
        return added.failure();
    auto best = resolution.best_viable_function();
    if (!best)
        return best.failure();
    /* [expr.const]/13: "An expression or conversion is an immediate
       invocation if it is a potentially-evaluated explicit or implicit
       invocation of an immediate function" */
    if (best->constexpr_kind() == ConstexprKind::Consteval)
        return context.not_yet(callee, "expr.const", "an immediate invocation");
    ScratchFrame<Type> parameters(context.scratch);
    for (Parameter parameter : best->parameters())
        parameters.append(parameter.type);
    ScratchFrame<Expression> converted(context.scratch);
    auto passed =
        pass_arguments(callee, parameters, arguments, written, &converted);
    if (!passed)
        return passed.failure();
    return context.call(context.location(callee), *best, converted);
}

/* [expr.call]/2: "For a call to a non-static member function, the postfix
   expression shall be an implicit ([class.mfct.non-static],
   [class.static]) or explicit class member access ([expr.ref]) whose
   id-expression is a function member name, or a pointer-to-member
   expression ([expr.mptr.oper]) selecting a function member; the call is
   as a member of the class object referred to by the object expression."
   The candidates are the member functions `found`, the
   implied object argument `object` ([over.call.func]/2); the call passes
   the object's address as `this` ([class.this]/1) */
Analysed<Expression> ExpressionRules::member_function_call(
    SyntaxElement callee, Name name, Expression object, LookupResult found,
    const ScratchFrame<Expression> &arguments,
    const ScratchFrame<SyntaxElement> &written, Location closing)
{
    /* (a prvalue object is materialized first, [conv.rval]/1: not lowered
       yet) */
    if (object.category() == ValueCategory::Prvalue)
        return context.not_yet(callee, "class.temporary",
                               "a member function called for a prvalue");
    OverloadResolution resolution(context, context.location(callee), name,
                                  arguments);
    resolution.implied_object(object);
    resolution.written(closing, written);
    for (Declaration d : found)
        resolution.consider(*d.as_function());
    auto best = resolution.best_viable_function();
    if (!best)
        return best.failure();
    if (Checked checked = AccessRules(context).accessible(callee, *best);
        !checked)
        return checked.failure();
    if (best->constexpr_kind() == ConstexprKind::Consteval)
        return context.not_yet(callee, "expr.const", "an immediate invocation");
    ScratchFrame<Type> parameters(context.scratch);
    for (Parameter parameter : best->parameters())
        parameters.append(parameter.type);
    ScratchFrame<Expression> converted(context.scratch);
    auto passed =
        pass_arguments(callee, parameters, arguments, written, &converted);
    if (!passed)
        return passed.failure();
    Expression pointer = context.address_of(object.where(), object,
                                            context.pointer_to(object.type()));
    return context.member_call(context.location(callee), *best, pointer,
                               converted);
}

/* [expr.call]/1: "For a call to a non-member function or to a static
   member function, the postfix expression shall be either an lvalue that
   refers to a function (in which case the function-to-pointer standard
   conversion is suppressed on the postfix expression), or a prvalue of
   function pointer type" */
Analysed<Expression>
ExpressionRules::call_through(PostfixOperationCall call,
                              Optional<Expression> analysed,
                              const ScratchFrame<Expression> &arguments,
                              const ScratchFrame<SyntaxElement> &written)
{
    SyntaxElement callee = call.callee();
    if (!analysed) {
        auto target = expression(callee);
        if (!target)
            return target.failure();
        return call_through(call, *target, arguments, written);
    }
    Expression target = *analysed;
    Type type = target.type();
    /* [over.call.object]: an object of class type is called by its
       operator() or a surrogate call function */
    if (type.as_class())
        return context.not_yet(callee, "over.call.object",
                               "a call of an object of class type");
    auto pointer = InitializationRules(context).pointer_value(target);
    if (!pointer)
        return pointer.failure();
    auto to = pointer->type().as_pointer();
    Optional<FunctionType> function;
    if (to)
        function = to->pointee().as_function_type();
    if (!function)
        return context.ill_formed(
            call.parenthesis(), "expr.call",
            "called object type '{}' is not a function or function pointer",
            type);
    /* [over.match.viable]/2 of its one function: "enough parameters to
       agree in number with the arguments in the list" */
    ScratchFrame<Type> parameters(context.scratch);
    for (Type parameter : function->parameter_types())
        parameters.append(parameter);
    if (Checked counted = OverloadResolution::count_matches(
            context, context.last_location(call.node), written,
            parameters.size(), function->is_variadic(), none_value);
        !counted)
        return counted.failure();
    ScratchFrame<Expression> converted(context.scratch);
    auto passed =
        pass_arguments(callee, parameters, arguments, written, &converted);
    if (!passed)
        return passed.failure();
    return context.call_through(context.location(callee), *pointer, converted);
}

/* [expr.call]/7: "When a function is called, each parameter ([dcl.fct])
   is initialized ([dcl.init], [class.copy.ctor]) with its corresponding
   argument"; /12: the rest through the ellipsis: "The lvalue-to-rvalue
   ([conv.lval]), array-to-pointer ([conv.array]), and function-to-pointer
   ([conv.func]) standard conversions are performed on the argument
   expression", then the integral promotion */
Analysed<bool>
ExpressionRules::pass_arguments(SyntaxElement callee,
                                const ScratchFrame<Type> &parameters,
                                const ScratchFrame<Expression> &arguments,
                                const ScratchFrame<SyntaxElement> &written,
                                ScratchFrame<Expression> *converted)
{
    InitializationRules initialization(
        context,
        {.kind = InitializedEntity::Kind::Argument, .written = callee});
    uint32_t at = 0;
    for (; at < parameters.size(); at++) {
        auto value =
            initialization.copy_initialize(parameters[at], arguments[at]);
        if (!value)
            return value.failure();
        converted->append(*value);
    }
    ConversionRules conversions(context);
    for (; at < arguments.size(); at++) {
        Expression argument = arguments[at];
        Type type = argument.type();
        if (!type.is_arithmetic() && !type.as_pointer() && !type.as_array() &&
            !type.as_function_type())
            return context.not_yet(written[at], "expr.call",
                                   "passing this type through an ellipsis");
        auto value = initialization.pointer_value(argument);
        if (!value)
            return value.failure();
        auto promoted = conversions.promote(*value);
        if (!promoted)
            return promoted.failure();
        converted->append(*promoted);
    }
    return true;
}

} // namespace cplusplus::sema2
