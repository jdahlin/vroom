/*
 * coroutine-definition.cpp: [dcl.fct.def.coroutine] Coroutine definitions:
 * the promise type of the function a co_await, co_yield or co_return makes
 * a coroutine, and what its replaced body (/5) calls on the promise.
 *
 * The body itself is not rebuilt: a function marked a coroutine keeps the
 * statements written, and lowering refuses it.  A template's coroutine has
 * no promise: each instantiation looks its own up.
 */
#include "coroutine-definition.h"

#include "../../context/exception-specification.h"
#include "../../context/expression-nodes.h"
#include "../basic/usual-deallocation.h"
#include "../basic/qualified-lookup.h"
#include "../class/member-lookup.h"
#include "../expression/expressions.h"
#include "../initialization/initialization.h"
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
    Checked made = make(*context.enclosing_function());
    if (!made) {
        coroutine.promise = none_value;
        coroutine.failed = made.failure();
    }
    return made;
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
    else if (function.declared_return_type().has_placeholder())
        /* [dcl.spec.auto]/15 */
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
    Location where = function.where();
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
        arguments.append(TemplateArgument::of_type(
            context.reference_to(values[0].type(), true)));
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
Analysed<Class> CoroutineRules::handle_type(Class promise)
{
    auto of = library_template("coroutine_handle");
    if (!of)
        return of.failure();
    if (!*of)
        return context.ill_formed(at, "expr.await",
                                  "you need to include <coroutine> before "
                                  "defining a coroutine");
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
            ValueCategory::Lvalue));
    for (Parameter parameter : function.parameters()) {
        Type type = parameter.type.without_reference();
        out->append(new (context)
                        DeclaredValue(at, type, ValueCategory::Lvalue));
    }
}

/* /13: "For a parameter of type cv T, the copy is a variable of type cv T
   with automatic storage duration that is direct-initialized from an xvalue
   of type T referring to the parameter."; /5: the promise constructed from
   p1 ... pn, "If a viable constructor is found", else from nothing */
Checked CoroutineRules::promise_constructed(Function function, Class promise)
{
    Location where = function.where();
    InitializationRules initialization(
        context, {.kind = InitializedEntity::Kind::Temporary,
                  .written = {},
                  .place = where});
    for (Parameter parameter : function.parameters()) {
        auto c = parameter.type.as_class();
        if (!c)
            continue;
        ScratchFrame<Expression> moved(context.scratch);
        moved.append(new (context) DeclaredValue(
            at, parameter.type.unqualified(), ValueCategory::Xvalue));
        auto copy = initialization.construct(SyntaxElement(), where, *c, moved);
        if (!copy)
            return copy.failure();
    }
    ScratchFrame<Expression> values(context.scratch);
    parameter_values(function, &values);
    Name constructor = Name::constructor_of(Declaration(promise).name());
    bool viable = false;
    if (!values.empty()) {
        OverloadResolution resolution(context, where, constructor, values);
        TemplateRules templates(context);
        for (Declaration d :
             context.lookup_in(promise.members(), constructor)) {
            auto candidate = d.as_function();
            if (auto from = d.as_template()) {
                auto made = templates.call_candidate(*from, values);
                if (!made)
                    return made.failure();
                candidate = *made;
            }
            if (candidate)
                resolution.consider(*candidate);
        }
        if (resolution.has_candidates()) {
            OverloadResolution::Attempt attempt(resolution);
            auto any = resolution.any_viable(attempt);
            if (!any)
                return any.failure();
            viable = *any;
        }
    }
    ScratchFrame<Expression> none(context.scratch);
    Analysed<Expression> made = Failed{Failure::Diagnosed};
    if (viable)
        made =
            initialization.construct(SyntaxElement(), where, promise, values);
    else
        made = initialization.value_initialize(Type::of_class(promise), where);
    if (!made)
        return made.failure();
    return done;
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
        promise, name, context.enclosing_function()->where());
    if (!found)
        return found.failure();
    if (found->found.empty())
        return done;
    for (Declaration d : found->found)
        if (!d.as_function())
            return context.not_yet(at, "dcl.fct.def.coroutine",
                                   "a promise type's allocation function "
                                   "template");
    for (const ScratchFrame<Expression> *arguments :
         std::array{&first, &second}) {
        OverloadResolution resolution(context, at, name, *arguments);
        for (Declaration d : found->found)
            resolution.consider(*d.as_function());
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
    Location where = context.enclosing_function()->where();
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
Checked CoroutineRules::allocation(Class promise)
{
    Function function = *context.enclosing_function();
    Expression size = new (context) DeclaredValue(
        at, allocation_types(context).size, ValueCategory::Prvalue);
    Optional<Function> allocated;
    {
        ScratchFrame<Expression> alone(context.scratch);
        alone.append(size);
        ScratchFrame<Expression> placed(context.scratch);
        placed.append(size);
        parameter_values(function, &placed);
        if (Checked found =
                storage_function(promise, false, placed, alone, &allocated);
            !found)
            return found;
    }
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
            context, function.where(),
            context.name_of("get_return_object_on_allocation_failure"), none);
        for (Declaration d : on_failure->found) {
            auto f = d.as_function();
            if (!f || !f->is_static_member())
                return context.not_yet(
                    d.where(), "dcl.fct.def.coroutine",
                    "a get_return_object_on_allocation_failure that is no "
                    "static member function");
            resolution.consider(*f);
        }
        {
            OverloadResolution::Attempt attempt(resolution);
            auto called = resolution.best_viable_function(attempt);
            if (!called)
                return called.failure();
        }
        if (allocated && !non_throwing(*allocated)) {
            Failed failed = context.ill_formed(
                allocated->where(), "dcl.fct.def.coroutine",
                "'operator new' is required to have a non-throwing noexcept "
                "specification when the promise type declares "
                "'get_return_object_on_allocation_failure()'");
            context.note(at,
                         "function is a coroutine due to use of "
                         "'{}' here",
                         keyword);
            return failed;
        }
        auto nothrow = library_declaration("nothrow");
        if (!nothrow)
            return nothrow.failure();
        if (!allocated && !*nothrow)
            return context.ill_formed(
                function.where(), "dcl.fct.def.coroutine",
                "std::nothrow was not found; include <new> before defining a "
                "coroutine which uses "
                "get_return_object_on_allocation_failure()");
        if (!allocated && !nothrow_allocation_declared())
            return context.ill_formed(
                function.where(), "dcl.fct.def.coroutine",
                "unable to find '::operator new(size_t, nothrow_t)' for "
                "'{}'",
                Declaration(function).name());
    }
    ScratchFrame<Expression> pointer(context.scratch);
    pointer.append(new (context) DeclaredValue(
        at, context.pointer_to(Type::fundamental(FundamentalType::Void)),
        ValueCategory::Prvalue));
    ScratchFrame<Expression> sized(context.scratch);
    sized.append(pointer[0]);
    sized.append(size);
    Optional<Function> released;
    return storage_function(promise, true, sized, pointer, &released);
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
    return context.ill_formed(function.where(), "dcl.fct.def.coroutine",
                              "the expression 'co_await "
                              "__promise.final_suspend()' is required to be "
                              "non-throwing");
}

