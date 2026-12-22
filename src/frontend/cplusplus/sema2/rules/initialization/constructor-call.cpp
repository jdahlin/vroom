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

/* [class.abstract]/3: "An abstract class shall not be used as a parameter
   type, as a function return type, or as the type of an explicit
   conversion"; /2: "no objects of an abstract class can be created except
   as subobjects of a class derived from it" */
Checked InitializationRules::object_made(Location at, Class c)
{
    if (!context.unevaluated)
        context.mark_constructed(c, at);
    if (entity.kind == InitializedEntity::Kind::Temporary &&
        !context.unevaluated)
        if (Checked checked = AccessRules(context).destructor_accessible(
                at, c, AccessRules::Destroyed::Temporary);
            !checked)
            return checked;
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
    if (Checked checked = object_made(at, c); !checked)
        return checked.failure();
    /* /17.6.1: a prvalue of the class initializes the object itself; the
       implicit constructors copy a plain class's bytes */
    SpecialMemberRules special(context);
    if (arguments.size() == 1 && of_class(arguments[0].type(), c) &&
        (arguments[0].is_prvalue() ||
         (special.is_plain(c) && !arguments[0].type().is_volatile())))
        return copy_initialize(type, arguments[0]);
    if (arguments.size() == 1 && arguments[0].type().as_class() &&
        c.is_pattern()) {
        auto form = DependentConstruct::Parenthesized;
        if (entity.kind == InitializedEntity::Kind::Base)
            form = DependentConstruct::Subobject;
        return ExpressionRules(context).made_dependent(
            at, DependentForm::Construct, static_cast<uint8_t>(form),
            arguments.span(), type);
    }
    /* [class.copy.ctor]/6, /8: the implicit ones are candidates (for an
       argument of class type: another's conversion to `c` itself is by a
       constructor that is a better candidate) */
    bool copies = arguments.size() == 1 && arguments[0].type().as_class();
    if (copies)
        special.declare_copies(c);
    /* [dcl.fct.def.default]/5: a defaulted default constructor is called
       as the implicit one is (none written to call), once [class.access]/4
       allows calling the declared one */
    if ((!c.has_constructors() && !copies) ||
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
        return context.not_yet(at, "dcl.init",
                               "a parenthesized initializer of a class "
                               "without constructors");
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
        if (!SpecialMemberRules::is_inherited_specialization(
                *d.as_function()) &&
            !takes_itself_by_value(*d.as_function(), c))
            resolution.consider(*d.as_function());
    }
    OwnedArray<Function> inherited;
    if (Checked found =
            special.inherited_specializations(c, arguments, inherited);
        !found)
        return found.failure();
    for (Function f : inherited)
        resolution.consider(f);
    ScratchFrame<ConversionSequence> sequences(context.scratch);
    auto best = resolution.best_viable_function(sequences);
    if (!best)
        return best.failure();
    /* [class.access]/4: "access control is applied to it";
       [class.protected]/1: a protected constructor of a base is called for
       the base subobject of the derived class's constructor */
    if (entity.kind != InitializedEntity::Kind::Base ||
        best->member_access() != MemberAccess::Protected)
        if (Checked checked = AccessRules(context).accessible(at, *best);
            !checked)
            return checked.failure();
    /* [class.copy.ctor]/11, /14: a trivial copy or move constructor (the
       default constructor's is handled above) copies the object's bytes */
    if (best->is_defaulted() && best->is_trivial()) {
        Type parameter = (*best->parameters().begin()).type;
        auto bound =
            InitializationRules(context, entity)
                .bind_reference(*parameter.as_reference(), arguments[0]);
        if (!bound)
            return bound.failure();
        return new (context) LvalueToRvalue{*bound};
    }
    return constructor_call(written, at, c, *best, arguments, sequences,
                            list_arguments);
}

/* [over.match.ctor]/1: each parameter initialized as a call's is
   ([expr.call]/7) */
