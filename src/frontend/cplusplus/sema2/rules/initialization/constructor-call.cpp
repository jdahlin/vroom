/*
 * constructor-call.cpp: [dcl.init]/17.6.2 and [over.match.ctor]: an object
 * of class type initialized by a constructor.
 */
#include "../basic/written-type.h"
#include "../expression/source-location.h"
#include "../overload/enable-if.h"
#include "../overload/user-conversion.h"
#include "../template/templates.h"
#include "../expression/constant-expression.h"
#include "initialization.h"
#include "../../model/subobject-initializers.h"
#include "../expression/expressions.h"
#include "../../context/expression-nodes.h"
#include "../class/access.h"
#include "../class/special-members.h"
#include "../overload/candidate-functions.h"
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

static bool named_in(CheckedSpan<const Declaration> listed, Declaration d)
{
    bool named = false;
    for (Declaration one : listed)
        named = named || one == d;
    return named;
}

static bool takes_itself_by_value(Function constructor, Class c)
{
    ParameterList parameters = constructor.parameters();
    if (parameters.size() != 1)
        return false;
    return (*parameters.begin()).type.unqualified() == Type::of_class(c);
}

/* [over.match.funcs]/8: "A constructor inherited from class type C
   ([class.inhctor.init]) that has a first parameter of type "reference to cv1
   P" ... is excluded from the set of candidate functions when constructing an
   object of type cv2 D if the argument list has exactly one argument and C is
   reference-related to P and P is reference-related to D" */
static bool copies_through_base(Function constructor, Class constructed)
{
    Function original = constructor.original_constructor();
    if (original == constructor || original.parameters().empty())
        return false;
    auto reference = (*original.parameters().begin()).type.as_reference();
    if (!reference)
        return false;
    auto p = reference->referred().as_class();
    if (!p)
        return false;
    Class c = *original.object_class();
    return (*p == c || p->derives_from(c)) &&
           (*p == constructed || constructed.derives_from(*p));
}

/* [class.abstract]/3: "An abstract class shall not be used as a parameter
   type, as a function return type, or as the type of an explicit
   conversion"; /2: "no objects of an abstract class can be created except
   as subobjects of a class derived from it" */
Checked InitializationRules::object_made(Location at, Class c, bool elided)
{
    /* ([expr.new]: a new-expression destroys no object; a constructor
       declared by the class makes its subobjects where it is defined) */
    bool allocated = entity.kind == InitializedEntity::Kind::Allocated;
    bool elsewhere = allocated && c.is_constructed_elsewhere();
    /* (a default member initializer's T() is the member: destroyed where
       the class is, as one named in no T()) */
    bool member = entity.default_member ||
                  (entity.destination && entity.destination->as_class() == c);
    ObjectUse use = ObjectUse::MadeAndDestroyed;
    /* [stmt.return]/2: ... nor does a return statement the object it
       initializes, which its caller has ([impl.clang]) */
    if (allocated || (entity.returned && *entity.returned == c))
        use = ObjectUse::Made;
    if (elided && use == ObjectUse::Made)
        elsewhere = true;
    if (elided)
        use = ObjectUse::Destroyed;
    if (!context.within.unevaluated && !elsewhere && !member)
        context.mark_constructed(c, at, use);
    /* [class.dtor]/15: a temporary's destructor is accessible and not
       deleted, of one that the member is too; that one's is not used here */
    if (entity.kind == InitializedEntity::Kind::Temporary) {
        Restore<uint32_t> unused(context.within.unevaluated,
                                 context.within.unevaluated + uint32_t{member});
        if (Checked checked = AccessRules(context).destructor_accessible(
                at, c, AccessRules::Destroyed::Temporary);
            !checked)
            return checked;
    }
    if (entity.kind == InitializedEntity::Kind::Base || !c.is_abstract())
        return done;
    if (entity.kind == InitializedEntity::Kind::Variable)
        return context.ill_formed(at, "class.abstract",
                                  "variable type '{}' is an abstract class",
                                  Declaration(c));
    return context.ill_formed(at, "class.abstract",
                              "allocating an object of abstract class type "
                              "'{}'",
                              Declaration(c));
}

static bool has_constrained_constructor(Context &context, Class c)
{
    bool constrained = false;
    for (Declaration d : context.lookup_in(
             c.members(), Name::constructor_of(Declaration(c).name())))
        if (auto f = d.as_function())
            constrained = constrained || f->trailing_requires_clause();
    return constrained;
}

/* the object of class `c`, or of one derived from it, that a sole argument
   is, which the object constructed is initialized from without a choice of
   constructor */
Optional<Expression> InitializationRules::same_class_object(Class c,
                                                            Expression argument,
                                                            bool list_arguments)
{
    Type type = Type::of_class(c);
    /* [dcl.init]/17.6.1: "If the initializer expression is a prvalue and the
       cv-unqualified version of the source type is the same class as the
       class of the destination, the initializer expression is used to
       initialize the destination object." */
    if (argument.is_prvalue() &&
        argument.kind() != ExpressionKind::BracedList &&
        of_class(argument.type(), c))
        return argument;
    /* [over.best.ics]/4: of a nested list {x}, the copy constructor's
       parameter is x itself, when that is an object of the class */
    if (list_arguments && argument.kind() == ExpressionKind::BracedList &&
        !c.is_aggregate() && !c.declares_copy_constructor() &&
        argument.argument_count() == 1 &&
        (of_class(argument.argument(0).type(), c) ||
         derived_to_base(argument.argument(0).type(), type)))
        return argument.argument(0);
    if (of_class(argument.type(), c) &&
        (argument.is_prvalue() || (SpecialMemberRules(context).is_plain(c) &&
                                   !argument.type().is_volatile() &&
                                   !argument.type().qualifiers().space)))
        return argument;
    return none_value;
}

/* [temp.dep]/3: whether a constructor of `c`, a class of a template, is
   chosen at instantiation: its dependent bases may have constructors to
   inherit; constraints of the arguments choose among its own */
bool InitializationRules::constructed_in_instances(
    Class c, const ScratchFrame<Expression> &arguments)
{
    ExpressionRules::DependentRanking ranking;
    for (Declaration d : context.lookup_in(
             c.members(), Name::constructor_of(Declaration(c).name())))
        if (auto f = d.as_function())
            ranking.add(*f, arguments.size());
    return ranking.waits() || has_constrained_constructor(context, c) ||
           c.dependent_base_count() != 0 || !Type::of_class(c).is_complete() ||
           (arguments.size() == 1 && arguments[0].type().as_class());
}

/* [class.conv.fct]/2, CWG2327: a conversion function of the argument's class
   may make the object (clang: since C++17, where no constructor is called
   after it) */
