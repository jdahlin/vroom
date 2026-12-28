/*
 * coroutine-definition.cpp: [dcl.fct.def.coroutine] Coroutine definitions:
 * the promise type of the function a co_await, co_yield or co_return makes
 * a coroutine, and what its replaced body (/5) calls on the promise.
 *
 * The body itself is not rebuilt: a function marked a coroutine keeps the
 * statements written, and what is evaluated around them is kept beside it
 * (Context::CoroutineParts).  A template's coroutine has no promise: each
 * instantiation looks its own up.
 */
#include "coroutine-definition.h"

#include "../../context/exception-specification.h"
#include "../../context/expression-nodes.h"
#include "../../context/statement-nodes.h"
#include "../basic/allocation-functions.h"
#include "../basic/usual-deallocation.h"
#include "../basic/qualified-lookup.h"
#include "../class/member-lookup.h"
#include "../expression/expressions.h"
#include "../initialization/initialization.h"
#include "../overload/candidate-functions.h"
#include "../overload/overload-resolution.h"
#include "../template/templates.h"

#include <array>

namespace cplusplus::sema2
{

Checked CoroutineRules::start()
{
    Context::Coroutine &coroutine = context.coroutine;
    if (coroutine.promise || coroutine.templated)
        return done;
    if (coroutine.failed)
        return *coroutine.failed;
    /* (/5 evaluates what the promise is asked, wherever the keyword is) */
    Restore<bool> discarded(context.nesting.discarded, false);
    Restore<uint32_t> unevaluated(context.within.unevaluated, 0);
    coroutine.keyword = keyword;
    coroutine.at = at;
    Function function = *context.enclosing_function();
    Checked made = make(function);
    if (!made) {
        coroutine.failed = made.failure();
        return made;
    }
    /* ([impl.clang]: the body is analysed whatever these lack) */
    if (coroutine.promise)
        if (Checked suspended = CoroutineRules(context, definition(function))
                                    .suspend_points(function);
            !suspended)
            coroutine.failed = suspended.failure();
    return done;
}

/* where the function is defined: an explicit specialization of a template
   not where its template is */
Location CoroutineRules::definition(Function function) const
{
    return context.coroutine.definition.value_or(function.where());
}

/* the functions that shall not be coroutines, with clang's words for each */
Checked CoroutineRules::allowed(Function function)
{
    struct Forbidden {
        const char *subclause;
        const char *what;
    };
    Optional<Forbidden> forbidden;
    Name name = Declaration(function).name();
    if (name == context.name_of("main") && function.scope().is_global())
        /* "The function main shall not be a coroutine" */
        forbidden = Forbidden{.subclause = "basic.start.main",
                              .what = "the 'main' function"};
    else if (function.is_constructor())
        /* [class.ctor]/3 */
        forbidden =
            Forbidden{.subclause = "class.ctor", .what = "a constructor"};
    else if (name.is_destructor())
        /* [class.dtor]/14 */
        forbidden =
            Forbidden{.subclause = "class.dtor", .what = "a destructor"};
    else if (function.constexpr_kind() == ConstexprKind::Consteval)
        forbidden = Forbidden{.subclause = "dcl.constexpr",
                              .what = "a consteval function"};
    else if (function.constexpr_kind() == ConstexprKind::Constexpr &&
             !(context.active_lambda() && !context.active_lambda()->constexpr_))
        /* [dcl.constexpr]/3.2 */
        forbidden = Forbidden{.subclause = "dcl.constexpr",
                              .what = "a constexpr function"};
    else if (function.declared_return_type().has_placeholder() &&
             !function.is_templated())
        /* [dcl.spec.auto]/15 ([impl.clang]: of a template, once
           instantiated) */
        forbidden = Forbidden{.subclause = "dcl.spec.auto",
                              .what = "a function with a deduced return type"};
    else if (function.parameters().variadic())
        /* /1: "The parameter-declaration-clause of the coroutine shall not
           terminate with an ellipsis that is not part of a
           parameter-declaration." */
        forbidden = Forbidden{.subclause = "dcl.fct.def.coroutine",
                              .what = "a varargs function"};
    if (!forbidden)
        return done;
    return context.ill_formed(at, forbidden->subclause,
                              "'{}' cannot be used in {}", keyword,
                              forbidden->what);
}

Analysed<Optional<Declaration>>
CoroutineRules::library_declaration(const char *name)
{
    ReachableNames reachable(context);
    auto library =
        context.lookup_in(context.global_scope(), context.name_of("std"))
            .first();
    if (!library || !library->as_namespace())
        return Optional<Declaration>();
    auto found = QualifiedNameRules(context).lookup(
        QualifiedRegion::of_namespace(*library->as_namespace()),
        context.name_of(name), at);
    if (!found)
        return found.failure();
    return found->first();
}

Analysed<Optional<Template>> CoroutineRules::library_template(const char *name)
{
    auto found = library_declaration(name);
    if (!found)
        return found.failure();
    if (!*found)
        return Optional<Template>();
    auto made = (**found).as_template();
    if (made && made->templated() != DeclarationKind::Class)
        made = none_value;
    return made;
}

/* /3: "The promise type of a coroutine is std::coroutine_traits<R, P1, ...,
   Pn>::promise_type, where R is the return type of the function, and P1 ...
   Pn are the sequence of types of the function parameters, preceded by the
   type of the implicit object parameter ([over.match.funcs]) if the
   coroutine is a non-static member function.  The promise type shall be a
   class type." */
Analysed<Class> CoroutineRules::promise_type(Function function)
{
    Location where = definition(function);
    auto traits = library_template("coroutine_traits");
    if (!traits)
        return traits.failure();
    if (!*traits)
        return context.ill_formed(at, "dcl.fct.def.coroutine",
                                  "std::coroutine_traits type was not found; "
                                  "include <coroutine> before defining a "
                                  "coroutine");
    /* (kept outside the scratch: an instantiation reads them) */
    OwnedArray<TemplateArgument> arguments;
    arguments.append(TemplateArgument::of_type(function.return_type()));
    ScratchFrame<Expression> values(context.scratch);
    parameter_values(function, &values);
    uint32_t object = values.size() - function.parameters().size();
    if (object > 0)
        /* ([over.match.funcs]/4: an rvalue reference for one declared with
           the && ref-qualifier) */
        arguments.append(TemplateArgument::of_type(
            context.reference_to(values[0].type(), function.ref_qualifier() !=
                                                       RefQualifier::Rvalue)));
    for (Parameter parameter : function.parameters())
        arguments.append(TemplateArgument::of_type(parameter.type));
    Template of = **traits;
    TemplateRules templates(context);
    {
        ScratchFrame<TemplateArgument> made(context.scratch);
        for (TemplateArgument argument : arguments)
            made.append(argument);
        auto fits = templates.arranged(of, made, where);
        if (!fits)
            return fits.failure();
        arguments.truncate(0);
        for (TemplateArgument argument : made)
            arguments.append(argument);
        if (!*fits)
            arguments.truncate(0);
    }
    if (arguments.empty())
        return context.ill_formed(where, "dcl.fct.def.coroutine",
                                  "this function cannot be a coroutine: "
                                  "std::coroutine_traits takes no such "
                                  "arguments");
    auto specialization = templates.class_specialization(
        of, {arguments.data(), arguments.size()}, where);
    if (!specialization)
        return specialization.failure();
    Type specialized = Type::of_class(*specialization);
    if (Checked complete = templates.complete(specialized); !complete)
        return complete.failure();
    if (!specialized.is_complete())
        return context.ill_formed(at, "dcl.fct.def.coroutine",
                                  "this function cannot be a coroutine: "
                                  "missing definition of specialization '{}'",
                                  specialized);
    auto found = MemberLookupRules(context).lookup(
        *specialization, context.name_of("promise_type"), where);
    if (!found)
        return found.failure();
    auto member = found->found.first();
    if (!member)
        return context.ill_formed(where, "dcl.fct.def.coroutine",
                                  "this function cannot be a coroutine: '{}' "
                                  "has no member named 'promise_type'",
                                  specialized);
    Optional<Type> promise;
    if (auto alias = member->as_type_alias())
        promise = *alias;
    else if (auto nested = member->as_class())
        promise = Type::of_class(*nested);
    if (!promise || !promise->as_class())
        return context.ill_formed(where, "dcl.fct.def.coroutine",
                                  "this function cannot be a coroutine: "
                                  "'{}::promise_type' is not a class",
                                  specialized);
    if (Checked complete = templates.complete(*promise); !complete)
        return complete.failure();
    if (!promise->is_complete())
        return context.ill_formed(where, "dcl.fct.def.coroutine",
                                  "this function cannot be a coroutine: '{}' "
                                  "is an incomplete type",
                                  *promise);
    return *promise->as_class();
}

/* [expr.await]/3: "h is an object of type std::coroutine_handle<P>" */
Analysed<Class> CoroutineRules::handle_type()
{
    if (context.coroutine.handle)
        return *context.coroutine.handle;
    Class promise = *context.coroutine.promise;
    auto of = library_template("coroutine_handle");
    if (!of)
        return of.failure();
    if (!*of)
        return context.ill_formed(at, "expr.await",
                                  "std::coroutine_handle type was not found; "
                                  "include <coroutine> before defining a "
                                  "coroutine");
    OwnedArray<TemplateArgument> arguments;
    arguments.append(TemplateArgument::of_type(Type::of_class(promise)));
    TemplateRules templates(context);
    auto handle = templates.class_specialization(
        **of, {arguments.data(), arguments.size()}, at);
    if (!handle)
        return handle.failure();
    if (Checked complete = templates.complete(*handle); !complete)
        return complete.failure();
    /* [impl.clang]: the handle is made by its from_address */
    Type type = Type::of_class(*handle);
    LookupResult from_address;
    if (type.is_complete()) {
        auto found = MemberLookupRules(context).lookup(
            *handle, context.name_of("from_address"), at);
        if (!found)
            return found.failure();
        from_address = found->found;
    }
    if (from_address.empty())
        return context.ill_formed(at, "impl.clang",
                                  "std::coroutine_handle must have a member "
                                  "named 'from_address'");
    context.coroutine.handle = *handle;
    return *handle;
}

/* /4: "pi is an lvalue of type Pi, where p1 denotes *this and pi+1 denotes
   the ith function parameter for a non-static member function" */
void CoroutineRules::parameter_values(Function function,
                                      ScratchFrame<Expression> *out)
{
    if (auto of = function.object_class())
        out->append(new (context) DeclaredValue(
            at, Type::of_class(*of).qualified(function.object_qualifiers()),
            ValueCategory::Lvalue, {.kind = CoroutineValue::Kind::This}));
    uint32_t number = 0;
    for (Parameter parameter : function.parameters()) {
        Type type = parameter.type.without_reference();
        out->append(new (context) DeclaredValue(
            at, type, ValueCategory::Lvalue,
            {.kind = CoroutineValue::Kind::Parameter, .number = number++}));
    }
}

/* /13: "For a parameter of type cv T, the copy is a variable of type cv T
   with automatic storage duration that is direct-initialized from an xvalue
   of type T referring to the parameter."; /5: the promise constructed from
   p1 ... pn, "If a viable constructor is found", else from nothing */
Analysed<Expression> CoroutineRules::promise_constructed(Function function,
                                                         Class promise)
{
    Location where = definition(function);
    InitializationRules initialization(
        context, {.kind = InitializedEntity::Kind::Temporary,
                  .written = {},
                  .place = where});
    /* ([impl.clang]: the copies are made at the keyword, an instantiation's
       at the function) */
    Location copied = where;
    if (context.coroutine.definition)
        copied = at;
    uint32_t number = 0;
    Failures failed;
    for (Parameter parameter : function.parameters()) {
        context.coroutine_copies.append(none_value);
        CoroutineValue which{.kind = CoroutineValue::Kind::Parameter,
                             .number = number++};
        auto c = parameter.type.as_class();
        if (!c)
            continue;
        /* ([dcl.fct.def.general]/2: an instantiation's too) */
        if (Checked complete = TemplateRules(context).complete(*c); !complete)
            return complete.failure();
        ScratchFrame<Expression> moved(context.scratch);
        moved.append(new (context) DeclaredValue(at, parameter.type,
                                                 ValueCategory::Xvalue, which));
        /* ([impl.clang]: an xvalue of the parameter's own type, const and
           all, which is what the copy has) */
        auto copy =
            initialization.construct(SyntaxElement(), copied, *c, moved);
        failed.add(copy);
        if (copy)
            context.coroutine_copies[context.coroutine_copies.size() - 1] =
                *copy;
    }
    if (failed)
        return failed.failed();
    ScratchFrame<Expression> values(context.scratch);
    parameter_values(function, &values);
    Name constructor = Name::constructor_of(Declaration(promise).name());
    bool viable = false;
    if (!values.empty()) {
        OverloadResolution resolution(context, where, constructor, values);
        CandidateFunctions candidates(context, values);
        for (Declaration d : context.lookup_in(promise.members(), constructor))
            if (Checked considered = candidates.consider(resolution, d);
                !considered)
                return considered.failure();
        if (resolution.has_candidates()) {
            OverloadResolution::Attempt attempt(resolution);
            auto any = resolution.any_viable(attempt);
            if (!any)
                return any.failure();
            viable = *any;
        }
    }
    ScratchFrame<Expression> none(context.scratch);
    if (viable)
        return initialization.construct(SyntaxElement(), where, promise,
                                        values);
    return initialization.value_initialize(Type::of_class(promise), where);
}

/* /9, /12: the promise's own operator new or operator delete, called with
   `first` or, when none is viable for these, with `second`: `chosen` (none:
   the promise type declares none, a global one serves) */
Checked CoroutineRules::storage_function(Class promise, bool delete_,
                                         const ScratchFrame<Expression> &first,
                                         const ScratchFrame<Expression> &second,
                                         Optional<Function> *chosen)
{
    Name name = Name::allocation(delete_, false);
    auto found = MemberLookupRules(context).lookup(
        promise, name, definition(*context.enclosing_function()));
    if (!found)
        return found.failure();
    if (found->found.empty())
        return done;
    for (const ScratchFrame<Expression> *arguments :
         std::array{&first, &second}) {
        OverloadResolution resolution(context, at, name, *arguments);
        CandidateFunctions candidates(context, *arguments);
        for (Declaration d : found->found) {
            /* (/12: a usual deallocation function, which is no template) */
            if (delete_ && !d.as_function())
                continue;
            if (Checked considered = candidates.consider(resolution, d);
                !considered)
                return considered;
        }
        OverloadResolution::Attempt attempt(resolution);
        auto viable = resolution.any_viable(attempt);
        if (!viable)
            return viable.failure();
        if (!*viable)
            continue;
        auto best = resolution.best_viable_function(attempt);
        if (!best)
            return best.failure();
        *chosen = *best;
        return done;
    }
    Location where = definition(*context.enclosing_function());
    Type type = Type::of_class(promise);
    if (delete_)
        return context.ill_formed(where, "dcl.fct.def.coroutine",
                                  "no suitable member 'operator delete' in "
                                  "'{}'",
                                  type);
    return context.ill_formed(
        where, "dcl.fct.def.coroutine",
        "'operator new' provided by '{}' is not usable "
        "with the function signature of '{}'",
        type, Declaration(*context.enclosing_function()).name());
}

/* whether ::operator new(size_t, const std::nothrow_t &) is declared */
bool CoroutineRules::nothrow_allocation_declared()
{
    Name nothrow = context.name_of("nothrow_t");
    bool declared = false;
    for (Declaration d : context.lookup_in(context.global_scope(),
                                           Name::allocation(false, false))) {
        auto f = d.as_function();
        if (!f || f->parameters().size() != 2)
            continue;
        Type second = (*++f->parameters().begin()).type;
        second = second.without_reference();
        auto c = second.as_class();
        declared = declared || (c && Declaration(*c).name() == nothrow);
    }
    return declared;
}

/* /9: "If the lookup finds an allocation function in the scope of the
   promise type, overload resolution is performed on a function call created
   by assembling an argument list.  The first argument is the amount of space
   requested, and has type std::size_t.  The lvalues p1 ... pn are the
   succeeding arguments.  If no viable function is found
   ([over.match.viable]), overload resolution is performed again on a
   function call created by passing just the amount of space required"; /12:
   the usual deallocation function "with both a pointer parameter and a size
   parameter", else "with only a pointer parameter" */
Checked CoroutineRules::allocation(Class promise, Allocation *out)
{
    Function function = *context.enclosing_function();
    ExpressionRules expressions(context);
    ScratchFrame<SyntaxElement> no_syntax(context.scratch);
    Name new_ = Name::allocation(false, false);
    Expression size = new (context) DeclaredValue(
        at, allocation_types(context).size, ValueCategory::Prvalue,
        {.kind = CoroutineValue::Kind::Size});
    Optional<Function> allocated;
    {
        AllocationRules(context).implicit_declarations(at);
        ScratchFrame<Expression> alone(context.scratch);
        alone.append(size);
        ScratchFrame<Expression> placed(context.scratch);
        placed.append(size);
        parameter_values(function, &placed);
        if (Checked found =
                storage_function(promise, false, placed, alone, &allocated);
            !found)
            return found;
        if (allocated) {
            const ScratchFrame<Expression> *given = &placed;
            if (allocated->parameters().size() == 1 &&
                !allocated->parameters().variadic())
                given = &alone;
            /* (a base class's too) */
            auto members = MemberLookupRules(context).lookup(promise, new_, at);
            if (!members)
                return members.failure();
            auto called = expressions.named_call(SyntaxElement(), at, new_,
                                                 members->found, false, *given,
                                                 no_syntax);
            if (!called)
                return called.failure();
            out->allocated = *called;
        }
    }
    Optional<Variable> without_exceptions;
    /* /10: "if a global allocation function is selected, the ::operator
       new(size_t, nothrow_t) form is used.  The allocation function used in
       this case shall have a non-throwing noexcept-specification."; the
       promise's get_return_object_on_allocation_failure() is called */
    auto on_failure = MemberLookupRules(context).lookup(
        promise, context.name_of("get_return_object_on_allocation_failure"),
        at);
    if (!on_failure)
        return on_failure.failure();
    if (!on_failure->found.empty()) {
        ScratchFrame<Expression> none(context.scratch);
        OverloadResolution resolution(
            context, definition(function),
            context.name_of("get_return_object_on_allocation_failure"), none);
        for (Declaration d : on_failure->found) {
            auto f = d.as_function();
            if (!f || !f->is_static_member()) {
                /* ([impl.clang]: /10 calls it unqualified) */
                Failed failed = context.ill_formed(
                    d.where(), "dcl.fct.def.coroutine",
                    "'{}': 'get_return_object_on_allocation_failure()' must "
                    "be a static member function",
                    Type::of_class(promise));
                note_keyword();
                return failed;
            }
            resolution.consider(*f);
        }
        {
            OverloadResolution::Attempt attempt(resolution);
            auto called = resolution.best_viable_function(attempt);
            if (!called)
                return called.failure();
        }
        auto returned = expressions.named_call(
            SyntaxElement(), at,
            context.name_of("get_return_object_on_allocation_failure"),
            on_failure->found, false, none, no_syntax);
        if (!returned)
            return returned.failure();
        if (!function.return_type().is_void()) {
            returned = InitializationRules(
                           context, {.kind = InitializedEntity::Kind::Return,
                                     .written = {},
                                     .place = definition(function)})
                           .copy_initialize(function.return_type(), *returned);
            if (!returned)
                return returned.failure();
        }
        out->not_allocated = Statement(new (context) ReturnNode(at, *returned));
        if (allocated && !non_throwing(*allocated)) {
            Failed failed = context.ill_formed(
                allocated->where(), "dcl.fct.def.coroutine",
                "'operator new' is required to have a non-throwing noexcept "
                "specification when the promise type declares "
                "'get_return_object_on_allocation_failure()'");
            note_keyword();
            return failed;
        }
        auto nothrow = library_declaration("nothrow");
        if (!nothrow)
            return nothrow.failure();
        if (!allocated && !*nothrow)
            return context.ill_formed(
                definition(function), "dcl.fct.def.coroutine",
                "std::nothrow was not found; include <new> before defining a "
                "coroutine which uses "
                "get_return_object_on_allocation_failure()");
        if (!allocated && !nothrow_allocation_declared())
            return context.ill_formed(
                definition(function), "dcl.fct.def.coroutine",
                "unable to find '::operator new(size_t, nothrow_t)' for "
                "'{}'",
                Declaration(function).name());
        if (!allocated)
            without_exceptions = (**nothrow).as_variable();
    }
    if (!allocated) {
        ScratchFrame<Expression> requested(context.scratch);
        requested.append(size);
        if (without_exceptions)
            requested.append(new (context)
                                 VariableName(at, *without_exceptions));
        auto called = expressions.named_call(
            SyntaxElement(), at, new_,
            context.lookup_in(context.global_scope(), new_), false, requested,
            no_syntax);
        if (!called)
            return called.failure();
        out->allocated = *called;
    }
    ScratchFrame<Expression> pointer(context.scratch);
    pointer.append(new (context) DeclaredValue(
        at, context.pointer_to(Type::fundamental(FundamentalType::Void)),
        ValueCategory::Prvalue));
    ScratchFrame<Expression> sized(context.scratch);
    sized.append(pointer[0]);
    sized.append(size);
    if (Checked found =
            storage_function(promise, true, sized, pointer, &out->released);
        !found)
        return found;
    if (!out->released) {
        auto usual = AllocationRules(context).usual({.sized = true}, at);
        if (!usual)
            return usual.failure();
        out->released = *usual;
    } else if (Checked defined = TemplateRules(context).define(*out->released);
               !defined)
        return defined;
    out->released_by.sized = out->released->parameters().size() == 2;
    return done;
}

/* /15: "The expression co_await promise.final_suspend() shall not be
   potentially-throwing ([except.spec])." */
Checked CoroutineRules::final_suspend_throws(Function function,
                                             Expression awaited)
{
    /* ([impl.clang]: the arguments of the calls aside) */
    bool throws = false;
    uint32_t part = 0;
    for (Expression e : awaited.operands()) {
        /* (the handle's address: of the call seen before) */
        if (part == 4)
            break;
        Optional<Function> suspends;
        if (part++ == 2 && (e.kind() == ExpressionKind::Call ||
                            e.kind() == ExpressionKind::MemberCall))
            suspends = e.called();
        if (suspends)
            throws = throws || !suspends->parameters().non_throwing();
        else
            throws = throws || potentially_throwing(e);
    }
    if (!throws)
        return done;
    return context.ill_formed(definition(function), "dcl.fct.def.coroutine",
                              "the expression 'co_await "
                              "__promise.final_suspend()' is required to be "
                              "non-throwing");
}

void CoroutineRules::note_keyword()
{
    context.note(*context.coroutine.at,
                 "function is a coroutine due to use of '{}' here",
                 context.coroutine.keyword);
}

/* ([impl.clang]: that of a templated function whose own type is not
   dependent is known where the template is defined) */
bool CoroutineRules::has_dependent_promise(Function function)
{
    if (auto of = function.object_class();
        of &&
        ExpressionRules::associates_current_instantiation(Type::of_class(*of)))
        return true;
    for (Parameter parameter : function.parameters())
        if (parameter.type.is_dependent() ||
            ExpressionRules::associates_current_instantiation(parameter.type))
            return true;
    return function.return_type().is_dependent() ||
           function.declared_return_type().has_placeholder();
}

Checked CoroutineRules::make(Function function)
{
    if (Checked checked = allowed(function); !checked)
        return checked;
    Context::Coroutine &coroutine = context.coroutine;
    /* [temp.res]/8 */
    bool templated = function.is_templated();
    if (!templated || !has_dependent_promise(function)) {
        auto promise = promise_type(function);
        if (!promise)
            return promise.failure();
        coroutine.first_copy = context.coroutine_copies.size();
        auto constructed = promise_constructed(function, *promise);
        if (!constructed)
            return constructed.failure();
        coroutine.constructed = *constructed;
        coroutine.promise = *promise;
    }
    coroutine.templated = templated;
    return done;
}

/* /5: the initial and the final suspend point */
Checked CoroutineRules::suspend_points(Function function)
{
    ScratchFrame<Expression> none(context.scratch);
    for (bool last : std::array{false, true}) {
        const char *point = "initial_suspend";
        const char *which = "initial";
        if (last) {
            point = "final_suspend";
            which = "final";
        }
        auto suspended = required_call(promise_object(), point, none,
                                       "dcl.fct.def.coroutine");
        if (!suspended)
            return suspended.failure();
        auto made = awaited(*suspended);
        if (!made) {
            context.note(at,
                         "call to '{}' implicitly required by the {} suspend "
                         "point",
                         point, which);
            note_keyword();
            return made.failure();
        }
        if (last) {
            context.coroutine.final = *made;
            return final_suspend_throws(function, *made);
        }
        context.coroutine.initial = *made;
    }
    return done;
}

Checked CoroutineRules::parts(Function function)
{
    Context::Coroutine &coroutine = context.coroutine;
    Class promise = *coroutine.promise;
    ScratchFrame<Expression> none(context.scratch);
    /* /5: promise.unhandled_exception() in its handler ([impl.clang]: its
       error and return_void()'s are both reported) */
    Failures failed;
    Optional<Expression> unhandled;
    if (context.exceptions()) {
        auto handled =
            member_call(promise_object(), "unhandled_exception", none);
        failed.add(handled);
        if (handled && !*handled)
            failed.add(
                context.ill_formed(at, "dcl.fct.def.coroutine",
                                   "'{}' is required to declare the member "
                                   "'unhandled_exception()'",
                                   Type::of_class(promise)));
        if (handled)
            unhandled = *handled;
    }
    /* /6: "The unqualified-ids return_void and return_value are looked up
       in the scope of the promise type.  If both are found, the program is
       ill-formed." */
    MemberLookupRules members(context);
    std::array<bool, 2> found{};
    uint32_t i = 0;
    for (const char *name : std::array{"return_void", "return_value"}) {
        auto result = members.lookup(promise, context.name_of(name), at);
        if (!result)
            return result.failure();
        found[i++] = !result->found.empty();
    }
    if (found[0] && found[1])
        return context.ill_formed(at, "dcl.fct.def.coroutine",
                                  "the coroutine promise type '{}' declares "
                                  "both 'return_value' and 'return_void'",
                                  Type::of_class(promise));
    Optional<Expression> flows_off;
    if (found[0]) {
        auto called = member_call(promise_object(), "return_void", none);
        failed.add(called);
        if (called)
            flows_off = *called;
    }
    if (failed)
        return failed.failed();
    /* /7: "The expression promise.get_return_object() is used to initialize
       the glvalue result or prvalue result object of a call to a
       coroutine." */
    auto object = required_call(promise_object(), "get_return_object", none,
                                "dcl.fct.def.coroutine");
    if (!object)
        return object.failure();
    InitializationRules initialization(
        context,
        {.kind = InitializedEntity::Kind::Return, .written = {}, .place = at});
    Expression returned = *object;
    Optional<Statement> converted;
    if (Type returns = function.return_type(); !returns.is_void()) {
        /* ([impl.clang]: an object of another type is kept, and converted
           once the coroutine is first suspended) */
        bool kept = object->is_prvalue() && !object->type().is_void() &&
                    !(object->type().unqualified() == returns.unqualified());
        Expression from = *object;
        if (kept)
            from = new (context)
                DeclaredValue(at, object->type(), ValueCategory::Xvalue,
                              {.kind = CoroutineValue::Kind::ReturnObject});
        auto result = initialization.copy_initialize(returns, from);
        if (!result)
            return result.failure();
        if (kept)
            converted = Statement(new (context) ReturnNode(at, *result));
        else
            returned = *result;
    }
    Allocation storage;
    if (Checked allocated = allocation(promise, &storage); !allocated)
        return allocated;
    if (coroutine.templated)
        return done;
    context.coroutines.append({.of = function,
                               .promise = promise,
                               .constructed = *coroutine.constructed,
                               .first_copy = coroutine.first_copy,
                               .allocated = *storage.allocated,
                               .released = *storage.released,
                               .released_by = storage.released_by,
                               .not_allocated = storage.not_allocated,
                               .return_object = returned,
                               .converted = converted,
                               .initial = *coroutine.initial,
                               .final = *coroutine.final,
                               .unhandled_exception = unhandled,
                               .flows_off = flows_off});
    function.mark_coroutine(context);
    return done;
}

/* [impl.clang]: what returns a class of coro_return_type is a coroutine, a
   coro_wrapper or the promise's get_return_object() */
Checked CoroutineRules::wrapper(Context &context, Function function)
{
    auto returned = function.return_type().as_class();
    if (!returned || function.scope().is_templated() ||
        function.symbol_attributes().coroutine_wrapper)
        return done;
    bool marked =
        Declaration(*returned).symbol_attributes().coroutine_return_type;
    if (auto of = returned->specialization())
        if (auto pattern = of->of().pattern())
            marked =
                marked || pattern->symbol_attributes().coroutine_return_type;
    if (!marked ||
        (function.member_of() && function.parameters().empty() &&
         (function.name() == context.name_of("get_return_object") ||
          function.name() ==
              context.name_of("get_return_object_on_allocation_failure"))))
        return done;
    return context.ill_formed(
        function.where(), "impl.clang",
        "function returns a type '{}' marked with [[clang::coro_return_type]] "
        "but is neither a coroutine nor a coroutine wrapper; non-coroutines "
        "should be marked with [[clang::coro_wrapper]] to allow returning "
        "coroutine return type",
        function.return_type());
}

/* [stmt.return.coroutine]/1: "A coroutine shall not enclose a return
   statement ([stmt.return])."; [impl.clang]: neither the address of a label
   nor a variable length array is supported in one */
Checked CoroutineRules::finish(Context &context, Function function,
                               bool analysed)
{
    const Context::Coroutine &coroutine = context.coroutine;
    if (!coroutine.promise && !coroutine.templated) {
        if (coroutine.failed)
            return *coroutine.failed;
        if (!analysed)
            return done;
        return wrapper(context, function);
    }
    CoroutineRules rules(context,
                         coroutine.definition.value_or(function.where()));
    Failures failed;
    if (coroutine.returns) {
        Failed enclosed = context.ill_formed(
            *coroutine.returns, "stmt.return.coroutine",
            "return statement not allowed in coroutine; did you mean "
            "'co_return'?");
        rules.note_keyword();
        /* (a template is instantiated all the same, for the errors of its
           specializations, [impl.clang]) */
        if (!coroutine.templated)
            failed.add(enclosed);
    }
    for (uint32_t i = coroutine.first_label_address;
         i < context.label_addresses.size(); i++)
        failed.add(context.ill_formed(
            context.label_addresses[i], "ext:gnu_labels_as_values",
            "the GNU address of label extension is not allowed in coroutines"));
    if (auto array = coroutine.variable_length)
        failed.add(context.ill_formed(*array, "ext:clang_vla",
                                      "variable length arrays in a coroutine "
                                      "are not supported"));
    if (coroutine.failed)
        failed.add(*coroutine.failed);
    else if (coroutine.promise) {
        Restore<bool> discarded(context.nesting.discarded, false);
        Restore<uint32_t> unevaluated(context.within.unevaluated, 0);
        failed.add(rules.parts(function));
    }
    if (failed) {
        function.mark_failed_coroutine(context);
        return failed.failed();
    }
    return done;
}

} // namespace cplusplus::sema2
