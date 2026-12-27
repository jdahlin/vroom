/*
 * inheriting-constructors.cpp: [class.inhctor.init], [namespace.udecl]/16:
 * the constructors a class inherits from its direct base classes through
 * using-declarations: each is a function of the derived class (its symbol
 * CI1 or CI2, [abi:mangling-special-ctor-dtor]) that initializes the base
 * by the base's constructor with its own parameters, and the rest as a
 * defaulted default constructor would.
 */
#include "../expression/constant-expression.h"
#include "../expression/source-location.h"
#include "../../context/expression-nodes.h"
#include "../../context/statement-nodes.h"
#include "../../context/well-formed.h"
#include "../expression/expressions.h"
#include "../initialization/initialization.h"
#include "../overload/candidate-functions.h"
#include "../overload/overload-resolution.h"
#include "../template/templates.h"
#include "special-members.h"

namespace cplusplus::sema2
{

/* [over.match.funcs]/8: "A constructor inherited from class type C that has
   a first parameter of type "reference to cv1 P" ... is excluded from the
   set of candidate functions when constructing an object of type cv2 D if
   the argument list has exactly one argument and C is reference-related to P
   and P is reference-related to D." */
static bool copies_derived(Function constructor, Class base, Class derived)
{
    if (constructor.parameters().size() != 1)
        return false;
    auto reference = (*constructor.parameters().begin()).type.as_reference();
    if (!reference)
        return false;
    auto taken = reference->referred().as_class();
    return taken && (*taken == derived || derived.derives_from(*taken)) &&
           (*taken == base || taken->derives_from(base));
}

void SpecialMemberRules::inherit_constructors(Class c)
{
    OwnedArray<Declaration> usings;
    for (Declaration d : c.members())
        if (auto using_ = d.as_base_using();
            using_ && using_->constructors && using_->resolved)
            usings.append(d);
    if (usings.empty())
        return;
    /* [class.default.ctor]/1: with no user-declared constructor the class
       has its own default constructor, which hides the base's;
       [impl.clang]: with some, too, when it would inherit one */
    bool own_default =
        c.default_constructor_is_implicit() || c.default_constructor();
    bool inherits_default = false;
    for (Declaration d : usings) {
        Class base = *d.as_base_using()->qualifier.as_class();
        /* ([class.default.ctor]/1: a template's specialization is one) */
        inherits_default = inherits_default ||
                           base.default_constructor_is_implicit() ||
                           base.default_constructor() ||
                           base.has_default_constructor_template();
    }
    context.inherits_constructors(c, !own_default && inherits_default);
    own_default = own_default || inherits_default;
    EnteredScope members(context, c.members());
    for (Declaration d : usings) {
        Class base = *d.as_base_using()->qualifier.as_class();
        ScratchFrame<Function> inherited(context.scratch);
        Name name = Name::constructor_of(Declaration(base).name());
        for (Declaration one : context.lookup_in(base.members(), name))
            if (auto f = one.as_function())
                /* [class.inhctor.init]/1 and [over.match.funcs]/8: one of
                   the base's object does not take the place of the class's
                   own */
                if (!is_copy_member(*f) && !copies_derived(*f, base, c) &&
                    (!own_default || !f->parameters().empty()))
                    inherited.append(*f);
        for (Function f : inherited)
            (void)inherited_constructor(c, f, d.where());
    }
}

/* `base`, a direct base class of `derived`, is a virtual one */
static bool is_direct_virtual_base(Class derived, Class base)
{
    for (BaseClass edge : derived.bases())
        if (edge.base == base)
            return edge.virtual_;
    return false;
}

/* the constructors that a constructor of `derived` inherited from
   `constructor`, a direct base class's, calls for virtual base classes: of
   that one and those it is inherited from, each that a virtual base class of
   the class inheriting it has */
static void virtual_base_constructors(Class derived, Function constructor,
                                      OwnedArray<Function> &out)
{
    Class inheriting = derived;
    for (Optional<Function> f = constructor; f; f = f->inherited_from()) {
        if (is_direct_virtual_base(inheriting, *f->object_class()))
            out.append(*f);
        inheriting = *f->object_class();
    }
}

/* constructors of `derived` inherited from `one` and from `other`, direct
   base classes', initialize the one subobject of a virtual base class with
   the same constructor */
static bool initialize_same_virtual_base(Class derived, Function one,
                                         Function other)
{
    OwnedArray<Function> of_one, of_other;
    virtual_base_constructors(derived, one, of_one);
    virtual_base_constructors(derived, other, of_other);
    bool same = false;
    for (Function f : of_one)
        same = same || of_other.contains(f);
    return same;
}

Optional<Function>
SpecialMemberRules::inherited_constructor(Class c, Function constructor,
                                          Location at)
{
    Name name = Name::constructor_of(Declaration(c).name());
    Optional<Function> made;
    bool hidden = false;
    for (Declaration d : context.lookup_in(c.members(), name)) {
        auto f = d.as_function();
        if (!f)
            continue;
        /* ([class.inhctor.init]/2: "If the constructor was inherited from
           multiple base class subobjects of type B, the program is
           ill-formed": one inherited twice from one of them is one) */
        auto from = f->inherited_from();
        if (from == Optional<Function>(constructor) ||
            (from && initialize_same_virtual_base(c, *from, constructor)))
            made = f;
        /* [namespace.udecl]/14: the class's own hides it */
        hidden = hidden || (!f->inherited_from() &&
                            f->parameters() == constructor.parameters());
    }
    if (made || hidden)
        return made;
    FunctionParameters declared = constructor.declared_parameters();
    FunctionParameters parameters = context.parameters_start();
    parameters.variadic = declared.variadic;
    parameters.non_throwing = declared.non_throwing;
    parameters.noexcept_written = declared.noexcept_written;
    ScratchFrame<Parameter> copied(context.scratch);
    for (Parameter parameter : constructor.parameters())
        copied.append(parameter);
    for (Parameter parameter : copied)
        context.add_parameter(parameters, parameter);
    EnteredScope members(context, c.members());
    Function f = context.declare_function(
        at, name, Type::fundamental(FundamentalType::Void), parameters, false,
        constructor.constexpr_kind(), false);
    f.mark_inherited(context, c, constructor);
    /* [namespace.udecl]/19: "the additional constructors ... are accessible
       if they would be accessible when used to construct an object of the
       corresponding base class, and the accessibility of the
       using-declaration is ignored" */
    context.member_accessed(f, constructor.member_access(),
                            constructor.access_written());
    return f;
}

bool SpecialMemberRules::is_inherited_specialization(Function f)
{
    return f.original_constructor().specialization().has_value();
}

/* the first parameter is a (reference to) `c` */
static bool taken_as(Function constructor, Class c)
{
    Type first = (*constructor.parameters().begin()).type;
    first = first.without_reference();
    auto class_ = first.as_class();
    return class_ && Declaration(*class_) == Declaration(c);
}

Checked SpecialMemberRules::inherited_specializations(
    Class c, const ScratchFrame<Expression> &arguments, bool converting,
    OwnedArray<Function> &out)
{
    OwnedArray<Declaration> usings;
    for (Declaration d : c.members())
        if (auto using_ = d.as_base_using();
            using_ && using_->constructors && using_->resolved)
            usings.append(d);
    for (Declaration d : usings) {
        Class base = *d.as_base_using()->qualifier.as_class();
        OwnedArray<Function> candidates;
        if (Checked deeper = inherited_specializations(base, arguments,
                                                       converting, candidates);
            !deeper)
            return deeper;
        Name name = Name::constructor_of(Declaration(base).name());
        for (Declaration one : context.lookup_in(base.members(), name)) {
            if (!one.as_template())
                continue;
            CandidateFunctions deduced(context, arguments);
            deduced.converting(converting);
            auto candidate = deduced.of(one);
            if (!candidate)
                return candidate.failure();
            if (*candidate)
                candidates.append(**candidate);
        }
        for (Function candidate : candidates) {
            /* [over.match.funcs]/8: not one that would copy the base */
            if (!candidate.parameters().empty() && arguments.size() == 1 &&
                taken_as(candidate, base))
                continue;
            auto f = inherited_constructor(c, candidate, d.where());
            /* (found through two using-declarations: one constructor) */
            bool found = false;
            for (Function earlier : out)
                found = found || f == Optional<Function>(earlier);
            if (f && !found)
                out.append(*f);
        }
    }
    return done;
}

Analysed<Function> SpecialMemberRules::inherited_ellipsis(
    Function f, const ScratchFrame<Expression> &arguments)
{
    FunctionParameters declared = f.declared_parameters();
    FunctionParameters parameters = context.parameters_start();
    parameters.non_throwing = declared.non_throwing;
    parameters.noexcept_written = declared.noexcept_written;
    ScratchFrame<Parameter> copied(context.scratch);
    for (Parameter parameter : f.parameters())
        copied.append(parameter);
    for (Expression argument : arguments) {
        Type type = argument.type();
        if (parameters.count < copied.size())
            type = copied[parameters.count].type;
        context.add_parameter(parameters, {.type = type.unqualified(),
                                           .where = f.where(),
                                           .name = context.name_of("")});
    }
    for (const auto &earlier : context.ellipsis_constructors)
        if (earlier.inherited == f &&
            earlier.made.parameters() == context.parameter_list(parameters)) {
            context.drop_parameters(parameters);
            return earlier.made;
        }
    Class c = *f.object_class();
    Function made = context.declare_hidden_function(
        c.members(), f.where(), Declaration(f).name(), f.return_type(),
        parameters, f.constexpr_kind());
    made.mark_inherited(context, c, *f.inherited_from());
    context.member_accessed(made, f.member_access(), f.access_written());
    context.ellipsis_constructors.append({.inherited = f, .made = made});
    if (Checked defined = define_inherited(made); !defined)
        return defined.failure();
    return made;
}

/* a call of `constructor`, a base class's, with the parameters declared in
   `parameters` */
Analysed<Expression>
SpecialMemberRules::forwarding_call(InitializationRules &initialization,
                                    Function constructor, Scope parameters,
                                    Location at)
{
    ScratchFrame<Expression> arguments(context.scratch);
    for (Declaration d : parameters) {
        Variable variable = *d.as_variable();
        Expression argument = new (context) VariableName(at, variable);
        auto reference = variable.type().as_reference();
        /* (a parameter of class type is the base constructor's own) */
        if (variable.type().as_class())
            argument = new (context) ForwardedNode(argument);
        else if (reference && !reference->is_lvalue())
            argument = new (context) GlvalueCast(
                at, argument, argument.type(), ValueCategory::Xvalue,
                ConversionKind::Identity, WrittenCast::Implicit);
        else if (!reference)
            argument = new (context) LvalueToRvalue(argument);
        arguments.append(argument);
    }
    ScratchFrame<ConversionSequence> unranked(context.scratch);
    if (Checked defined = initialization.use_constructor(constructor, at);
        !defined)
        return defined.failure();
    return initialization.constructor_call(
        SyntaxElement(), at, *constructor.object_class(), constructor,
        arguments, unranked, false);
}

/* the constructors an inheriting constructor of `of` calls: `constructor`, a
   direct base class's, and each it is inherited from that is a virtual base
   class's: an object of type `of` initializes its virtual base classes
   itself, and the constructor of a class derived from one leaves it alone
   ([class.base.init]/13).  With them those of the other direct base classes
   that inherit from the same virtual base class: "as if a defaulted default
   constructor were used to initialize ... each base class subobject from which
   the constructor was inherited", not the class's own */
void SpecialMemberRules::subobject_constructors(Class of, Function constructor,
                                                OwnedArray<Function> &out)
{
    out.append(constructor);
    OwnedArray<Function> of_virtual;
    virtual_base_constructors(of, constructor, of_virtual);
    if (of_virtual.empty())
        return;
    for (Function f : of_virtual)
        if (f != constructor)
            out.append(f);
    Class direct = *constructor.object_class();
    for (Declaration d : of.members()) {
        auto using_ = d.as_base_using();
        if (!using_ || !using_->constructors || !using_->resolved)
            continue;
        Class base = *using_->qualifier.as_class();
        if (base == direct)
            continue;
        Name name = Name::constructor_of(Declaration(base).name());
        for (Declaration one : context.lookup_in(base.members(), name))
            if (auto f = one.as_function();
                f && !out.contains(*f) &&
                initialize_same_virtual_base(of, *f, constructor))
                out.append(*f);
    }
}

/* [class.inhctor.init]/1: "When a constructor for type B is invoked to
   initialize an object of a different type D (that is, when the
   constructor was inherited ([namespace.udecl])), initialization proceeds as if a defaulted
   default constructor were used to initialize the D object and each base
   class subobject from which the constructor was inherited, except that the
   B subobject is initialized by the invocation of the inherited
   constructor." */
Checked SpecialMemberRules::define_inherited(Function f)
{
    if (f.body() || context.within.unevaluated)
        return done;
    Class of = *f.object_class();
    Function constructor = *f.inherited_from();
    Class base = *constructor.object_class();
    Location at = f.where();
    /* (inherited_ellipsis defines what is called) */
    if (f.parameters().variadic())
        return done;
    FunctionParameters declared = f.declared_parameters();
    FunctionParameters named = context.parameters_start();
    named.non_throwing = declared.non_throwing;
    named.noexcept_written = declared.noexcept_written;
    ScratchFrame<Parameter> copied(context.scratch);
    for (Parameter parameter : f.parameters())
        copied.append(parameter);
    /* (each a variable of the parameters' region, unnamed or not: found by
       its position) */
    for (Parameter parameter : copied) {
        parameter.name = context.name_of("");
        parameter.has_default = false;
        parameter.default_argument = none_value;
        context.add_parameter(named, parameter);
    }
    EnteredScope members(context, of.members());
    FunctionScope scope(context, f.return_type(), context.parameter_list(named),
                        f);
    Scope parameter_scope = context.scope();
    InitializationRules initialization(
        context,
        {.kind = InitializedEntity::Kind::Base, .written = {}, .place = at});
    ScratchFrame<Statement> none(context.scratch);
    /* (a defaulted default constructor has no function here: the base is
       default-initialized, as the other subobjects are) */
    if (constructor.parameters().empty() &&
        base.default_constructor_is_implicit()) {
        if (Checked rest = initialization.default_initialize_subobjects(
                of, {}, at, InitializationRules::SubobjectsOf::Written, f);
            !rest)
            return rest;
        f.define(context, new (context) CompoundNode(at, none), named,
                 parameter_scope);
        return done;
    }
    /* ([namespace.udecl]/19: its access was checked where it is called) */
    initialization.access_checked = true;
    OwnedArray<Function> called;
    subobject_constructors(of, constructor, called);
    OwnedArray<Declaration> initialized;
    OwnedArray<Expression> values;
    for (Function one : called) {
        auto value = forwarding_call(initialization, one, parameter_scope, at);
        if (!value)
            return value.failure();
        initialized.append(Declaration(*one.object_class()));
        values.append(*value);
    }
    if (Checked rest = initialization.default_initialize_subobjects(
            of, {initialized.data(), initialized.size()}, at,
            InitializationRules::SubobjectsOf::Written, f);
        !rest)
        return rest;
    /* (the members' default member initializers are in it: [expr.const]/13) */
    if (!context.pending_invocations.empty())
        for (Declaration d : of.members())
            if (auto member = d.as_data_member())
                if (Checked used =
                        ConstantExpressionRules(context).default_initialized(
                            *member, f);
                    !used)
                    return used;
    (void)ConstantExpressionRules(context).check_invocations(f);
    f.set_member_initializers(context, {initialized.data(), initialized.size()},
                              {values.data(), values.size()});
    if (Checked bound =
            SourceLocationRules(context).bind_constructor(f, f.where());
        !bound)
        return bound;
    f.define(context, new (context) CompoundNode(at, none), named,
             parameter_scope);
    return done;
}

} // namespace cplusplus::sema2