Analysed<Optional<Expression>> InitializationRules::construct_by_conversion(
    Type type, const ScratchFrame<Expression> &arguments)
{
    if (context.has(LanguageFeature::GuaranteedCopyElision) &&
        arguments.size() == 1 && arguments[0].type().as_class() &&
        !of_class(arguments[0].type(), *type.as_class()) &&
        !derived_to_base(arguments[0].type(), type)) {
        UserConversionRules conversions(context, true);
        auto chosen = conversions.to_class(arguments[0], type);
        if (!chosen)
            return chosen.failure();
        if (chosen->function && !chosen->function->is_constructor()) {
            Restore<bool> directly(direct, true);
            auto called = conversion_called(type, arguments[0], *chosen);
            if (!called)
                return called.failure();
            return Optional<Expression>(*called);
        }
    }
    return Optional<Expression>();
}

/* [over.match.list]/1: copy-list-initialization by an explicit constructor;
   of an argument, clang's function is then not viable */
Failed InitializationRules::explicit_chosen(Location at)
{
    if (entity.kind == InitializedEntity::Kind::Argument && entity.written &&
        !entity.of_member)
        return context.ill_formed(entity.written, "over.match.viable",
                                  "no matching function for call to '{}'",
                                  context.name(entity.written));
    return context.ill_formed(at, "over.match.list",
                              "chosen constructor is explicit in "
                              "copy-initialization");
}

/* T({x}): a copy of what the copy constructor's parameter is bound to, made
   as the object itself.  A temporary that a member of that is bound to, and a
   std::initializer_list's array, ends with the full-expression all the same
   ([class.temporary]/6.9) */
Analysed<Expression> InitializationRules::copy_of_listed(Type type,
                                                         Expression list)
{
    auto made = copy_initialize(type, list);
    if (made)
        context.mark_from_parentheses(*made);
    return made;
}

/* [dcl.init]/8, /17.6.2: an object of a class with no constructor written to
   call, or default-constructed by an implicit one */
Analysed<Expression> InitializationRules::construct_implicitly(
    SyntaxElement written, Location at, Class c,
    const ScratchFrame<Expression> &arguments, bool list_arguments)
{
    Type type = Type::of_class(c);
    /* [dcl.init]/8: a class without a user-provided default
       constructor is zero-initialized, then default-initialized (by
       its implicit default constructor, when that is non-trivial) */
    if (arguments.empty()) {
        if (auto made = default_initialize(written, at, c); !made)
            return made.failure();
        return new (context) ValueInitialized(at, type);
    }
    /* [class.copy.ctor]/6: a braced-init-list for the implicit copy or
       move constructor's parameter ([over.best.ics]/4: which takes no
       nested one) */
    bool listed = arguments.size() == 1 &&
                  arguments[0].kind() == ExpressionKind::BracedList;
    if (listed && !c.is_aggregate() && !list_arguments)
        return copy_of_listed(type, arguments[0]);
    /* ([dcl.init]/17.6.2.2: one that no constructor's parameter takes
       initializes the aggregate's first element) */
    bool from_list = listed && c.is_aggregate();
    if (from_list) {
        auto sequence =
            ConversionSequenceRules(context).implicit(arguments[0], type);
        if (!sequence)
            return sequence.failure();
        from_list = sequence->form != ConversionSequence::Form::Bad;
    }
    if (arguments.size() == 1 &&
        (from_list || (arguments[0].type().as_class() &&
                       derived_to_base(arguments[0].type(), type)))) {
        if (from_list)
            return copy_of_listed(type, arguments[0]);
        return copy_initialize(type, arguments[0]);
    }
    if (c.is_aggregate() &&
        context.has(LanguageFeature::ParenthesizedAggregateInitialization))
        return parenthesized_aggregate(c, at, arguments);
    return context.ill_formed(at, "over.match.viable",
                              "no matching constructor for initialization "
                              "of '{}'",
                              type);
}

/* [over.match.ctor]/1: the constructors of `c`, and those it inherits, are
   candidates of `resolution` */
Checked InitializationRules::consider_constructors(
    OverloadResolution &resolution, Location at, Class c,
    const ScratchFrame<Expression> &arguments)
{
    Name name = Name::constructor_of(Declaration(c).name());
    CandidateFunctions candidates(context, arguments);
    candidates.converting(converting);
    for (Declaration d : context.lookup_in(c.members(), name))
        /* (a specialization inherited for an earlier initialization is a
           template's: it leaves the templates of `c` to be deduced) */
        if (auto f = d.as_function();
            f && !(converting && f->is_explicit()) &&
            !SpecialMemberRules::is_inherited_specialization(*f) &&
            !takes_itself_by_value(*f, c))
            resolution.foresee(d);
    for (Declaration d : context.lookup_in(c.members(), name)) {
        if (d.as_template()) {
            if (!resolution.deduces_templates())
                continue;
            /* [temp.over]/1: its specialization of the arguments */
            uint32_t errors = context.errors();
            auto candidate = candidates.of(d);
            /* (what the deduction instantiated was ill-formed) */
            if (context.errors() != errors && !context.is_trapping())
                context.note(at,
                             "in instantiation of function template "
                             "specialization '{}' requested here",
                             name);
            if (!candidate)
                return candidate.failure();
            /* [class.copy.ctor]/5: "A member function template is never
               instantiated to produce a constructor signature of the form
               X(X)" */
            if (*candidate && !takes_itself_by_value(**candidate, c) &&
                !(converting && (*candidate)->is_explicit()))
                resolution.consider(**candidate);
            continue;
        }
        /* (a class template's A(A<V, T>), instantiated as X(X): ill-formed,
           [class.copy.ctor]/4; choosing it would never end) */
        if (!SpecialMemberRules::is_inherited_specialization(
                *d.as_function()) &&
            !(converting && d.as_function()->is_explicit()) &&
            !takes_itself_by_value(*d.as_function(), c) &&
            !(arguments.size() == 1 &&
              copies_through_base(*d.as_function(), c)))
            resolution.consider(*d.as_function());
    }
    OwnedArray<Function> inherited;
    if (Checked found = SpecialMemberRules(context).inherited_specializations(
            c, arguments, converting, inherited);
        !found)
        return found;
    for (Function f : inherited)
        if (arguments.size() != 1 ||
            (!copies_through_base(f, c) && !takes_itself_by_value(f, c)))
            resolution.consider(f);
    return done;
}

/* [dcl.init]/17.6.2: "Otherwise, if the initialization is
   direct-initialization, or if it is copy-initialization where the
   cv-unqualified version of the source type is the same class as, or a
   derived class of, the class of the destination, constructors are
   considered.  The applicable constructors are enumerated
   ([over.match.ctor]), and the best one is chosen through overload
   resolution ([over.match])."  The implicit copy and move
   constructors ([class.copy.ctor]/6, /8) are declared when an argument may
   choose one */