Analysed<Expression> InitializationRules::constructor_call(
    SyntaxElement written, Location at, Class c, Function best,
    const ScratchFrame<Expression> &arguments,
    const ScratchFrame<ConversionSequence> &sequences, bool list_arguments)
{
    InitializationRules initialization(
        context, {.kind = InitializedEntity::Kind::ConstructorArgument,
                  .written = written,
                  .place = at,
                  .constructed = c,
                  .from_list = list_arguments});
    ScratchFrame<Expression> converted(context.scratch);
    for (auto [i, parameter] :
         std::views::zip(std::views::iota(0u), best.parameters())) {
        /* [dcl.fct.default]/1: the rest are default arguments */
        bool given = i < arguments.size();
        Analysed<Expression> value = Failed{Failure::Diagnosed};
        if (given)
            value = arguments[i];
        else
            value = ExpressionRules(context).default_argument_of(best, i);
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
    for (uint32_t i = converted.size(); i < arguments.size(); i++) {
        auto value =
            ExpressionRules(context).ellipsis_argument(at, arguments[i]);
        if (!value)
            return value.failure();
        converted.append(*value);
    }
    Expression construction =
        new (context) Construction(at, best, c, converted);
    if (best.constexpr_kind() != ConstexprKind::Consteval)
        return construction;
    return ConstantExpressionRules(context).immediate_construction(
        at, construction, best);
}

Checked InitializationRules::use_constructor(Function constructor)
{
    if (constructor.inherited_from())
        return SpecialMemberRules(context).define_inherited(constructor);
    return TemplateRules(context).define(constructor);
}

/* [class.default.ctor]/4, [basic.def.odr]/10: the default constructor of
   `c` is odr-used for a subobject of an object being made: its definition
   instantiated, its default arguments analysed ([dcl.fct.default]/9) */
Checked InitializationRules::use_default_constructor(Class c, Location at)
{
    if (!context.mark_default_constructed(c))
        return done;
    if (c.default_constructor_is_implicit()) {
        if (c.has_trivial_default_constructor())
            return done;
        return default_initialize_subobjects(c, {}, at);
    }
    auto constructor =
        SpecialMemberRules(context).selected_default_constructor(c);
    if (!constructor)
        return done;
    if (Checked defined = use_constructor(*constructor); !defined)
        return defined;
    if (c.default_constructor() && constructor->parameters().empty())
        return done;
    ScratchFrame<Expression> none(context.scratch);
    ScratchFrame<ConversionSequence> unranked(context.scratch);
    auto call = constructor_call(SyntaxElement(), at, c, *constructor, none,
                                 unranked, false);
    if (!call)
        return call.failure();
    context.set_default_construction(c, *call);
    return done;
}

/* [class.base.init]/9: the bases and members of `of` that `initialized`
   does not name, nor a default member initializer initializes */
Checked InitializationRules::default_initialize_subobjects(
    Class of, CheckedSpan<const Declaration> initialized, Location at)
{
    ScratchFrame<Class> made(context.scratch);
    for (BaseClass base : of.bases())
        if (!named_in(initialized, base.base))
            made.append(base.base);
    for (BaseClass base : of.virtual_bases())
        if (!named_in(initialized, base.base))
            made.append(base.base);
    if (of.key() != ClassKey::Union)
        for (Declaration d : of.members()) {
            auto member = d.as_data_member();
            if (!member || member->default_initializer() ||
                named_in(initialized, d))
                continue;
            Type type = member->type();
            while (auto array = type.as_array())
                type = array->element();
            if (auto inner = type.as_class())
                made.append(*inner);
        }
    for (Class c : made)
        if (Checked used = use_default_constructor(c, at); !used)
            return used;
    return done;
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
    if (Checked checked = object_made(at, c); !checked)
        return checked.failure();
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
    if (Checked used = use_default_constructor(c, at); !used)
        return used.failure();
    for (const Context::PendingInvocation &pending :
         context.pending_invocations)
        if (pending.member &&
            context.declaration(*pending.member).scope().owner() ==
                Declaration(c))
            return context.not_yet(at, "class.default.ctor",
                                   "an implicitly-defined constructor that is "
                                   "an immediate function");
    return Optional<Expression>();
}

} // namespace cplusplus::sema2
