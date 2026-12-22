/*
 * constructor-call.cpp: [dcl.init]/17.6.2 and [over.match.ctor]: an object
 * of class type initialized by a constructor.
 */
#include "../template/templates.h"
#include "../expression/constant-expression.h"
#include "initialization.h"
#include "../expression/expressions.h"
#include "../../context/expression-nodes.h"
#include "../class/access.h"
#include "../class/special-members.h"
#include "../overload/overload-resolution.h"
#include <ranges>

namespace cplusplus::sema2
{

/* a cv-qualified or unqualified `c` (an array has no unqualified type a
   Type alone can make) */
static bool of_class(Type type, Class c)
{
    auto named = type.as_class();
    return named && Type::of_class(*named) == Type::of_class(c);
}

Analysed<bool> InitializationRules::template_beats_implicit_copy(
    Class c, const ScratchFrame<Expression> &arguments)
{
    Expression argument = arguments[0];
    if (argument.category() != ValueCategory::Lvalue ||
        argument.type().is_const())
        return false;
    TemplateRules templates(context);
    bool better = false;
    for (Declaration d : context.lookup_in(
             c.members(), Name::constructor_of(Declaration(c).name()))) {
        auto t = d.as_template();
        if (!t)
            continue;
        auto candidate = templates.call_candidate(*t, arguments);
        if (!candidate)
            return candidate.failure();
        if (!*candidate || (*candidate)->parameters().required() > 1 ||
            (*candidate)->parameters().empty())
            continue;
        auto reference =
            (*(*candidate)->parameters().begin()).type.as_reference();
        better = better || (reference && !reference->referred().is_const() &&
                            of_class(reference->referred(), c));
    }
    return better;
}

static bool takes_itself_by_value(Function constructor, Class c)
{
    ParameterList parameters = constructor.parameters();
    if (parameters.size() != 1)
        return false;
    return (*parameters.begin()).type.unqualified() == Type::of_class(c);
}

/* [dcl.init]/17.6.2: "Otherwise, if the initialization is
   direct-initialization, or if it is copy-initialization where the
   cv-unqualified version of the source type is the same class as, or a
   derived class of, the class of the destination, constructors are
   considered.  The applicable constructors are enumerated
   ([over.match.ctor]), and the best one is chosen through overload
   resolution ([over.match])."  The implicit copy constructor
   ([class.copy.ctor]/6) is no function of the model: an argument of the
   class is copied as copy-initialization copies it, unless the class
   declares one */
Analysed<Expression>
InitializationRules::construct(SyntaxElement written, Location at, Class c,
                               const ScratchFrame<Expression> &arguments,
                               bool list_arguments)
{
    Type type = Type::of_class(c);
    /* [dcl.init]/17.6.1: "If the initializer expression is a prvalue and the
       cv-unqualified version of the source type is the same class as the
       class of the destination, the initializer expression is used to
       initialize the destination object." */
    if (arguments.size() == 1 && arguments[0].is_prvalue() &&
        arguments[0].kind() != ExpressionKind::BracedList &&
        of_class(arguments[0].type(), c))
        return copy_initialize(type, arguments[0]);
    /* [over.best.ics]/4: of a nested list {x}, the copy constructor's
       parameter is x itself, when that is an object of the class */
    if (list_arguments && arguments.size() == 1 &&
        arguments[0].kind() == ExpressionKind::BracedList &&
        !c.is_aggregate() && !c.declares_copy_constructor() &&
        arguments[0].argument_count() == 1 &&
        of_class(arguments[0].argument(0).type(), c))
        return copy_initialize(type, arguments[0].argument(0));
    if (arguments.size() == 1 && of_class(arguments[0].type(), c) &&
        !c.declares_copy_constructor())
        return copy_initialize(type, arguments[0]);
    /* [dcl.fct.def.default]/5: a defaulted default constructor is called
       as the implicit one is (none written to call), once [class.access]/4
       allows calling the declared one */
    if (!c.has_constructors() ||
        (arguments.empty() && c.default_constructor_is_implicit())) {
        if (auto declared = c.default_constructor())
            if (Checked checked =
                    AccessRules(context).accessible(at, *declared);
                !checked)
                return checked.failure();
        /* [dcl.init]/8.2: a class without a user-provided default
           constructor is zero-initialized, then default-initialized (by
           its implicit default constructor, when that is non-trivial) */
        if (arguments.empty()) {
            if (auto made = default_initialize(written, at, c); !made)
                return made.failure();
            return new (context) ValueInitialized(at, type);
        }
        /* [class.copy.ctor]/6: a braced-init-list for the implicit copy or
           move constructor's parameter */
        if (arguments.size() == 1 &&
            arguments[0].kind() == ExpressionKind::BracedList &&
            !c.is_aggregate())
            return list_initialize(type, arguments[0], true);
        if (arguments.size() == 1 &&
            (arguments[0].kind() == ExpressionKind::BracedList ||
             (arguments[0].type().as_class() &&
              derived_to_base(arguments[0].type(), type))))
            return copy_initialize(type, arguments[0]);
        if (c.is_aggregate())
            return parenthesized_aggregate(c, at, arguments);
        return context.ill_formed(at, "over.match.viable",
                                  "no matching constructor for initialization "
                                  "of '{}'",
                                  type);
    }
    /* [class.copy.ctor]/6: an lvalue of the class copied by the implicit
       copy constructor a declared move constructor deleted (clang's
       message; a glvalue of a derived class is not analysed so) */
    auto move = c.deleting_move_constructor();
    if (move && arguments.size() == 1 &&
        arguments[0].category() == ValueCategory::Lvalue &&
        of_class(arguments[0].type(), c)) {
        Failed failed = context.ill_formed(
            at, "class.copy.ctor",
            "call to implicitly-deleted copy constructor of '{}'",
            Declaration(c));
        context.note(move->where(),
                     "copy constructor is implicitly deleted because '{}' "
                     "has a user-declared move constructor",
                     Declaration(c));
        return failed;
    }
    /* [over.match.ctor]/1: "the candidate functions are all of the
       constructors of the class of the object being initialized" */
    Name name = Name::constructor_of(Declaration(c).name());
    OverloadResolution resolution(context, at, name, arguments);
    TemplateRules templates(context);
    for (Declaration d : context.lookup_in(c.members(), name)) {
        if (auto t = d.as_template()) {
            /* [temp.over]/1: its specialization of the arguments */
            auto candidate = templates.call_candidate(*t, arguments);
            if (!candidate)
                return candidate.failure();
            /* [class.copy.ctor]/5: "A member function template is never
               instantiated to produce a constructor signature of the form
               X(X)" */
            if (*candidate && !takes_itself_by_value(**candidate, c))
                resolution.consider(**candidate);
            continue;
        }
        /* (a class template's A(A<V, T>), instantiated as X(X): ill-formed,
           [class.copy.ctor]/4; choosing it would never end) */
        if (!takes_itself_by_value(*d.as_function(), c))
            resolution.consider(*d.as_function());
    }
    /* (the implicit copy constructor's parameter from a braced-init-list,
       when no declared constructor takes one argument) */
    if (arguments.size() == 1 && !list_arguments &&
        arguments[0].kind() == ExpressionKind::BracedList) {
        if (!resolution.takes_the_arguments())
            return list_initialize(type, arguments[0], true);
        if (!c.declares_copy_constructor())
            return context.not_yet(at, "class.copy.ctor",
                                   "a braced-init-list for a constructor "
                                   "or the implicit copy constructor");
    }
    ScratchFrame<ConversionSequence> sequences(context.scratch);
    auto best = resolution.best_viable_function(sequences);
    if (!best)
        return best.failure();
    return constructor_call(written, at, c, *best, arguments, sequences,
                            list_arguments);
}

Analysed<Expression> InitializationRules::constructor_call(
    SyntaxElement written, Location at, Class c, Function constructor,
    const ScratchFrame<Expression> &arguments,
    const ScratchFrame<ConversionSequence> &sequences, bool list_arguments)
{
    /* [class.access]/4: "access control is applied to it";
       [class.protected]/1: a protected constructor of a base is called for
       the base subobject of the derived class's constructor */
    if (entity.kind != InitializedEntity::Kind::Base ||
        constructor.member_access() != MemberAccess::Protected)
        if (Checked checked = AccessRules(context).accessible(at, constructor);
            !checked)
            return checked.failure();
    /* [class.copy.ctor]/14: a defaulted copy or move constructor (the
       default constructor's is handled above) copies as the implicit one:
       a trivial one, the object's bytes */
    if (constructor.is_defaulted()) {
        if (c.has_nontrivial_copy())
            return context.not_yet(at, "class.copy.ctor",
                                   "an implicitly-defined non-trivial copy "
                                   "constructor");
        if (arguments[0].kind() == ExpressionKind::BracedList)
            return context.not_yet(at, "class.copy.ctor",
                                   "a defaulted copy constructor of a "
                                   "braced-init-list");
        if (arguments[0].is_prvalue())
            return arguments[0];
        return new (context) LvalueToRvalue{arguments[0]};
    }
    if (constructor.parameters().variadic())
        return context.not_yet(at, "class.ctor",
                               "a call of a variadic constructor");
    /* [over.match.ctor]/1: each parameter initialized as a call's is
       ([expr.call]/7) */
    InitializationRules initialization(
        context, {.kind = InitializedEntity::Kind::ConstructorArgument,
                  .written = written,
                  .place = at,
                  .constructed = c,
                  .from_list = list_arguments});
    initialization.tried = tried;
    ScratchFrame<Expression> converted(context.scratch);
    for (auto [i, parameter] :
         std::views::zip(std::views::iota(0u), constructor.parameters())) {
        /* [dcl.fct.default]/1: the rest are default arguments */
        bool given = i < arguments.size();
        Analysed<Expression> value = Failed{Failure::Diagnosed};
        if (given)
            value = arguments[i];
        else
            value =
                ExpressionRules(context).default_argument_of(constructor, i);
        if (!value)
            return value.failure();
        if (sequences.empty() || !given)
            value = initialization.copy_initialize(parameter.type, *value);
        else
            value = initialization.convert_argument(parameter.type,
                                                    arguments[i], sequences[i]);
        if (!value)
            return value.failure();
        converted.append(*value);
    }
    Expression construction =
        new (context) Construction(at, constructor, c, converted);
    if (constructor.constexpr_kind() != ConstexprKind::Consteval || tried)
        return construction;
    return ConstantExpressionRules(context).immediate_construction(
        at, construction, constructor);
}

/* [over.match.copy]/1.1: "The converting constructors ([class.conv.ctor])
   of T are candidate functions."; [over.match.list]/1.1: "Initially, the
   candidate functions are the initializer-list constructors
   ([dcl.init.list]) of the class T and the argument list consists of the
   initializer list as a single argument."  [over.best.ics]/4: no
   user-defined conversion converts the argument to the constructor's
   parameter */
Analysed<OneArgumentConstructor>
InitializationRules::one_argument_constructor(Class c, Expression argument,
                                              OneArgument which)
{
    OneArgumentConstructor chosen;
    ConversionSequence chosen_sequence;
    ConversionSequenceRules ranking(context);
    ranking.user_defined = which == OneArgument::InitializerList;
    TemplateRules templates(context);
    ScratchFrame<Expression> arguments(context.scratch);
    arguments.append(argument);
    for (Declaration d : context.lookup_in(
             c.members(), Name::constructor_of(Declaration(c).name()))) {
        Optional<Function> candidate = d.as_function();
        auto from = d.as_template();
        if (from) {
            auto made = templates.call_candidate(*from, arguments);
            if (!made)
                return made.failure();
            candidate = *made;
        }
        if (!candidate || candidate->parameters().required() > 1 ||
            takes_itself_by_value(*candidate, c))
            continue;
        if (which == OneArgument::Converting && candidate->is_explicit())
            continue;
        /* [over.ics.ellipsis]/1: an argument that matches the ellipsis
           alone */
        bool ellipsis = candidate->parameters().empty();
        if (ellipsis && (!candidate->parameters().variadic() ||
                         which == OneArgument::InitializerList))
            continue;
        Type parameter = argument.type();
        if (!ellipsis)
            parameter = (*candidate->parameters().begin()).type;
        if (which == OneArgument::InitializerList) {
            Type taken = parameter;
            if (auto reference = parameter.as_reference())
                taken = reference->referred();
            if (!initializer_list_element(taken))
                continue;
        }
        ConversionSequence through_ellipsis;
        through_ellipsis.form = ConversionSequence::Form::Ellipsis;
        Analysed<ConversionSequence> sequence = through_ellipsis;
        if (!ellipsis)
            sequence = ranking.implicit(argument, parameter);
        if (!sequence)
            return sequence.failure();
        if (sequence->form == ConversionSequence::Form::Bad)
            continue;
        int order = -1;
        if (chosen.best) {
            order = ranking.compare(*sequence, chosen_sequence);
            /* [over.match.best]/2.4, /2.5 */
            auto other = chosen.best->specialization();
            if (order == 0 && from && other)
                order = static_cast<int>(templates.at_least_as_specialized(
                            other->of(), *from, 1)) -
                        static_cast<int>(templates.at_least_as_specialized(
                            *from, other->of(), 1));
            else if (order == 0 && from)
                order = 1;
            else if (order == 0 && other)
                order = -1;
        }
        if (order < 0) {
            chosen = {.best = *candidate};
            chosen_sequence = *sequence;
        } else if (order == 0) {
            chosen.ambiguous = true;
        }
    }
    return chosen;
}

/* [dcl.init]/17.6.3: "Otherwise (i.e., for the remaining
   copy-initialization cases), user-defined conversions that can convert
   from the source type to the destination type or (when a conversion
   function is used) to a derived class thereof are enumerated as
   described in [over.match.copy], and the best one is chosen through
   overload resolution ([over.match]).  If the conversion cannot be done
   or is ambiguous, the initialization is ill-formed." */
Analysed<Expression> InitializationRules::user_converted(Class c,
                                                         Type destination,
                                                         Expression initializer)
{
    if (!destination.is_complete())
        return context.not_yet(initializer.where(), "dcl.init",
                               "a conversion to an incomplete class");
    auto chosen =
        one_argument_constructor(c, initializer, OneArgument::Converting);
    if (!chosen)
        return chosen.failure();
    if (chosen->best && chosen->ambiguous)
        return context.ill_formed(initializer.where(), "dcl.init",
                                  "conversion from '{}' to '{}' is ambiguous",
                                  initializer.type(), destination);
    if (!chosen->best)
        return no_conversion(destination, initializer);
    if (chosen->best->is_deleted())
        return context.ill_formed(initializer.where(), "dcl.fct.def.delete",
                                  "conversion function from '{}' to '{}' "
                                  "invokes a deleted function",
                                  initializer.type(), destination);
    if (Checked defined = TemplateRules(context).define(*chosen->best);
        !defined)
        return defined.failure();
    ScratchFrame<Expression> arguments(context.scratch);
    arguments.append(initializer);
    ScratchFrame<ConversionSequence> unranked(context.scratch);
    return constructor_call(entity.written, initializer.where(), c,
                            *chosen->best, arguments, unranked, false);
}

/* [dcl.init.list]/3.5: "Otherwise, if the initializer list has no elements
   and T is a class type with a default constructor, the object is
   value-initialized."; /3.7: "Otherwise, if T is a class type,
   constructors are considered.  The applicable constructors are enumerated
   and the best one is chosen through overload resolution ([over.match],
   [over.match.list])." */
Analysed<Expression>
InitializationRules::class_list_initialize(Class c, Expression list, bool copy)
{
    /* (clang's errors are at what is initialized) */
    SyntaxElement written = entity.written;
    Location at = list.where();
    if (written)
        at = context.location(written);
    ScratchFrame<Expression> arguments(context.scratch);
    if (list.argument_count() == 0 &&
        (!c.has_constructors() || c.default_constructor())) {
        /* [over.match.list]/1, as below */
        if (auto constructor = c.default_constructor();
            copy && constructor && constructor->is_explicit())
            return context.ill_formed(at, "over.match.list",
                                      "chosen constructor is explicit in "
                                      "copy-initialization");
        return construct(written, at, c, arguments);
    }
    /* [over.match.list]/1: "overload resolution selects the constructor in
       two phases" */
    auto from_list =
        one_argument_constructor(c, list, OneArgument::InitializerList);
    if (!from_list)
        return from_list.failure();
    if (from_list->best && from_list->ambiguous)
        return context.ill_formed(at, "over.match.list",
                                  "call to constructor of '{}' is ambiguous",
                                  Declaration(c));
    Analysed<Expression> made(list);
    if (from_list->best) {
        if (from_list->best->is_deleted())
            return context.ill_formed(at, "dcl.fct.def.delete",
                                      "call to deleted constructor of '{}'",
                                      Declaration(c));
        if (Checked defined = TemplateRules(context).define(*from_list->best);
            !defined)
            return defined.failure();
        arguments.append(list);
        ScratchFrame<ConversionSequence> unranked(context.scratch);
        made = constructor_call(written, at, c, *from_list->best, arguments,
                                unranked, true);
    } else {
        for (Expression clause : list.arguments())
            arguments.append(clause);
        made = construct(written, at, c, arguments, true);
    }
    if (!made || made->kind() != ExpressionKind::Construct)
        return made;
    /* /1: "In copy-list-initialization, if an explicit constructor is
       chosen, the initialization is ill-formed." */
    if (copy && made->called().is_explicit()) {
        Failed failed = context.ill_formed(at, "over.match.list",
                                           "chosen constructor is explicit in "
                                           "copy-initialization");
        return failed;
    }
    if (from_list->best)
        return made;
    /* [dcl.init.list]/3.7: "If a narrowing conversion (see below) is
       required to convert any of the arguments, the program is
       ill-formed." */
    uint32_t i = 0;
    /* (named: gcc's -Wdangling-reference on a temporary's range) */
    Function called = made->called();
    ParameterList parameters = called.parameters();
    for (Parameter parameter : parameters) {
        /* (the rest take their default arguments) */
        if (i == arguments.size())
            break;
        Expression argument = arguments[i++];
        if (!parameter.type.is_arithmetic() || !argument.type().is_arithmetic())
            continue;
        auto converted = pointer_value(argument);
        if (!converted)
            return converted.failure();
        if (Checked checked = check_narrowing(parameter.type, *converted);
            !checked)
            return checked.failure();
    }
    return made;
}

/* [dcl.init]/7: "To default-initialize an object of type T means: If T is
   a (possibly cv-qualified) class type, constructors are considered.  The
   applicable constructors are enumerated ([over.match.ctor]), and the
   best one for the initializer () is chosen through overload resolution";
   [class.default.ctor]/2: the implicit one may be deleted */
Analysed<Optional<Expression>>
InitializationRules::default_initialize(SyntaxElement written, Location at,
                                        Class c)
{
    if (auto declared = c.default_constructor())
        if (Checked checked = AccessRules(context).accessible(at, *declared);
            !checked)
            return checked.failure();
    if (!c.default_constructor_is_implicit()) {
        ScratchFrame<Expression> none(context.scratch);
        auto made = construct(written, at, c, none);
        if (!made)
            return made.failure();
        return Optional<Expression>(*made);
    }
    SpecialMemberRules special(context);
    if (!special.default_constructible(c)) {
        Failed failed = context.ill_formed(at, "class.default.ctor",
                                           "call to implicitly-deleted default "
                                           "constructor of '{}'",
                                           Declaration(c));
        special.deleted_default_constructor_because(c);
        return failed;
    }
    for (const Context::PendingInvocation &pending :
         context.pending_invocations)
        if (pending.member &&
            context.declaration(*pending.member).scope().owner() ==
                Declaration(c))
            return context.not_yet(at, "class.default.ctor",
                                   "an implicitly-defined constructor that is "
                                   "an immediate function");
    special.use_default_constructor(c);
    return Optional<Expression>();
}

/* [dcl.init]/7: "If T is an array type, each element is default-
   initialized.  Otherwise, no initialization is performed." */
Analysed<Optional<Expression>>
InitializationRules::default_initialize(SyntaxElement written, Location at,
                                        Type type)
{
    if (auto c = type.as_class())
        return default_initialize(written, at, *c);
    auto array = type.as_array();
    if (!array)
        return Optional<Expression>();
    auto element = default_initialize(written, at, array->element());
    if (!element || !*element)
        return element;
    if (!array->has_bound())
        return context.not_yet(at, "dcl.init",
                               "default-initialization of this array");
    ScratchFrame<Expression> elements(context.scratch);
    elements.append(**element);
    return Optional<Expression>(new (context)
                                    ArrayInitialization(at, type, elements));
}

} // namespace cplusplus::sema2