Analysed<Expression>
InitializationRules::construct(SyntaxElement written, Location at, Class c,
                               const ScratchFrame<Expression> &arguments,
                               bool list_arguments)
{
    Type type = Type::of_class(c);
    Restore<Optional<Context::Initialized>> named(context.initialized,
                                                  initialized_as(c, at));
    if (*entity.cast && arguments.size() == 1 && context.initialized)
        context.initialized =
            Context::Initialized{.class_ = c,
                                 .at = at,
                                 .declared = false,
                                 .cast = entity.cast,
                                 .cast_from = arguments[0].type()};
    bool elided = arguments.size() == 1 && arguments[0].is_prvalue() &&
                  arguments[0].kind() != ExpressionKind::BracedList &&
                  of_class(arguments[0].type(), c);
    if (Checked whole = TemplateRules(context).complete(type, at); !whole)
        return whole.failure();
    /* (what its instantiation did not make, which was reported, may be the
       constructor; clang still reports a cast) */
    if (c.has_lost_members() && !elided && !context.is_trapping()) {
        if (*entity.cast && arguments.size() == 1)
            return context.ill_formed(at, "expr.static.cast",
                                      "no matching conversion for {} from "
                                      "'{}' to {}",
                                      entity.cast, arguments[0].type(),
                                      WrittenType(context, c).text());
        /* (an aggregate once its constructors are lost: quietly) */
        if (!c.specialization() || c.is_aggregate() || arguments.empty())
            return Failed{Failure::Diagnosed};
        return context.ill_formed(at, "over.match.viable",
                                  "no matching constructor for "
                                  "initialization of {}",
                                  WrittenType(context, c).text());
    }
    if (Checked checked = object_made(at, c, elided); !checked)
        return checked.failure();
    SpecialMemberRules special(context);
    if (arguments.size() == 1)
        if (auto object = same_class_object(c, arguments[0], list_arguments))
            return copy_initialize(type, *object);
    if (c.is_pattern() && constructed_in_instances(c, arguments)) {
        auto form = DependentConstruct::Parenthesized;
        if (entity.kind == InitializedEntity::Kind::Base)
            form = DependentConstruct::Subobject;
        if (*entity.cast)
            form = DependentConstruct::Cast;
        return ExpressionRules(context).made_dependent(
            at, DependentForm::Construct, static_cast<uint8_t>(form),
            arguments.span(), type);
    }
    /* [dcl.init]/17.6.2.2: where no constructor takes a volatile object, an
       aggregate's first member may be made from it by a conversion function */
    if (direct && arguments.size() == 1 && c.is_aggregate() &&
        context.has(LanguageFeature::ParenthesizedAggregateInitialization) &&
        arguments[0].type().is_volatile() &&
        (of_class(arguments[0].type(), c) ||
         derived_to_base(arguments[0].type(), type)) &&
        ExpressionRules(context).has_conversions(arguments[0]))
        return parenthesized_aggregate(c, at, arguments);
    auto converted = construct_by_conversion(type, arguments);
    if (!converted)
        return converted.failure();
    if (*converted)
        return **converted;
    /* [class.copy.ctor]/6, /8: the implicit ones are candidates (for an
       argument of class type: another's conversion to `c` itself is by a
       constructor that is a better candidate) */
    bool copies = arguments.size() == 1 && arguments[0].type().as_class();
    /* ([dcl.init]/17.6.2.2: an aggregate's first element otherwise) */
    if (c.is_aggregate() && context.has(LanguageFeature::GuaranteedCopyElision))
        copies = copies && (of_class(arguments[0].type(), c) ||
                            derived_to_base(arguments[0].type(), type));
    if (copies)
        special.declare_copies(c);
    /* [dcl.fct.def.default]/5: a defaulted default constructor is called
       as the implicit one is (none written to call), once [class.access]/4
       allows calling the declared one */
    if ((!c.has_constructors() && !copies) ||
        (arguments.empty() && c.default_constructor_is_implicit()))
        return construct_implicitly(written, at, c, arguments, list_arguments);
    /* [over.match.ctor]/1: "the candidate functions are all of the
       constructors of the class of the object being initialized" */
    Name name = Name::constructor_of(Declaration(c).name());
    OverloadResolution resolution(context, at, name, arguments);
    if (list_arguments && arguments.size() == 1 &&
        arguments[0].kind() == ExpressionKind::BracedList)
        resolution.nested_list_for(c);
    if (entity.copied_subobject)
        resolution.no_user_conversions();
    if (direct && arguments.size() == 1 &&
        !context.has(LanguageFeature::GuaranteedCopyElision))
        resolution.directly_initializes(c);
    if (Checked found = consider_constructors(resolution, at, c, arguments);
        !found)
        return found.failure();
    OverloadResolution::Attempt attempt(resolution);
    /* (the implicit copy constructor's parameter from a braced-init-list,
       when no declared constructor takes the list) */
    if (arguments.size() == 1 && !list_arguments &&
        arguments[0].kind() == ExpressionKind::BracedList) {
        auto viable = resolution.any_viable(attempt);
        if (!viable)
            return viable.failure();
        if (!*viable)
            return copy_of_listed(type, arguments[0]);
    }
    /* [over.match.viable]/4 of the call it is an argument of */
    if (entity.kind == InitializedEntity::Kind::Argument && entity.written &&
        !entity.of_member) {
        auto viable = resolution.any_viable(attempt);
        if (!viable)
            return viable.failure();
        if (!*viable)
            return context.ill_formed(entity.written, "over.match.viable",
                                      "no matching function for call to '{}'",
                                      context.name(entity.written));
    }
    auto best = resolution.best_viable_function(attempt);
    if (!best)
        return best.failure();
    auto made = constructor_call(written, at, c, *best, arguments,
                                 attempt.sequences, list_arguments);
    if (!made)
        return made;
    return without_copy(*made, c);
}

/* [class.copy.elision]/1.3 before C++17: "when a temporary class object that
   has not been bound to a reference would be copied/moved to a class object
   with the same cv-unqualified type", what a conversion function returned: the
   value of `made`, a call of one of the constructors of `c`, made in place */
Expression InitializationRules::without_copy(Expression made, Class c) const
{
    if (entity.kind == InitializedEntity::Kind::Base ||
        made.kind() != ExpressionKind::Construct || made.argument_count() != 1)
        return made;
    Expression argument = made.argument(0);
    if (argument.kind() != ExpressionKind::Materialize ||
        !of_class(argument.operand().type(), c) ||
        !copy_member(made.called(), c))
        return made;
    return argument.operand();
}

/* [dcl.fct.default]/5: the parameters after the first `given` of a
   constructor chosen but not accessible initialized from their default
   arguments, whose own errors are reported too ([impl.clang]) */
