/*
 * deferred-members.cpp: [class.mem]/6: the complete-class contexts of a
 * class definition, analysed once the outermost class is complete.
 */
#include "deferred-members.h"
#include "local-class.h"
#include "../../context/expression-nodes.h"
#include "../../context/specializations.h"
#include "../expression/expressions.h"
#include "../expression/source-location.h"
#include "../initialization/initialization.h"
#include "../template/implied-checks.h"
#include "../template/templates.h"
#include "../template/unexpanded-packs.h"
#include "../declaration/function-definition.h"
#include "../declaration/functions.h"

namespace cplusplus::sema2
{

void DeferredMembers::declared(Function function,
                               const FunctionParameters &list, Scope around)
{
    if (!list.scope)
        return;
    uint32_t left = 0;
    for (Parameter parameter : function.parameters())
        if (parameter.has_default && !parameter.default_argument &&
            !parameter.default_refused)
            left++;
    /* (the last ones recorded, but for those of a lambda-expression or a
       class in the parameters' types) */
    for (uint32_t i = waiting_arguments.size(); left && i-- > 0;) {
        DeferredDefault &pending = waiting_arguments[i];
        if (!(pending.list == *list.scope))
            continue;
        pending.function = function;
        pending.around = around;
        left--;
    }
}

bool DeferredMembers::redeclares(SyntaxElement id, Function earlier,
                                 const FunctionParameters &later)
{
    for (DeferredException &pending : waiting_exceptions)
        if (pending.specification == *later.exception) {
            pending.id = id;
            pending.earlier = earlier;
            pending.later = later;
            return true;
        }
    return false;
}

/* (clang's words) */
Checked DeferredMembers::OfClass::one_variant(Context &context,
                                              Class defined) const
{
    if (defined.key() != ClassKey::Union)
        return done;
    Optional<Declaration> earlier;
    for (uint32_t i = first; i < of.waiting_initializers.size(); i++) {
        const DeferredInitializer &deferred = of.waiting_initializers[i];
        if (deferred.locks)
            continue;
        /* (none: of a class nested in the union with a name, or without one
           but with an object that has one; a variant of its own only) */
        Optional<Declaration> variant = deferred.member;
        while (variant &&
               !(variant->scope().owner() == Optional<Declaration>(defined)))
            variant = variant->scope().owner()->as_class()->anonymous_object();
        if (!variant)
            continue;
        if (earlier && !(*earlier == *variant))
            return context.ill_formed(deferred.member.where(), "class.union",
                                      "initializing multiple members of "
                                      "union");
        earlier = variant;
    }
    return done;
}

/* the class `scope`, a member's or a member template's parameters', is of
   is defined (not one that was refused) */
static bool in_defined_class(Scope scope)
{
    auto owner = scope.outside_template_parameters().owner();
    if (!owner)
        return true;
    auto c = owner->as_class();
    return !c || c->is_defined();
}

/* (those of friends among them) */
void DeferredMembers::default_arguments(DeclarationRules &rules) const
{
    const OwnedArray<DeferredDefault> &pending = waiting_arguments;
    for (uint32_t i = 0; i < pending.size();) {
        if (pending[i].function && in_defined_class(*pending[i].around))
            i = function_arguments(rules, i);
        else
            i++;
    }
}

/* those of one function, from the `first` on: each analysed where the
   parameters up to its own are declared ([basic.scope.pdecl]/1), the later
   ones not yet; the first one of another function is returned */
uint32_t DeferredMembers::function_arguments(DeclarationRules &rules,
                                             uint32_t first) const
{
    Context &context = rules.context;
    const OwnedArray<DeferredDefault> &pending = waiting_arguments;
    Function function = *pending[first].function;
    /* ([temp.local]/6: a member template's in its parameters' region) */
    EnteredScope in_class(context, *pending[first].around);
    EnteredScope in(context, context.parameter_region());
    uint32_t next = first;
    uint32_t at = 0;
    for (Parameter parameter : function.parameters()) {
        if (parameter.name)
            (void)context.declare_variable(
                parameter.where, *parameter.name, parameter.type,
                {.duration = StorageDuration::Automatic,
                 .constexpr_ = false,
                 .internal = false,
                 .defined = true,
                 .inline_ = false});
        uint32_t i = at++;
        if (next == pending.size() || pending[next].parameter != i ||
            !(pending[next].function == Optional<Function>(function)))
            continue;
        ClosureIndex closures = context.next_closure();
        Restore<Optional<Context::DefaultArgumentOf>> analysed(
            context.argument_of,
            Context::DefaultArgumentOf{.function = function, .parameter = i});
        /* (a recovery point) */
        if (auto value = rules.default_argument(
                pending[next].initializer, parameter.type,
                function.constexpr_kind() == ConstexprKind::Consteval))
            context.set_default_argument(function, i, *value);
        else if (value.diagnosed())
            context.parameter_default_refused(parameter.where);
        context.closures_written_in(closures, function,
                                    function.parameters().size() - i);
        next++;
    }
    /* (a parameter met again: the rest is another run) */
    return std::max(next, first + 1);
}

void DeferredMembers::exceptions(DeclarationRules &rules) const
{
    Context &context = rules.context;
    for (const DeferredException &pending : waiting_exceptions) {
        DeclaratorScope in(context, pending.parameters, pending.object);
        ExceptionSpecification known;
        if (auto found = rules.exception_specification(pending.argument))
            known = *found;
        else
            known.state = failed_exception(found.failure());
        context.set_exception_specification(pending.specification, known);
        if (pending.earlier)
            (void)FunctionRules(rules).same_exception_specification(
                pending.id, *pending.earlier,
                context.parameter_list(pending.later));
    }
}

/* [class.mem]/10: "A default member initializer ... is used to initialize
   the member in a constructor ... that does not have a mem-initializer
   for the member": its initialization of the member's type, as a
   variable's ([dcl.init]), `this` of the class */
static Checked default_member_initializer(Context &context,
                                          const DeferredInitializer &deferred)
{
    Class declaring = *deferred.member.scope().owner()->as_class();
    /* (an anonymous union's are analysed in the class it is a member of) */
    Class of = declaring;
    while (auto holder = of.anonymous_object()) {
        if (!holder->as_data_member())
            break;
        of = *holder->scope().owner()->as_class();
    }
    EnteredScope in(context, of.members());
    if (deferred.locks) {
        MemberInitializerScope scope(context, declaring);
        return lock_names(context, deferred.locks);
    }
    if (deferred.member.type().is_array_of_unknown_bound())
        return context.ill_formed(deferred.initializer, "dcl.array",
                                  "array bound cannot be deduced from a "
                                  "default member initializer");
    MemberInitializerScope scope(context, declaring);
    ClosureIndex closures = context.next_closure();
    InitializationRules initialization(
        context, {.kind = InitializedEntity::Kind::Variable,
                  .written = deferred.initializer,
                  .default_member = true});
    InitializerChecks checks(context);
    Restore<bool> later(context.within.used_later, true);
    uint32_t uses = context.default_uses.size();
    auto value =
        initialization.initialize(deferred.member.type(), deferred.initializer);
    if (!value) {
        Instantiation state = Instantiation::Unsupported;
        if (value.failure().why == Failure::Diagnosed)
            state = Instantiation::Diagnosed;
        Specializations(context).instantiation(deferred.member, state);
        return value.failure();
    }
    if (Checked checked =
            expanded(context, *value, value->where(), "initializer");
        !checked)
        return checked.failure();
    if (of.local_type())
        LocalClassRules(context).initializer(*value, deferred.member.type());
    checks.keep(*value);
    context.default_member_initializer(deferred.member, *value);
    context.uses_of(*value, uses);
    context.closures_written_in(closures, deferred.member, 0);
    return SourceLocationRules(context).bind_initializer(deferred.member);
}

void DeferredMembers::initializers(Context &context) const
{
    for (const DeferredInitializer &deferred : waiting_initializers)
        (void)default_member_initializer(context, deferred);
}

void DeferredMembers::nested_bodies(DeclarationRules &rules) const
{
    for (const MemberFunctionBody &body : waiting_bodies)
        analyse(rules, body, body.function.scope());
}

/* (the class stays defined whether or not the body fails) */
void DeferredMembers::analyse(DeclarationRules &rules,
                              const MemberFunctionBody &body, Scope around)
{
    if (!FunctionDefinitionRules(rules).parameters_complete(body.function))
        return;
    /* [temp.local]/6: a member template's pattern in its parameters'
       region */
    if (body.function.scope().is_template_parameters())
        around = body.function.scope();
    if (body.lexical)
        around = *body.lexical;
    EnteredScope in(rules.context, around);
    (void)FunctionDefinitionRules(rules).function_body(
        body.body, body.function.return_type(), body.parameters, body.function);
}

} // namespace cplusplus::sema2