Checked CoroutineRules::make(Function function)
{
    if (Checked checked = allowed(function); !checked)
        return checked;
    /* [stmt.return.coroutine]/1 */
    if (auto before = context.coroutine.returns) {
        Failed failed = context.ill_formed(
            *before, "stmt.return.coroutine",
            "return statement not allowed in coroutine; did you mean "
            "'co_return'?");
        context.note(at, "function is a coroutine due to use of '{}' here",
                     keyword);
        return failed;
    }
    /* [temp.res]/8 */
    if (function.is_templated()) {
        context.coroutine.templated = true;
        return done;
    }
    auto promise = promise_type(function);
    if (!promise)
        return promise.failure();
    auto handle = handle_type(*promise);
    if (!handle)
        return handle.failure();
    if (Checked constructed = promise_constructed(function, *promise);
        !constructed)
        return constructed;
    context.coroutine.promise = *promise;
    context.coroutine.handle = *handle;
    if (Checked allocated = allocation(*promise); !allocated)
        return allocated;
    /* /6: "The unqualified-ids return_void and return_value are looked up
       in the scope of the promise type.  If both are found, the program is
       ill-formed." */
    MemberLookupRules members(context);
    std::array<bool, 2> found{};
    uint32_t i = 0;
    for (const char *name : std::array{"return_void", "return_value"}) {
        auto result = members.lookup(*promise, context.name_of(name), at);
        if (!result)
            return result.failure();
        found[i++] = !result->found.empty();
    }
    if (found[0] && found[1])
        return context.ill_formed(function.where(), "dcl.fct.def.coroutine",
                                  "the coroutine promise type '{}' declares "
                                  "both 'return_value' and 'return_void'",
                                  Type::of_class(*promise));
    /* /7: "The expression promise.get_return_object() is used to initialize
       the glvalue result or prvalue result object of a call to a
       coroutine." */
    ScratchFrame<Expression> none(context.scratch);
    auto object = required_call(promise_object(), "get_return_object", none,
                                "dcl.fct.def.coroutine");
    if (!object)
        return object.failure();
    InitializationRules initialization(context,
                                       {.kind = InitializedEntity::Kind::Return,
                                        .written = {},
                                        .place = function.where()});
    if (!function.return_type().is_void()) {
        auto result =
            initialization.copy_initialize(function.return_type(), *object);
        if (!result)
            return result.failure();
    }
    /* /5: the initial and the final suspend point */
    for (const char *point : std::array{"initial_suspend", "final_suspend"}) {
        auto suspended = required_call(promise_object(), point, none,
                                       "dcl.fct.def.coroutine");
        if (!suspended)
            return suspended.failure();
        auto made = awaited(*suspended);
        if (!made)
            return made.failure();
        if (point[0] == 'f')
            if (Checked checked = final_suspend_throws(function, *made);
                !checked)
                return checked;
    }
    /* /5: promise.unhandled_exception() in its handler */
    if (context.exceptions()) {
        auto handled =
            member_call(promise_object(), "unhandled_exception", none);
        if (!handled)
            return handled.failure();
        if (!*handled)
            return context.ill_formed(function.where(), "dcl.fct.def.coroutine",
                                      "'{}' is required to declare the member "
                                      "'unhandled_exception()'",
                                      Type::of_class(*promise));
    }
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

/* [impl.clang]: neither the address of a label nor a variable length array
   is supported in a coroutine */
Checked CoroutineRules::finish(Context &context, Function function)
{
    if (!function.is_coroutine())
        return wrapper(context, function);
    Checked labels = done;
    for (uint32_t i = context.coroutine.first_label_address;
         i < context.label_addresses.size(); i++)
        labels = context.ill_formed(
            context.label_addresses[i], "ext:gnu_labels_as_values",
            "the GNU address of label extension is not allowed in coroutines");
    if (!labels)
        return labels;
    if (auto array = context.coroutine.variable_length)
        return context.ill_formed(*array, "ext:clang_vla",
                                  "variable length arrays in a coroutine are "
                                  "not supported");
    return done;
}

} // namespace cplusplus::sema2