void InitializationRules::initialize_defaults(Location at, Class c,
                                              Function constructor,
                                              uint32_t given)
{
    InitializationRules initialization(
        context, {.kind = InitializedEntity::Kind::ConstructorArgument,
                  .written = {},
                  .place = at,
                  .constructed = c});
    for (auto [i, parameter] :
         std::views::zip(std::views::iota(0u), constructor.parameters())) {
        if (i < given)
            continue;
        auto value =
            ExpressionRules(context).default_argument_of(constructor, i, at);
        if (value)
            (void)initialization.copy_initialize(parameter.type, *value);
    }
}

/* [over.match.copy]/1.2 before C++17: what the one argument is converted by
   may be explicit, where `constructor` copies or moves it */
bool InitializationRules::copies_directly(
    Function constructor, Class c,
    const ScratchFrame<Expression> &arguments) const
{
    return direct && arguments.size() == 1 &&
           !context.has(LanguageFeature::GuaranteedCopyElision) &&
           copy_member(constructor, c);
}

Analysed<Expression> InitializationRules::constructor_call(
    SyntaxElement written, Location at, Class c, Function constructor,
    const ScratchFrame<Expression> &arguments,
    const ScratchFrame<ConversionSequence> &sequences, bool list_arguments)
{
    /* [class.access]/4: "access control is applied to it";
       [class.protected]/1: a protected constructor of a base is called for
       the base subobject of the derived class's constructor */
    if (!access_checked &&
        (entity.kind != InitializedEntity::Kind::Base ||
         constructor.member_access() != MemberAccess::Protected))
        if (Checked checked = AccessRules(context).accessible(at, constructor);
            !checked) {
            initialize_defaults(at, c, constructor, arguments.size());
            return checked.failure();
        }
    /* [class.copy.ctor]/11, /14: a trivial copy or move constructor (the
       default constructor's is handled above) copies the object's bytes */
    if (constructor.is_defaulted() && constructor.is_trivial() &&
        !arguments.empty() && !call_measured(constructor)) {
        Type parameter = (*constructor.parameters().begin()).type;
        InitializedEntity bound_to = entity;
        /* (another class's object, which no conversion function converts) */
        Type given = arguments[0].type();
        if (arguments[0].kind() != ExpressionKind::BracedList &&
            !of_class(given, c) && !derived_to_base(given, Type::of_class(c)))
            bound_to = {.kind = InitializedEntity::Kind::ConstructorArgument,
                        .written = written,
                        .place = at,
                        .constructed = c};
        InitializationRules binding(context, bound_to);
        binding.direct = copies_directly(constructor, c, arguments);
        /* ([over.ics.list]: a list makes the temporary bound) */
        Analysed<Expression> bound = Failed{Failure::Diagnosed};
        if (arguments[0].kind() != ExpressionKind::BracedList)
            bound =
                binding.bind_reference(*parameter.as_reference(), arguments[0]);
        else if (sequences.empty())
            bound = binding.copy_initialize(parameter, arguments[0]);
        else
            bound =
                binding.convert_argument(parameter, arguments[0], sequences[0]);
        if (!bound)
            return bound.failure();
        return new (context) LvalueToRvalue{*bound};
    }
    if (constructor.inherited_from() &&
        SpecialMemberRules(context).inherited_deleted(constructor, at))
        return Failed{Failure::Diagnosed};
    /* [over.match.ctor]/1: each parameter initialized as a call's is
       ([expr.call]/7) */
    InitializationRules initialization(
        context, {.kind = InitializedEntity::Kind::ConstructorArgument,
                  .written = written,
                  .place = at,
                  .constructed = c,
                  .from_list = list_arguments});
    initialization.tried = tried;
    initialization.direct = copies_directly(constructor, c, arguments);
    ScratchFrame<Expression> converted(context.scratch);
    /* a refused initialization says nothing of the others'; a diagnosed one
       makes the function not viable, reported once ([over.match.viable]/4) */
    Failures failures;
    uint32_t parameters = 0;
    for (auto [i, parameter] :
         std::views::zip(std::views::iota(0u), constructor.parameters())) {
        /* [dcl.fct.default]/1: the rest are default arguments */
        bool given = i < arguments.size();
        parameters++;
        Analysed<Expression> value = Failed{Failure::Diagnosed};
        if (given)
            value = arguments[i];
        else
            value = ExpressionRules(context).default_argument_of(constructor, i,
                                                                 at);
        if (!value) {
            failures.add(value);
            if (context.is_trapping() || value.diagnosed())
                return failures.failed();
            continue;
        }
        if (sequences.empty() || !given)
            value = initialization.copy_initialize(parameter.type, *value);
        else
            value = initialization.convert_argument(parameter.type,
                                                    arguments[i], sequences[i]);
        if (value && !given)
            value = SourceLocationRules(context).used_at(
                *value, context.within.constructed_at.value_or(at));
        if (!value) {
            failures.add(value);
            if (context.is_trapping() || value.diagnosed())
                return failures.failed();
            continue;
        }
        converted.append(*value);
    }
    for (uint32_t i = parameters; i < arguments.size(); i++) {
        auto value =
            ExpressionRules(context).ellipsis_argument(at, arguments[i]);
        if (!value) {
            failures.add(value);
            if (context.is_trapping() || value.diagnosed())
                return failures.failed();
            continue;
        }
        converted.append(*value);
    }
    if (!failures)
        if (Checked checked =
                EnableIfRules(context).diagnose(at, constructor, converted);
            !checked)
            return checked.failure();
    if (failures)
        return failures.failed();
    if (constructor.is_defaulted() && constructor.parameters().empty() &&
        context.within.unevaluated == 0)
        if (Checked used = use_default_constructor(c, at); !used)
            return used.failure();
    if (constructor.inherited_from() && constructor.parameters().variadic() &&
        context.within.unevaluated == 0) {
        auto passing = SpecialMemberRules(context).inherited_ellipsis(
            constructor, converted);
        if (!passing)
            return passing.failure();
        constructor = *passing;
    }
    Expression construction =
        new (context) Construction(at, constructor, c, converted, converting);
    if (constructor.constexpr_kind() != ConstexprKind::Consteval || tried) {
        if (!tried)
            ConstantExpressionRules(context).await_definition(construction,
                                                              constructor);
        return construction;
    }
    return ConstantExpressionRules(context).immediate_construction(
        at, construction, constructor);
}

Checked InitializationRules::use_constructor(Function constructor, Location at)
{
    /* ([temp.inst]/8: an unevaluated operand needs no definition) */
    if (context.within.unevaluated && !constructor.inherited_from())
        return TemplateRules(context).exception_needed(constructor);
    if (constructor.inherited_from())
        return SpecialMemberRules(context).define_inherited(constructor);
    /* [temp.point]/7: at the end of the unit, but one a constant expression
       may evaluate */
    if (constructor.constexpr_kind() == ConstexprKind::None) {
        if (!context.scope().is_templated())
            return TemplateRules(context).use_called(constructor, at);
        /* (a subobject's, which is used once for every object of its class:
           a template's body may hold the first) */
        TemplateRules(context).define_later(constructor, at);
        return done;
    }
    return TemplateRules(context).define_at(constructor, at);
}

/* [except.spec]/8: the implicit default constructor's exception specification
   asks for those of its bases' */
Checked InitializationRules::implicit_exception_known(Class c, Location at)
{
    for (BaseClass base : c.bases()) {
        if (base.base.default_constructor_is_implicit())
            continue;
        auto constructor =
            SpecialMemberRules(context).selected_default_constructor(base.base);
        if (!constructor)
            continue;
        uint32_t errors = context.errors();
        Checked known = TemplateRules(context).exception_needed(*constructor);
        if (context.errors() != errors && !context.is_trapping()) {
            context.note(base.where,
                         "in instantiation of exception specification for "
                         "'{}' requested here",
                         Declaration(base.base).name());
            context.note(at,
                         "in evaluation of exception specification for "
                         "'{}::{}' needed here",
                         Declaration(c), Declaration(c).name());
        }
        if (!known)
            return known;
    }
    return done;
}

/* [class.default.ctor]/4, [basic.def.odr]/10: the default constructor of
   `c` is odr-used for a subobject of an object being made: its definition
   instantiated, its default arguments analysed ([dcl.fct.default]/9) */
Checked InitializationRules::use_default_constructor(Class c, Location at)
{
    /* [basic.def.odr]/2: an unevaluated operand uses nothing; a later use
       that does is the first */
    if (context.within.unevaluated != 0)
        return done;
    /* ([class.base.init]/12) */
    context.mark_default_constructor_used(c, at);
    if (Checked defined = define_default_constructor(c, at); !defined)
        return defined;
    return ConstantExpressionRules(context).immediate_default(at, c);
}

/* where the implicit default constructor of `c`, or one defaulted on its
   first declaration, is */
static Location implicit_constructor_at(Class c)
{
    Location where = Declaration(c).where();
    for (Declaration d : c.members())
        if (auto f = d.as_function(); f && f->name().is_constructor() &&
                                      f->is_defaulted() &&
                                      f->parameters().empty())
            where = f->where();
    return where;
}

Checked InitializationRules::define_default_constructor(Class c, Location at)
{
    if (!context.mark_default_constructed(c))
        return done;
    /* (once, for the first use of all: also one in a default member
       initializer that nothing uses) */
    Restore<bool> now(context.within.used_later, false);
    if (c.default_constructor_is_implicit()) {
        if (c.has_trivial_default_constructor())
            return done;
        if (Checked known = implicit_exception_known(c, at); !known)
            return known;
        Checked made = default_initialize_subobjects(
            c, {}, at, SubobjectsOf::Implicit, {});
        if (made)
            defaults_outlive(c, implicit_constructor_at(c), at);
        return made;
    }
    auto constructor =
        SpecialMemberRules(context).selected_default_constructor(c);
    if (!constructor)
        return done;
    if (Checked defined = use_constructor(*constructor, at); !defined)
        return defined;
    /* (its default arguments are passed, and no overload resolution chose
       it) */
    SpecialMemberRules(context).prepare_calls(*constructor);
    if (constructor->is_defaulted()) {
        if (Checked made = default_initialize_subobjects(
                c, {}, at, SubobjectsOf::Implicit, *constructor);
            !made)
            return made;
        defaults_outlive(c, constructor->where(), at);
    }
    ScratchFrame<Expression> none(context.scratch);
    ScratchFrame<ConversionSequence> unranked(context.scratch);
    InitializationRules initialization(context,
                                       {.kind = InitializedEntity::Kind::Base});
    initialization.access_checked = true;
    uint32_t errors = context.errors();
    auto call = initialization.constructor_call(
        SyntaxElement(), at, c, *constructor, none, unranked, false);
    /* (a default argument reported where it is written: the constructor of
       the class around is what it was, one that is not constant) */
    if (call.diagnosed() && context.errors() == errors) {
        context.refuse_default_construction(c);
        return done;
    }
    if (!call)
        return call.failure();
    context.set_default_construction(c, *call);
    return done;
}

/* what a member is bound to a temporary by: its reference, or a
   std::initializer_list its array */
enum class BoundTemporary : uint8_t { None, Reference, BackingArray };

/* whether the reference that `value` initializes is bound to a temporary
   (or a subobject of one) of the full-expression */
static bool binds_temporary(Expression value)
{
    while (true) {
        switch (value.kind()) {
        case ExpressionKind::Materialize:
            return true;
        case ExpressionKind::Conversion:
            if (value.is_prvalue() || value.operand().is_prvalue())
                return false;
            value = value.operand();
            break;
        case ExpressionKind::Member:
            value = value.object();
            break;
        case ExpressionKind::Comma:
            value = value.right();
            break;
        case ExpressionKind::Conditional:
            if (binds_temporary(value.if_true()))
                return true;
            value = value.if_false();
            break;
        default:
            return false;
        }
    }
}

/* whether the aggregate `value` is a std::initializer_list with elements */
static bool holds_backing_array(Expression value)
{
    if (!value.argument_count())
        return false;
    Expression first = value.argument(0);
    return first.kind() == ExpressionKind::Conversion &&
           first.conversion() == ConversionKind::BackingArray;
}

/* which of an object's elements are asked for a temporary: all, or those
   whose temporaries do not end with the full-expression */
enum class BoundIn : uint8_t { Every, OwnLists };

static BoundTemporary bound_in_elements(Type type, Expression value,
                                        BoundIn elements);

/* ... `value` the initializer of a `type`, its elements' too */
static BoundTemporary bound_temporary(Type type, Expression value,
                                      BoundIn elements)
{
    if (type.as_reference()) {
        if (binds_temporary(value))
            return BoundTemporary::Reference;
        return BoundTemporary::None;
    }
    if (value.kind() == ExpressionKind::Conversion &&
        value.conversion() == ConversionKind::BackingArray)
        return BoundTemporary::BackingArray;
    if (value.kind() != ExpressionKind::Aggregate)
        return BoundTemporary::None;
    /* [impl.clang]: only what the mem-initializer's own braced-init-list
       binds; a temporary of T(x) or T{x} ends with the full-expression */
    if (elements == BoundIn::OwnLists && type.as_class() &&
        (value.from_parentheses() || value.is_written_object()))
        return BoundTemporary::None;
    return bound_in_elements(type, value, elements);
}

/* ... of the aggregate `value`: a class's bases and members, an array's
   elements */
static BoundTemporary bound_in_elements(Type type, Expression value,
                                        BoundIn elements)
{
    if (auto array = type.as_array()) {
        for (Expression one : value.arguments())
            if (auto found = bound_temporary(array->element(), one, elements);
                found != BoundTemporary::None)
                return found;
        return BoundTemporary::None;
    }
    auto of = type.as_class();
    if (!of)
        return BoundTemporary::None;
    AggregateElements members(*of, value);
    while (auto element = members.next()) {
        /* ([impl.clang]: a default member initializer is not of the list) */
        if (elements == BoundIn::OwnLists && element->by_default())
            continue;
        Type to = element->initializer.type();
        if (element->member)
            to = element->member->type();
        if (auto found = bound_temporary(to, element->initializer, elements);
            found != BoundTemporary::None)
            return found;
    }
    return BoundTemporary::None;
}

/* ... `value` a default member initializer.  [impl.clang]: the temporaries
   of its own list of an aggregate, or of T{x}, are let through, not those of
   T(x) and of a conditional's operands, nor a std::initializer_list's array */
static BoundTemporary bound_by_default(Type type, Expression value)
{
    if (type.as_reference())
        return bound_temporary(type, value, BoundIn::Every);
    if (!type.as_class())
        return BoundTemporary::None;
    if (value.kind() == ExpressionKind::Comma)
        return bound_by_default(type, value.right());
    if (value.kind() == ExpressionKind::Conditional) {
        if (value.is_written_object())
            return BoundTemporary::None;
        auto found = bound_temporary(type, value.if_true(), BoundIn::Every);
        if (found != BoundTemporary::None)
            return found;
        return bound_temporary(type, value.if_false(), BoundIn::Every);
    }
    if (value.kind() != ExpressionKind::Aggregate)
        return BoundTemporary::None;
    bool listed = !value.from_parentheses() || value.is_written_object();
    if (listed && !holds_backing_array(value))
        return BoundTemporary::None;
    return bound_in_elements(type, value, BoundIn::Every);
}

static Failed dangling_member(Context &context, DataMember member, Location at,
                              BoundTemporary bound, bool subobject)
{
    Declaration named(member);
    const char *what = "member";
    if (subobject)
        what = "subobject of member";
    if (bound == BoundTemporary::BackingArray)
        return context.ill_formed(
            at, "class.base.init",
            "backing array for 'std::initializer_list' {} '{}' is a "
            "temporary object whose lifetime would be shorter than the "
            "lifetime of the constructed object",
            what, named.name());
    return context.ill_formed(
        at, "class.base.init",
        "reference {} '{}' binds to a temporary object whose lifetime would "
        "be shorter than the lifetime of the constructed object",
        what, named.name());
}

/* [class.base.init]/8: "A temporary expression bound to a reference member
   in a mem-initializer is ill-formed." (clang's words) */
Checked InitializationRules::no_temporary_bound(DataMember member,
                                                Expression value)
{
    BoundTemporary bound =
        bound_temporary(member.type(), value, BoundIn::OwnLists);
    if (bound == BoundTemporary::None)
        return done;
    bool subobject = !member.type().as_reference() &&
                     !initializer_list_element(member.type());
    Failed failed =
        dangling_member(context, member, value.where(), bound, subobject);
    Location where = Declaration(member).where();
    if (bound == BoundTemporary::BackingArray && subobject)
        context.note(where, "member with 'std::initializer_list' subobject "
                            "declared here");
    else if (subobject)
        context.note(where, "member with reference subobject declared here");
    else if (bound == BoundTemporary::BackingArray)
        context.note(where, "'std::initializer_list' member declared here");
    else
        context.note(where, "reference member declared here");
    return failed;
}

/* /11: "A temporary expression bound to a reference member from a default
   member initializer is ill-formed." */
Checked InitializationRules::no_temporary_bound_by_default(DataMember member,
                                                           Location at)
{
    auto value = member.default_initializer();
    if (!value || context.scope().is_templated())
        return done;
    BoundTemporary bound = bound_by_default(member.type(), *value);
    if (bound == BoundTemporary::None)
        return done;
    Failed failed = dangling_member(context, member, at, bound, false);
    context.note(Declaration(member).where(),
                 "initializing field '{}' with default member initializer",
                 Declaration(member).name());
    return failed;
}

Checked InitializationRules::subobjects_outlive(
    Class of, CheckedSpan<const Declaration> initialized,
    CheckedSpan<const Expression> values, Location at)
{
    Failures failed;
    for (Declaration d : of.members()) {
        auto member = d.as_data_member();
        if (!member)
            continue;
        bool named = false;
        for (auto [one, value] : std::views::zip(initialized, values)) {
            if (!(one == d))
                continue;
            named = true;
            failed.add(no_temporary_bound(*member, value));
        }
        if (!named)
            failed.add(no_temporary_bound_by_default(*member, at));
    }
    if (failed)
        return failed.failed();
    return done;
}

/* the default member initializers of `of` that its default constructor, which
   no constructor's definition checked, uses first at `use` */
void InitializationRules::defaults_outlive(Class of, Location at, Location use)
{
    for (Declaration d : of.members()) {
        auto member = d.as_data_member();
        if (!member || no_temporary_bound_by_default(*member, at))
            continue;
        const char *how = "implicit";
        if (!(at == Declaration(of).where()))
            how = "defaulted";
        context.note(use,
                     "in {} default constructor for '{}' first required "
                     "here",
                     how, Declaration(of));
    }
}

/* [class.base.init]/9: the bases and members of `of` that `initialized`
   does not name, nor a default member initializer initializes */
Checked InitializationRules::default_initialize_subobjects(
    Class of, CheckedSpan<const Declaration> initialized, Location at,
    SubobjectsOf subobjects, Optional<Function> constructor)
{
    for (Declaration d : of.members()) {
        auto member = d.as_data_member();
        if (!member || named_in(initialized, d))
            continue;
        TemplateRules templates(context);
        if (Checked used = templates.member_initializer(*member); !used)
            return used;
        if (auto value = member->default_initializer())
            templates.use_default(*value);
    }
    /* (a base class, a data member) */
    ScratchFrame<Declaration> made(context.scratch);
    for (BaseClass base : of.bases())
        if (!named_in(initialized, base.base))
            made.append(base.base);
    for (BaseClass base : of.virtual_bases())
        if (!named_in(initialized, base.base))
            made.append(base.base);
    bool union_ = of.key() == ClassKey::Union;
    for (Declaration d : of.members()) {
        auto member = d.as_data_member();
        if (!member || member->has_default_initializer() ||
            named_in(initialized, d) ||
            (union_ && !member->has_variant_initializer()))
            continue;
        /* [class.union.anon]/1: its members are the class's */
        if (auto inner = member->anonymous_class()) {
            if (Checked used = default_initialize_subobjects(
                    *inner, initialized, at, subobjects, constructor);
                !used)
                return used;
            continue;
        }
        if (member->type().element_type().as_class())
            made.append(d);
    }
    bool implicit = subobjects == SubobjectsOf::Implicit;
    Location named_at = at;
    if (implicit && constructor)
        named_at = constructor->where();
    else if (implicit)
        named_at = implicit_constructor_at(of);
    for (Declaration subobject : made) {
        auto c = subobject.as_class();
        if (auto member = subobject.as_data_member())
            c = member->type().element_type().as_class();
        Checked used = done;
        if (implicit)
            used = define_default_constructor(*c, at);
        else
            used = use_default_constructor(*c, at);
        if (!used)
            return used;
        if (Checked bound = SourceLocationRules(context).bind_construction(
                subobject, *c, of, constructor, implicit, named_at);
            !bound)
            return bound;
    }
    return done;
}

/* [over.match.copy]/1.1: "The converting constructors ([class.conv.ctor])
   of T are candidate functions."; [over.match.list]/1.1: "Initially, the
   candidate functions are the initializer-list constructors
   ([dcl.init.list]) of the class T and the argument list consists of the
   initializer list as a single argument."  [over.best.ics]/4: no
   user-defined conversion converts the argument to the constructor's
   parameter */
Checked InitializationRules::one_argument_constructors(
    Class c, Expression argument, OneArgument which,
    OwnedArray<ViableConversion> &viable)
{
    ConversionSequenceRules ranking(context);
    ranking.user_defined = which != OneArgument::Converting;
    TemplateRules templates(context);
    ScratchFrame<Expression> arguments(context.scratch);
    arguments.append(argument);
    const bool only_converting = which == OneArgument::Converting || converting;
    OwnedArray<Declaration> declared;
    for (Declaration d : context.lookup_in(
             c.members(), Name::constructor_of(Declaration(c).name()))) {
        auto f = d.as_function();
        /* (the implicit copy and move constructors convert nothing) */
        if (!f || (!f->is_implicit() &&
                   !SpecialMemberRules::is_inherited_specialization(*f)))
            declared.append(d);
    }
    OwnedArray<Function> inherited;
    if (Checked found = SpecialMemberRules(context).inherited_specializations(
            c, arguments, only_converting, inherited);
        !found)
        return found.failure();
    for (Function f : inherited)
        declared.append(f);
    CandidateFunctions candidates(context, arguments);
    candidates.converting(only_converting);
    if (!ranking.user_defined)
        candidates.no_user_conversions();
    for (Declaration d : declared) {
        auto made = candidates.of(d);
        if (!made)
            return made.failure();
        Optional<Function> candidate = *made;
        if (!candidate || candidate->parameters().required() > 1 ||
            takes_itself_by_value(*candidate, c))
            continue;
        if (only_converting && candidate->is_explicit())
            continue;
        /* [over.match.viable]/3 */
        auto satisfied = templates.satisfies(*candidate, argument.where());
        if (!satisfied)
            return satisfied.failure();
        if (!*satisfied)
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
        if (EnableIfRules::has_conditions(*candidate)) {
            auto failed = EnableIfRules(context).unsatisfied(
                argument.where(), *candidate, arguments);
            if (!failed)
                return failed.failure();
            if (*failed)
                continue;
        }
        ConversionSequence identity;
        identity.form = ConversionSequence::Form::Standard;
        identity.target = Type::of_class(c);
        viable.append(
            {.function = *candidate, .first = *sequence, .second = identity});
    }
    return done;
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
    /* ([class.mem]/7: it has no constructors that could convert) */
    if (!destination.is_complete())
        return no_conversion(destination, initializer);
    UserConversionRules conversions(context, direct);
    conversions.by_converting_constructor = reference_temporary;
    reference_temporary = false;
    auto chosen = conversions.to_class(initializer, destination);
    if (!chosen)
        return chosen.failure();
    if (!chosen->function)
        return no_conversion(destination, initializer);
    if (chosen->ambiguous || !chosen->function->is_constructor())
        return conversion_called(destination, initializer, *chosen);
    Function constructor = *chosen->function;
    if (constructor.is_deleted()) {
        context.deleted_chosen();
        return context.ill_formed(initializer.where(), "dcl.fct.def.delete",
                                  "conversion function from '{}' to '{}' "
                                  "invokes a deleted function",
                                  initializer.type(), destination);
    }
    /* (before C++17 a temporary, which the returned object is moved from) */
    if (!context.has(LanguageFeature::GuaranteedCopyElision))
        entity.returned = none_value;
    if (Checked checked = object_made(initializer.where(), c); !checked)
        return checked.failure();
    if (Checked defined = use_constructor(constructor, initializer.where());
        !defined)
        return defined.failure();
    ScratchFrame<Expression> arguments(context.scratch);
    arguments.append(initializer);
    ScratchFrame<ConversionSequence> unranked(context.scratch);
    Restore<bool> implicit(converting, !direct);
    return constructor_call(entity.written, initializer.where(), c, constructor,
                            arguments, unranked, false);
}

/* [dcl.init]/17.7: "Otherwise, if the source type is a (possibly
   cv-qualified) class type, conversion functions are considered.  The
   applicable conversion functions are enumerated ([over.match.conv]), and
   the best one is chosen through overload resolution ([over.match]).  The
   user-defined conversion so selected is called to convert the initializer
   expression into the object being initialized.  If the conversion cannot be
   done or is ambiguous, the initialization is ill-formed." */
Analysed<Expression>
InitializationRules::converted_by_function(Type destination,
                                           Expression initializer)
{
    auto chosen =
        UserConversionRules(context, direct).to_value(initializer, destination);
    if (!chosen)
        return chosen.failure();
    if (!chosen->function)
        return no_conversion(destination, initializer);
    return conversion_called(destination, initializer, *chosen);
}

Analysed<Expression> InitializationRules::conversion_result(Type destination,
                                                            Expression from)
{
    UserConversionRules conversions(context, direct);
    auto chosen = conversions.to_value(from, destination);
    if (!chosen)
        return chosen.failure();
    if (!chosen->function)
        return context.ill_formed(from.where(), "expr.const",
                                  "value of type '{}' is not implicitly "
                                  "convertible to '{}'",
                                  from.type(), destination);
    if (chosen->ambiguous || chosen->function->is_deleted())
        return conversion_called(destination, from, *chosen);
    return conversions.converted(from, *chosen->function);
}

Analysed<Optional<Expression>>
InitializationRules::converted_if_viable(Type destination, Expression from)
{
    auto chosen =
        UserConversionRules(context, direct).to_value(from, destination);
    if (!chosen)
        return chosen.failure();
    if (!chosen->function)
        return Optional<Expression>();
    auto value = conversion_called(destination, from, *chosen);
    if (!value)
        return value.failure();
    return Optional<Expression>(*value);
}

Analysed<Expression>
InitializationRules::conversion_called(Type destination, Expression initializer,
                                       const UserConversion &chosen)
{
    if (chosen.ambiguous)
        return context.ill_formed(entity_place(initializer), "dcl.init",
                                  "conversion from '{}' to '{}' is ambiguous",
                                  initializer.type(), destination);
    if (chosen.function->is_deleted()) {
        context.deleted_chosen();
        return context.ill_formed(entity_place(initializer),
                                  "dcl.fct.def.delete",
                                  "conversion function from '{}' to '{}' "
                                  "invokes a deleted function",
                                  initializer.type(), destination);
    }
    auto called = UserConversionRules(context, direct)
                      .converted(initializer, *chosen.function);
    if (!called)
        return called;
    if (narrowing_checked && destination.is_scalar()) {
        auto value = pointer_value(*called);
        if (!value)
            return value;
        if (Checked checked = check_narrowing(destination, *value); !checked)
            return checked.failure();
    }
    return copy_initialize(destination, *called);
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
    /* (one that inherits constructors has its own default constructor,
       [class.default.ctor]/1) */
    if (list.argument_count() == 0) {
        /* (a specialization of a constructor template, or one of several) */
        auto constructor =
            SpecialMemberRules(context).selected_default_constructor(c);
        if (!constructor && !c.has_several_default_constructors())
            constructor = c.default_constructor();
        /* [over.match.list]/1, as below */
        if (copy && constructor && constructor->is_explicit())
            return explicit_chosen(at);
        if (constructor || c.default_constructor_is_implicit() ||
            SpecialMemberRules(context).chooses_deleted_default(c))
            return value_initialize(Type::of_class(c), at);
    }
    /* [over.match.list]/1: "overload resolution selects the constructor in
       two phases" */
    OwnedArray<ViableConversion> takes_list;
    if (Checked found = one_argument_constructors(
            c, list, OneArgument::InitializerList, takes_list);
        !found)
        return found.failure();
    auto from_list = UserConversionRules(context, true).best(takes_list);
    if (!from_list)
        return from_list.failure();
    if (from_list->ambiguous)
        return context.ill_formed(at, "over.match.list",
                                  "call to constructor of '{}' is ambiguous",
                                  Declaration(c));
    Analysed<Expression> made(list);
    if (from_list->function) {
        if (from_list->function->is_deleted())
            return context.ill_formed(at, "dcl.fct.def.delete",
                                      "call to deleted constructor of {}",
                                      WrittenType(context, c).text());
        if (Checked checked = object_made(at, c); !checked)
            return checked.failure();
        if (Checked defined = use_constructor(*from_list->function, at);
            !defined)
            return defined.failure();
        arguments.append(list);
        ScratchFrame<ConversionSequence> unranked(context.scratch);
        made = constructor_call(written, at, c, *from_list->function, arguments,
                                unranked, true);
    } else {
        for (Expression clause : list.arguments())
            arguments.append(clause);
        Restore<bool> directly(direct, !copy);
        made = construct(written, at, c, arguments, true);
    }
    if (!made || made->kind() != ExpressionKind::Construct)
        return made;
    /* /1: "In copy-list-initialization, if an explicit constructor is
       chosen, the initialization is ill-formed." */
    bool elided =
        !from_list->function && arguments.size() == 1 && *made == arguments[0];
    if (copy && !elided && made->called().is_explicit())
        return explicit_chosen(at);
    if (from_list->function)
        return made;
    /* [dcl.init.list]/3.7: "If a narrowing conversion (see below) is
       required to convert any of the arguments, the program is
       ill-formed." */
    uint32_t i = 0;
    /* (named: gcc's -Wdangling-reference on a temporary's range) */
    Function called = made->called();
    ParameterList parameters = called.parameters();
    Failures failures;
    for (Parameter parameter : parameters) {
        /* (the rest take their default arguments) */
        if (i == arguments.size())
            break;
        Expression argument = arguments[i++];
        if (!parameter.type.is_arithmetic() || !argument.type().is_arithmetic())
            continue;
        auto converted = pointer_value(argument);
        Checked checked = done;
        if (!converted)
            checked = converted.failure();
        else
            checked = check_narrowing(parameter.type, *converted);
        if (!checked) {
            if (context.is_trapping())
                return checked.failure();
            failures.add(checked);
        }
    }
    if (failures)
        return failures.failed();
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
    if (Checked known = initializers_known(at, Type::of_class(c)); !known)
        return known.failure();
    Restore<Optional<Context::Initialized>> named(context.initialized,
                                                  initialized_as(c, at));
    SpecialMemberRules special(context);
    bool deleted = c.default_constructor_is_implicit() &&
                   !special.default_constructible(c);
    /* (what its instantiation did not make, which was reported) */
    if (c.has_lost_members() && !context.is_trapping())
        return Failed{Failure::Diagnosed};
    /* (no object is made, nor destroyed: what its destructor's
       instantiation would report is not) */
    if (!deleted || c.is_abstract())
        if (Checked checked = object_made(at, c); !checked)
            return checked.failure();
    /* [class.protected]/1: a base's protected one is called for the base
       subobject */
    auto declared = c.default_constructor();
    if (declared && (entity.kind != InitializedEntity::Kind::Base ||
                     declared->member_access() != MemberAccess::Protected))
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
    if (deleted) {
        /* (its own constructor may be one of those) */
        if (c.has_lost_members())
            return Failed{Failure::Diagnosed};
        Failed failed = context.ill_formed(at, "class.default.ctor",
                                           "call to implicitly-deleted default "
                                           "constructor of {}",
                                           WrittenType(context, c).text());
        special.deleted_default_constructor_because(c);
        return failed;
    }
    if (Checked used = use_default_constructor(c, at); !used)
        return used.failure();
    /* [expr.const]/13: the call of a defaulted consteval one is an
       immediate invocation (/7 of [dcl.init]: a scalar it leaves without a
       value makes it no constant) */
    if (!declared || tried ||
        declared->constexpr_kind() != ConstexprKind::Consteval)
        return Optional<Expression>();
    if (!c.is_const_default_constructible())
        return context.not_yet(at, "class.default.ctor",
                               "an implicitly-defined constructor that is "
                               "an immediate function");
    auto invoked = ConstantExpressionRules(context).immediate_construction(
        at, new (context) ValueInitialized(at, Type::of_class(c)), *declared);
    if (!invoked)
        return invoked.failure();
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
    /* (a variably sized array's is each element's too) */
    if (!array->has_bound() && !array->is_variable())
        return context.not_yet(at, "dcl.init",
                               "default-initialization of this array");
    ScratchFrame<Expression> elements(context.scratch);
    elements.append(**element);
    return Optional<Expression>(new (context)
                                    ArrayInitialization(at, type, elements));
}

} // namespace cplusplus::sema2
