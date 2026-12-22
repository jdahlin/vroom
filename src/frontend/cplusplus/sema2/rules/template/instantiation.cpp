/*
 * instantiation.cpp: [temp.inst] the definitions of specializations,
 * instantiated from their patterns.
 *
 * Order (sema1's, sema/instantiation.cpp): a function template
 * specialization's declaration is made where deduction names it, its
 * definition where overload resolution chooses it ([temp.inst]/4:
 * "implicitly instantiated when the specialization is referenced in a
 * context that requires a function definition to exist"), once.  A class
 * template specialization is instantiated where it is named (clang waits
 * until it must be complete, [temp.inst]/2), its members declared then
 * ([temp.inst]/3), a member function's body when it is chosen; its
 * destructor's at once (lowering calls it where nothing chooses it).  An
 * instantiation is analysed in the template's own scope, not the
 * user's.
 */
#include "../basic/allocation-functions.h"
#include "../class/defaulted-comparison.h"
#include "../class/abstract-classes.h"
#include "../class/local-class.h"
#include "../class/access.h"
#include "../declaration/attributes.h"
#include "../declaration/declarations.h"
#include "port/stack-guard.h"
#include "templates.h"
#include "../expression/lambda.h"
#include "../../context/specializations.h"
#include "../../context/expression-nodes.h"
#include "../class/special-members.h"
#include "../declaration/declarations.h"
#include "../initialization/initialization.h"
#include "../statement/statements.h"

#include <algorithm>

namespace cplusplus::sema2
{

/* [temp.inst]/16: "There is an implementation-defined quantity that
   specifies the limit on the total depth of recursive instantiations";
   sema1's and clang's 1024 */
static constexpr uint32_t instantiation_limit = 1024;

Checked TemplateRules::exception_needed(Function used)
{
    auto at = used.declared_parameters().exception;
    if (!at ||
        used.parameters().exception_state() != ExceptionState::Uninstantiated)
        return done;
    context.set_exception_specification(*at,
                                        {.state = ExceptionState::Finding});
    Checked made = instantiate_definition(used, Needed::ExceptionSpecification);
    if (!made)
        context.set_exception_specification(
            *at, {.state = failed_exception(made.failure())});
    return made;
}

/* a template argument of `used` is a class only declared so far (not a
   template's specialization), or a pointer to one */
static bool names_incomplete(Function used)
{
    auto specialization = used.specialization();
    if (!specialization)
        return false;
    for (uint32_t i = 0; i < specialization->argument_count(); i++) {
        if (specialization->argument(i).kind != TemplateArgumentKind::Type)
            continue;
        Type type = specialization->argument_type(i);
        while (auto pointer = type.as_pointer())
            type = pointer->pointee();
        auto c = type.as_class();
        if (c && !c->is_defined() && !c->specialization() &&
            !c->instantiated_from())
            return true;
    }
    return false;
}

Checked TemplateRules::define(Function used)
{
    if (Checked known = exception_needed(used); !known)
        return known;
    if (used.body() || used.is_deleted())
        return done;
    if (auto of = used.object_class();
        of && of->is_closure() && used.name().is_conversion())
        return LambdaRules(context).define_conversion(used);
    if (!used.specialization() && !used.instantiated_from())
        return done;
    Instantiation before = used.instantiation();
    if (before != Instantiation::NotBegun && before != Instantiation::Awaited)
        return instantiation_state(before);
    /* [temp.expl.spec]/1: an explicit specialization's definition is its
       own, never the template's */
    if (used.explicitly() == Explicitly::Specialized)
        return done;
    /* [temp.explicit]/11: after an explicit instantiation declaration a
       use instantiates nothing, the definition is another unit's; [impl.
       clang]: a constexpr function's still is, for constant evaluation;
       and one's whose return type is deduced from it */
    if (used.explicitly() == Explicitly::InstantiatedElsewhere &&
        used.constexpr_kind() == ConstexprKind::None &&
        !used.has_undeduced_return())
        return done;
    Specializations published(context);
    /* [temp.point]/7: the end of the translation unit is a point of
       instantiation too: of a class only declared so far, defined by then */
    if (before == Instantiation::NotBegun &&
        used.explicitly() != Explicitly::Instantiated &&
        names_incomplete(used) &&
        used.constexpr_kind() == ConstexprKind::None &&
        !used.has_undeduced_return()) {
        published.instantiation(used, Instantiation::Awaited);
        context.awaited.append(used);
        return done;
    }
    published.instantiation(used, Instantiation::Defining);
    /* (its body is evaluated whatever the use that needs it is part of) */
    Restore<uint32_t> evaluated(context.unevaluated, 0);
    Restore<bool> condition(context.constant_condition, false);
    Checked made = instantiate_definition(used, Needed::Definition);
    Instantiation state = Instantiation::Defined;
    if (!made && made.failure().why == Failure::Diagnosed)
        state = Instantiation::Diagnosed;
    else if (!made)
        state = Instantiation::Unsupported;
    /* [temp.point]/7: its template may be defined later */
    if (made && !used.body() && !used.is_deleted()) {
        state = Instantiation::Awaited;
        if (before == Instantiation::NotBegun)
            context.awaited.append(used);
    }
    published.instantiation(used, state);
    return made;
}

void TemplateRules::define_constructed_members()
{
    /* (a body defined may make more) */
    for (uint32_t i = 0; i < context.constructed_count(); i++) {
        ConstructedClass made = context.constructed(i);
        /* [class.dtor]/16: its virtual destructor calls it */
        if (auto freed = made.class_.deallocation(); freed && freed->function)
            (void)define(*freed->function);
        for (Declaration d : made.class_.members()) {
            auto f = d.as_function();
            if (!f || !f->instantiated_from())
                continue;
            /* [basic.def.odr]/7: "A virtual member function is odr-used if
               it is not pure"; [class.dtor]/12: a destructor, pure too */
            bool used = f->is_virtual() && !f->is_pure();
            if (f->name().is_destructor())
                used = made.destroyed || f->is_virtual();
            if (!used)
                continue;
            /* (a failure is reported, and the function's state) */
            Checked defined = define(*f);
            if (!defined && defined.failure().why == Failure::Diagnosed)
                context.note(made.at,
                             "in instantiation of member function '{}' "
                             "requested here",
                             d);
        }
    }
}

Checked TemplateRules::instantiation_state(Instantiation state) const
{
    /* (failed before, and reported then) */
    if (state == Instantiation::Diagnosed)
        return Failed{Failure::Diagnosed};
    if (state == Instantiation::Unsupported)
        return Failed{Failure::Unsupported};
    /* (a recursive use while it is made: it is the one being made) */
    return done;
}

void TemplateRules::define_awaited()
{
    /* (one instantiated may use another: the list grows as it is walked) */
    uint32_t next = 0;
    while (next < context.awaited.size()) {
        Declaration used = context.awaited[next++];
        if (auto function = used.as_function())
            (void)define(*function);
        else if (auto variable = used.as_variable())
            (void)define(*variable);
    }
}

Analysed<Expression>
TemplateRules::function_default_argument(Function used, Expression pattern)
{
    if (Optional<Specialization> specialization = used.specialization()) {
        Template of = specialization->of();
        Substitution substitution(context, used.where(), of.depth(),
                                  *specialization);
        (void)enclose(of, substitution);
        return substitution.expression(pattern);
    }
    Optional<Class> made = used.friend_of_instance();
    if (!made)
        made = used.member_of();
    /* (a lambda's in a template: the enclosing ones' arguments alone) */
    Substitution substitution(context, used.where());
    if (!used.instantiated_from() || !made || !enclose(*made, substitution))
        return pattern;
    return substitution.expression(pattern);
}

/* [temp.inst]/4: `used`'s definition, from its template's or its class
   template's member's */
static CheckedSpan<const TemplateArgument>
arguments_of(const OwnedArray<TemplateArgument> &a)
{
    return {a.data(), a.size()};
}

Checked TemplateRules::instantiate_definition(Function used, Needed needed)
{
    ImmediateAccess immediate(context);
    Optional<Specialization> specialization = used.specialization();
    Optional<Declaration> member = used.instantiated_from();
    if (specialization) {
        Template of = specialization->of();
        /* (a template known by a friend declaration only) */
        if (!of.pattern())
            return done;
        Function pattern = *of.pattern()->as_function();
        if (needed == Needed::Definition)
            if (Checked allowed =
                    AccessRules(context).check_specialization(used, pattern);
                !allowed)
                return allowed;
        Substitution substitution(context, pattern.where(), of.depth(),
                                  *specialization);
        /* [temp.mem]/1: of a class template specialization's member
           template, the body is the class template's member template's,
           with the class's arguments too */
        if (enclose(of, substitution)) {
            /* (a friend template of a class template: its own pattern) */
            if (auto member_pattern = pattern.instantiated_from())
                pattern = *member_pattern->as_function();
        }
        return instantiate_needed(substitution, used, pattern, needed);
    }
    /* [temp.inst]/4: a member function of a class template
       specialization, from the template's member */
    /* (a friend definition's: with the class that befriends it) */
    Optional<Class> in = used.friend_of_instance();
    if (!in)
        in = used.member_of();
    if (!in)
        return context.not_yet(used.where(), "temp.inst",
                               "this function's definition");
    Class made = *in;
    Substitution substitution(context, used.where());
    /* (a template known by a friend declaration only) */
    if (!member || !member->as_function() || !enclose(made, substitution))
        return context.not_yet(used.where(), "temp.inst",
                               "this function's definition");
    return instantiate_needed(substitution, used, *member->as_function(),
                              needed);
}

Checked TemplateRules::define(Variable used)
{
    Optional<Declaration> from = used.instantiated_from();
    if (!from || used.is_defined() ||
        used.explicitly() == Explicitly::Specialized ||
        used.explicitly() == Explicitly::InstantiatedElsewhere)
        return done;
    Instantiation before = used.instantiation();
    if (before != Instantiation::NotBegun && before != Instantiation::Awaited)
        return instantiation_state(before);
    Specializations published(context);
    Variable pattern = *from->as_variable();
    /* [temp.point]/7: it may be defined later */
    if (!pattern.is_defined()) {
        if (before == Instantiation::NotBegun)
            context.awaited.append(used);
        published.instantiation(used, Instantiation::Awaited);
        return done;
    }
    published.instantiation(used, Instantiation::Defining);
    Checked made = instantiate_definition(used, pattern);
    Instantiation state = Instantiation::Defined;
    if (!made && made.failure().why == Failure::Diagnosed)
        state = Instantiation::Diagnosed;
    else if (!made)
        state = Instantiation::Unsupported;
    published.instantiation(used, state);
    return made;
}

Checked TemplateRules::instantiate_definition(Variable used, Variable pattern)
{
    ImmediateAccess immediate(context);
    Location at = pattern.where();
    Optional<Declaration> owner = used.scope().owner();
    Optional<Class> in;
    if (owner)
        in = owner->as_class();
    if (!in)
        return context.not_yet(at, "temp.inst",
                               "this static data member's definition");
    if (context.instantiation_depth >= instantiation_limit)
        return context.ill_formed(at, "temp.inst",
                                  "recursive template instantiation "
                                  "exceeded maximum depth of 1024");
    Restore<uint32_t> deeper(context.instantiation_depth,
                             context.instantiation_depth + 1);
    Restore<uint32_t> evaluated(context.unevaluated, 0);
    Substitution substitution(context, at);
    if (!enclose(*in, substitution))
        return context.not_yet(at, "temp.inst",
                               "this static data member's definition");
    /* (its bound may be the definition's alone, [dcl.array]/3) */
    auto type_substituted = substitution.type(pattern.type());
    if (!type_substituted)
        return type_substituted.failure();
    if (!*type_substituted)
        return context.ill_formed(at, "temp.inst",
                                  "a static data member's type invalid "
                                  "with the template's arguments");
    Type type = **type_substituted;
    if (Checked made = complete(type); !made)
        return made.failure();
    Optional<Expression> initializer = pattern.initializer();
    if (!type.is_complete() && !(initializer && type.as_array()))
        return context.ill_formed(at, "basic.def",
                                  "variable has incomplete type '{}'", type);
    if (Checked checked =
            not_abstract(context, at, type, AbstractUse::Variable);
        !checked)
        return checked;
    context.complete_variable_type(used, type);
    context.define_variable(used, pattern.definition_where(), false);
    /* (one initialized in its class has its value from there) */
    if (used.initializer())
        return done;
    EnteredScope members(context, in->members());
    InitializationRules initialization(
        context, {.kind = InitializedEntity::Kind::Variable, .place = at});
    if (!initializer) {
        Optional<Class> c = type.as_class();
        if (!c)
            return done;
        auto made = initialization.default_initialize(SyntaxElement(), at, *c);
        if (!made)
            return made.failure();
        if (*made)
            context.initialize_variable(used, **made);
        return done;
    }
    auto value = substitution.expression(*initializer);
    if (!value)
        return value.failure();
    Expression initial = *value;
    /* [dcl.array]/7, [dcl.init.aggr]/9: an array of unknown bound has the
       bound its initializer gives it */
    if (auto array = type.as_array();
        array && !array->has_bound() && initial.type().as_array()) {
        type = context.qualified(initial.type(), type.qualifiers());
        context.complete_variable_type(used, type);
    }
    if (!(initial.type() == type)) {
        auto converted = initialization.copy_initialize(type, initial);
        if (!converted)
            return converted.failure();
        initial = *converted;
    }
    context.initialize_variable(used, initial);
    return done;
}

Checked TemplateRules::function_named(Function named)
{
    if (context.unevaluated && named.constexpr_kind() == ConstexprKind::None &&
        !named.has_undeduced_return())
        return done;
    return define(named);
}

Checked TemplateRules::variable_named(Variable named)
{
    if (!named.instantiated_from() || named.is_defined())
        return done;
    if (context.unevaluated && named.type().is_complete())
        return done;
    return define(named);
}

Checked TemplateRules::instantiate_needed(Substitution &substitution,
                                          Function used, Function pattern,
                                          Needed needed)
{
    if (needed == Needed::Definition)
        return instantiate_body(substitution, used, pattern);
    return instantiate_exception(substitution, used, pattern);
}

/* the variables of the parameters of a pattern, in `pattern`, are now those
   of the current scope: the named ones, in order, in both */
void TemplateRules::bind_parameters(Substitution &substitution, Scope pattern)
{
    auto instance_parameters = context.scope().begin();
    for (Declaration parameter : pattern) {
        if (!parameter.as_variable())
            continue;
        while (!(*instance_parameters).as_variable())
            ++instance_parameters;
        substitution.rename(parameter, *instance_parameters);
        ++instance_parameters;
    }
}

Checked TemplateRules::instantiate_exception(Substitution &substitution,
                                             Function used, Function pattern)
{
    ExceptionSpecificationIndex at = *used.declared_parameters().exception;
    ParameterList written = pattern.parameters();
    ExceptionSpecification made;
    switch (written.exception_state()) {
    case ExceptionState::Known:
        made = {.state = ExceptionState::Known,
                .non_throwing = written.non_throwing()};
        break;
    /* (the class of the pattern is being defined: still not there) */
    case ExceptionState::Unparsed:
    case ExceptionState::Uninstantiated:
        made = {.state = ExceptionState::Uninstantiated};
        break;
    case ExceptionState::Finding:
    case ExceptionState::Diagnosed:
    case ExceptionState::Unsupported:
        return ExpressionRules(context).exception_unknown(used.where(),
                                                          pattern);
    case ExceptionState::Dependent: {
        if (context.instantiation_depth >= instantiation_limit)
            return context.ill_formed(pattern.where(), "temp.inst",
                                      "recursive template instantiation "
                                      "exceeded maximum depth of 1024");
        Restore<uint32_t> deeper(context.instantiation_depth,
                                 context.instantiation_depth + 1);
        Restore<uint32_t> evaluated(context.unevaluated, 0);
        EnteredScope template_scope(context, pattern.scope());
        FunctionScope scope(context, used.return_type(), used.parameters(),
                            used, written);
        bind_parameters(substitution, *written.declarator_scope());
        Expression argument = written.dependent_exception();
        auto value = substitution.expression(argument);
        if (!value)
            return value.failure();
        auto found = ExpressionRules(context).exception_specification(
            argument.where(), *value);
        if (!found)
            return found.failure();
        made = *found;
        break;
    }
    }
    context.set_exception_specification(at, made);
    return done;
}

Checked TemplateRules::instantiate_body(Substitution &substitution,
                                        Function used, Function pattern)
{
    /* (a lambda-expression's body: its captures) */
    if (auto within =
            LambdaRules::instantiated_body(used, context.active_lambda())) {
        Context::LambdaBody lambda = *within;
        Restore<Optional<Context::LambdaBody &>> body(context.lambda_body,
                                                      lambda);
        return substituted_body(substitution, used, pattern);
    }
    return substituted_body(substitution, used, pattern);
}

Checked TemplateRules::substituted_body(Substitution &substitution,
                                        Function used, Function pattern)
{
    Optional<Statement> body = pattern.body();
    /* (a template defined after its use: not yet, [temp.point]/7 would
       define it at the end of the translation unit) */
    if (!body)
        return done;
    /* (the body is analysed all the same, for its own errors) */
    (void)DeclarationRules::return_type_complete(context, used);
    if (Checked checked =
            DeclarationRules::signature_not_abstract(context, used);
        !checked)
        return checked;
    if (port::stack_guard_low())
        return context.not_yet(pattern.where(), "temp.inst",
                               "an instantiation nested deeper than the "
                               "stack allows");
    if (context.instantiation_depth >= instantiation_limit)
        return context.ill_formed(pattern.where(), "temp.inst",
                                  "recursive template instantiation "
                                  "exceeded maximum depth of 1024");
    Restore<uint32_t> deeper(context.instantiation_depth,
                             context.instantiation_depth + 1);
    /* [dcl.fct.def.default]/5: "defined at the point where it is explicitly
       defaulted", for these arguments */
    if (pattern.is_defaulted_later())
        return SpecialMemberRules(context).define_after_declaration(
            used, pattern.where());
    /* [temp.res]/1: the definition's names were bound where it is; the
       instantiation is in the template's scope, the parameters of the
       specialization in its function parameter scope */
    EnteredScope template_scope(context, pattern.scope());
    Restore<uint32_t> evaluated(context.unevaluated, 0);
    /* (named as the definition names them: [temp.over.link]/5, an
       earlier declaration's names do not matter) */
    FunctionScope scope(context, used.return_type(), used.parameters(), used,
                        pattern.definition_parameters());
    Scope parameter_scope = context.scope();
    bind_parameters(substitution, *pattern.parameter_scope());
    /* [class.base.init]: a constructor's mem-initializers, each
       substituted, of the specialization's bases and members */
    if (used.is_constructor()) {
        /* (owned: looked at below by work that uses the scratch) */
        OwnedArray<Declaration> initialized;
        for (MemberInitializer initializer : pattern.initializers()) {
            Declaration target = initializer.target;
            Optional<Type> base = target.as_type_alias();
            if (auto c = target.as_class())
                base = Type::of_class(*c);
            if (base) {
                auto made_substituted = substitution.type(*base);
                if (!made_substituted)
                    return made_substituted.failure();
                Optional<Type> made = *made_substituted;
                if (!made || !made->as_class())
                    return context.not_yet(pattern.where(), "temp.inst",
                                           "a dependent base initialized");
                Class subobject = *made->as_class();
                Class whole = *used.object_class();
                bool base_of = subobject == whole ||
                               whole.virtual_base(subobject).has_value();
                for (BaseClass direct : whole.bases())
                    base_of = base_of || direct.base == subobject;
                if (!base_of)
                    return context.ill_formed(
                        target.where(), "class.base.init",
                        "type '{}' is not a direct or virtual base of '{}'",
                        *made, Declaration(whole));
                initialized.append(subobject);
                continue;
            }
            initialized.append(*substitution.declaration(target));
        }
        ScratchFrame<Expression> values(context.scratch);
        for (MemberInitializer initializer : pattern.initializers()) {
            auto value = substitution.expression(initializer.initializer);
            if (!value)
                return value.failure();
            values.append(*value);
        }
        CheckedSpan<const Declaration> named(initialized.data(),
                                             initialized.size());
        if (!initialized.empty())
            used.set_member_initializers(context, named, values.span());
        /* /9: the other subobjects, default-initialized (a delegating
           constructor's by its target) */
        Class of = *used.object_class();
        bool delegates =
            initialized.size() == 1 && initialized[0] == Declaration(of);
        SpecialMemberRules special(context);
        Optional<UninitializedSubobject> missing;
        if (!delegates)
            missing = special.uninitialized_subobject(of, named, false);
        if (missing)
            return special.must_initialize(used.where(), of, *missing);
        if (!delegates)
            if (Checked called =
                    InitializationRules(context).default_initialize_subobjects(
                        of, named, used.where());
                !called)
                return called;
    }
    auto made = substitution.statement(*body);
    if (!made)
        return made.failure();
    /* (its parameters as the definition names them, the variables of
       `parameter_scope`, which lowering reads by name) */
    FunctionParameters declared = used.declared_parameters();
    FunctionParameters named = context.parameters_start();
    named.qualify_as(declared);
    auto name = pattern.definition_parameters().begin();
    for (Parameter parameter : used.parameters()) {
        Parameter written = *name;
        ++name;
        context.add_parameter(named, {.type = parameter.type,
                                      .where = written.where,
                                      .name = written.name});
    }
    SpecialMemberRules(context).prepare_calls(used);
    if (used.name().is_destructor())
        if (Checked chosen = AllocationRules(context).destructor_deallocation(
                *used.object_class(), used.where());
            !chosen)
            return chosen;
    if (Checked checked = LocalClassRules(context).definition(used, *made);
        !checked)
        return checked.failure();
    used.define(context, *made, named, parameter_scope);
    return DeclarationRules(context).finish_return_deduction(used);
}

bool TemplateRules::enclose(Template of, Substitution &substitution)
{
    Optional<Declaration> owner = of.scope().owner();
    return owner && owner->as_class() &&
           enclose(*owner->as_class(), substitution);
}

/* [class.local]: `made`, a class of the body of an instantiation: that
   function's arguments, and the classes its body has made */
bool TemplateRules::enclose_local(Class made, Substitution &substitution)
{
    auto function = made.scope().function();
    if (!function)
        return false;
    if (auto specialization = function->specialization()) {
        Template of = specialization->of();
        OwnedArray<TemplateArgument> arguments;
        for (uint32_t i = 0; i < specialization->argument_count(); i++)
            arguments.append(specialization->argument(i));
        substitution.enclosing(of.depth(), arguments_of(arguments));
        (void)enclose(of, substitution);
    } else {
        auto of = function->member_of();
        if (!of || !enclose(*of, substitution))
            return false;
    }
    for (Context::BlockType at : context.block_types()) {
        Class other = made;
        if (auto c = context.declaration(at.type).as_class())
            other = *c;
        auto from = other.instantiated_from();
        if (from && other.scope().function() == function)
            substitution.current_instantiation(*from->as_class(), other);
    }
    return true;
}

/* [temp.inst]: a class the pattern's body declares, made where the
   instantiation first names it, its members' definitions with it: no other
   place can (their names are those of this body) */
Analysed<Class> TemplateRules::local_class(Substitution &substitution,
                                           Class pattern)
{
    Restore<uint32_t> evaluated(context.unevaluated, 0);
    Restore<bool> condition(context.constant_condition, false);
    Scope block = context.scope().namespace_or_block();
    if (!block.is_block())
        return context.not_yet(pattern.where(), "class.local",
                               "a local class of a template named outside its "
                               "function");
    EnteredScope in(context, block);
    Class made =
        context.declare_class(pattern.where(), pattern.name(), pattern.key());
    context.instantiated_from(made, pattern);
    substitution.rename(pattern, made);
    if (!pattern.is_defined())
        return made;
    if (Checked defined = defined_from(substitution, pattern, made); !defined)
        return defined.failure();
    if (Checked defined = define_local_members(substitution, made); !defined)
        return defined.failure();
    return made;
}

Checked TemplateRules::define_local_members(Substitution &substitution,
                                            Class made)
{
    Specializations published(context);
    for (Declaration member : made.members()) {
        if (auto nested = member.as_class();
            nested && nested->instantiated_from()) {
            if (Checked completed = complete(*nested); !completed)
                return completed;
            if (Checked defined = define_local_members(substitution, *nested);
                !defined)
                return defined;
            continue;
        }
        auto function = member.as_function();
        auto from = member.instantiated_from();
        if (!function || !from || function->is_deleted() || function->body() ||
            function->instantiation() != Instantiation::NotBegun)
            continue;
        Function pattern = *from->as_function();
        if (!pattern.body())
            continue;
        if (Checked known = exception_needed(*function); !known)
            return known;
        published.instantiation(*function, Instantiation::Defining);
        Checked defined = instantiate_body(substitution, *function, pattern);
        if (!defined) {
            Instantiation state = Instantiation::Unsupported;
            if (defined.failure().why == Failure::Diagnosed)
                state = Instantiation::Diagnosed;
            published.instantiation(*function, state);
            return defined;
        }
        published.instantiation(*function, Instantiation::Defined);
    }
    return done;
}

bool TemplateRules::enclose(Class made, Substitution &substitution)
{
    if (made.is_closure())
        return enclose(*made.closure(), substitution);
    /* ([temp.expl.spec]/5: an explicit specialization's members are its own,
       of no template of the class's) */
    if (made.explicitly() == Explicitly::Specialized)
        return false;
    Optional<Specialization> specialization = made.specialization();
    if (!specialization) {
        /* [temp.inst]/3: a member class */
        Optional<Declaration> owner = made.scope().owner();
        if (made.instantiated_from() && made.scope().is_block())
            return enclose_local(made, substitution);
        return made.instantiated_from() && owner && owner->as_class() &&
               enclose(*owner->as_class(), substitution);
    }
    /* [temp.class.spec.mfunc]/1: of a partial specialization, its
       parameters and the arguments deduced for them */
    Template of = specialization->of();
    OwnedArray<TemplateArgument> arguments;
    for (uint32_t i = 0; i < specialization->argument_count(); i++)
        arguments.append(specialization->argument(i));
    OwnedArray<TemplateArgument> deduced;
    auto partial =
        instantiated_from(of, made, arguments_of(arguments), deduced);
    if (!partial)
        return false;
    Template from = of;
    if (*partial)
        from = **partial;
    if (!from.pattern() || !from.pattern()->as_class())
        return false;
    if (*partial)
        substitution.enclosing(from.depth(), arguments_of(deduced));
    else
        substitution.enclosing(from.depth(), arguments_of(arguments));
    substitution.current_instantiation(*from.pattern()->as_class(), made);
    (void)enclose(of, substitution);
    return true;
}

Analysed<Optional<TemplateArgument>>
TemplateRules::default_argument(Template of, uint32_t i,
                                CheckedSpan<const TemplateArgument> earlier)
{
    TemplateParameter parameter = of.parameter(i);
    if (!parameter.default_argument)
        return Optional<TemplateArgument>();
    Substitution substitution(context, of.where(), of.depth(), earlier);
    (void)enclose(of, substitution);
    if (parameter.kind == TemplateParameterKind::Type) {
        auto type_substituted =
            substitution.type(context.bound_type(parameter.default_type));
        if (!type_substituted)
            return type_substituted.failure();
        Optional<Type> type = *type_substituted;
        if (!type && deducing)
            return Optional<TemplateArgument>();
        if (!type)
            return context.ill_formed(*parameter.default_argument, "temp.arg",
                                      "a default template argument invalid "
                                      "with the template's arguments");
        return Optional<TemplateArgument>(TemplateArgument::of_type(*type));
    }
    if (parameter.kind != TemplateParameterKind::NonType ||
        !parameter.default_value)
        return context.not_yet(*parameter.default_argument, "temp.arg",
                               "this default template-argument");
    auto type_substituted =
        substitution.type(context.bound_type(parameter.type));
    if (!type_substituted)
        return type_substituted.failure();
    Optional<Type> type = *type_substituted;
    if (!type && deducing)
        return Optional<TemplateArgument>();
    auto value =
        substitution.expression(context.expression(*parameter.default_value));
    if (!value)
        return value.failure();
    if (!type)
        return context.ill_formed(*parameter.default_argument, "temp.arg",
                                  "a default template argument invalid "
                                  "with the template's arguments");
    /* [temp.arg.nontype]/2: a converted constant expression of the
       parameter's type */
    auto constant = InitializationRules(context).converted_constant(
        *type, *value, "non-type template argument");
    if (!constant)
        return constant.failure();
    if (!*constant)
        return context.ill_formed(*parameter.default_argument,
                                  "temp.arg.nontype",
                                  "non-type template argument is not a "
                                  "constant expression");
    return Optional<TemplateArgument>(
        TemplateArgument::of_value(*type, **constant));
}

bool TemplateRules::own_arguments(
    uint16_t of_depth, uint32_t count,
    CheckedSpan<const TemplateArgument> arguments) const
{
    if (arguments.size() != count)
        return false;
    for (uint32_t i = 0; i < arguments.size(); i++) {
        const TemplateArgument &argument = arguments[i];
        TemplateParameterPosition position{.depth = of_depth,
                                           .index = static_cast<uint16_t>(i)};
        if (argument.kind == TemplateArgumentKind::Type) {
            /* (the parameter itself: `const T` is another type) */
            Type type = context.bound_type(argument.type);
            auto named = type.as_template_parameter();
            if (!named || !(*named == position) ||
                !(type.qualifiers() == CvQualifiers{}))
                return false;
            continue;
        }
        if (argument.kind != TemplateArgumentKind::Expression)
            return false;
        Expression e = context.expression(*argument.dependent);
        if (e.kind() != ExpressionKind::TemplateParameterValue ||
            !(e.template_parameter() == position))
            return false;
    }
    return true;
}

Type TemplateRules::dependent_class(
    Template of, CheckedSpan<const TemplateArgument> arguments)
{
    /* [temp.dep.type]/1: "in the definition of a primary class template
       ..., the name of the class template followed by the template
       argument list of the primary template ... enclosed in <>" names
       the current instantiation */
    bool own = own_arguments(of.depth(), of.parameter_count(), arguments);
    /* (the parameters by position: the name is used within the
       template's definition, the region of its class) */
    Optional<Declaration> pattern = of.pattern();
    bool inside = false;
    /* [temp.mem.func]/1: and in a member's definition outside it, its
       return type before the declarator-id too */
    if (own && pattern && context.nesting.member_defined == pattern)
        inside = true;
    if (own && pattern && pattern->as_class())
        for (Optional<Scope> region = context.scope(); region && !inside;
             region = region->enclosing()) {
            Optional<Declaration> owner = region->owner();
            inside = owner && *owner == *pattern;
        }
    if (inside)
        return Type::of_class(*pattern->as_class());
    return Specializations(context).written(of, arguments);
}

/* [temp.spec]/4, [temp.inst]/7: the specialization of the variable
   template `of` for `arguments`: its type substituted, and its
   initializer, copy-initialized ([dcl.init]/17) */
Analysed<Variable> TemplateRules::variable_specialization(
    Template of, CheckedSpan<const TemplateArgument> arguments, Location at)
{
    OwnedArray<TemplateArgument> copied;
    for (TemplateArgument argument : arguments)
        copied.append(argument);
    CheckedSpan<const TemplateArgument> kept(copied.data(), copied.size());
    Specializations published(context);
    if (auto made = published.find(of, kept))
        return *made->declaration().as_variable();
    if (of.first_partial())
        return context.not_yet(at, "temp.class.spec",
                               "a partial specialization of a variable "
                               "template");
    if (Checked checked = constraints_hold(of, kept, at); !checked)
        return checked.failure();
    Optional<Declaration> declared = of.pattern();
    if (!declared || !declared->as_variable())
        return context.not_yet(at, "temp.pre",
                               "a variable template declared without its "
                               "type");
    Variable pattern = *declared->as_variable();
    Substitution substitution(context, pattern.where(), of.depth(), kept);
    Type type = pattern.type();
    Optional<Expression> converted_initializer;
    if (pattern.declared_type().has_placeholder()) {
        auto deduced = substitution.deduced(pattern);
        if (!deduced)
            return deduced.failure();
        type = deduced->type;
        converted_initializer = deduced->initializer;
    } else {
        auto type_substituted = substitution.type(pattern.type());
        if (!type_substituted)
            return type_substituted.failure();
        if (!*type_substituted)
            return context.ill_formed(at, "temp.inst",
                                      "a variable template's type invalid with "
                                      "its arguments");
        type = **type_substituted;
    }
    Variable made =
        context.declare_hidden_variable(of.scope(), at, pattern.name(), type,
                                        {.duration = StorageDuration::Static,
                                         .constexpr_ = pattern.is_constexpr(),
                                         .internal = false,
                                         .defined = true,
                                         .inline_ = pattern.is_inline(),
                                         .constinit_ = pattern.is_constinit()});
    published.add(of, kept, made);
    context.instantiated_from(made, pattern);
    Optional<Expression> initializer = pattern.initializer();
    if (!initializer)
        return made;
    Analysed<Expression> value(*initializer);
    if (converted_initializer)
        value = *converted_initializer;
    else
        value = substitution.expression(*initializer);
    if (!value)
        return value.failure();
    Expression initial = *value;
    InitializationRules initialization(
        context, {.kind = InitializedEntity::Kind::Variable, .place = at});
    if (!(initial.type() == type)) {
        auto converted = initialization.copy_initialize(type, initial);
        if (!converted)
            return converted.failure();
        initial = *converted;
    }
    if (Checked checked = initialization.check_constexpr(at, made, initial);
        !checked)
        return checked.failure();
    if (Checked checked = initialization.check_constinit(at, made, initial);
        !checked)
        return checked.failure();
    context.initialize_variable(made, initial);
    return made;
}

Analysed<Class> TemplateRules::class_specialization(
    Template of, CheckedSpan<const TemplateArgument> arguments, Location at)
{
    Specializations published(context);
    if (auto made = published.find(of, arguments)) {
        Class c = *made->declaration().as_class();
        /* (failed before, and reported then) */
        if (c.instantiation() == Instantiation::Diagnosed)
            return Failed{Failure::Diagnosed};
        if (c.instantiation() == Instantiation::Unsupported)
            return Failed{Failure::Unsupported};
        return c;
    }
    /* (a constrained template's arguments kept apart from the caller's
       scratch frame: the evaluation may grow it, and they are published
       after) */
    OwnedArray<TemplateArgument> stable;
    if (of.constraint()) {
        for (TemplateArgument argument : arguments)
            stable.append(argument);
        arguments = {stable.data(), stable.size()};
    }
    if (Checked checked = constraints_hold(of, arguments, at); !checked)
        return checked.failure();
    /* (its class-key a definition's: the primary's, else a partial
       specialization's) */
    Optional<Declaration> declared = of.pattern();
    for (Optional<Template> partial = of.first_partial();
         partial && (!declared || !declared->as_class());
         partial = partial->next_partial())
        declared = partial->pattern();
    /* (a template only declared: an incomplete type, its class-key not
       kept and a definition's when one comes) */
    Name name = of.name();
    ClassKey key = ClassKey::Class;
    if (declared && declared->as_class()) {
        name = declared->as_class()->name();
        key = declared->as_class()->key();
    }
    /* [temp.spec]/4: the specialization is a class of the template's
       scope that no lookup finds by its name (the template is found);
       [temp.inst]/2: declared alone, defined where a complete type is
       needed (complete) */
    Class made =
        context.declare_hidden_class(of.scope(), of.where(), name, key);
    published.add(of, arguments, made);
    return made;
}

Checked TemplateRules::complete(Type type)
{
    Type named = type;
    while (auto array = named.as_array())
        named = array->element();
    auto c = named.as_class();
    if (!c)
        return done;
    return complete(*c);
}

/* [temp.inst]/2: "the class template specialization is implicitly
   instantiated when the specialization is referenced in a context that
   requires a completely-defined object type or when the completeness of
   the class type affects the semantics of the program" */
Checked TemplateRules::complete(Class c)
{
    Optional<Specialization> specialization = c.specialization();
    Optional<Declaration> member = c.instantiated_from();
    if ((!specialization && !member) ||
        c.explicitly() == Explicitly::Specialized)
        return done;
    switch (c.instantiation()) {
    /* (Awaited: a member's alone) */
    case Instantiation::Awaited:
    case Instantiation::Defining:
    case Instantiation::Defined:
        return done;
    case Instantiation::Diagnosed:
        return Failed{Failure::Diagnosed};
    case Instantiation::Unsupported:
        return Failed{Failure::Unsupported};
    case Instantiation::NotBegun:
        break;
    }
    if (member) {
        /* [temp.inst]/3: a member class, from the template's member class
           (one not defined yet leaves it incomplete) */
        Class pattern = *member->as_class();
        if (!pattern.is_defined())
            return done;
        Substitution substitution(context, pattern.where());
        if (!enclose(*c.scope().owner()->as_class(), substitution))
            return context.not_yet(pattern.where(), "temp.inst",
                                   "this member class's definition");
        return defined_from(substitution, pattern, c);
    }
    Template of = specialization->of();
    OwnedArray<TemplateArgument> arguments;
    for (uint32_t i = 0; i < specialization->argument_count(); i++)
        arguments.append(specialization->argument(i));
    /* [temp.class.spec.match]/1: from a partial specialization that
       matches, with its deduced arguments, or from the primary */
    OwnedArray<TemplateArgument> deduced;
    auto partial = instantiated_from(of, c, arguments_of(arguments), deduced);
    if (!partial)
        return partial.failure();
    Template from = of;
    CheckedSpan<const TemplateArgument> given = arguments_of(arguments);
    if (*partial) {
        from = **partial;
        given = arguments_of(deduced);
    }
    Optional<Declaration> defined = from.pattern();
    /* (of a template not defined yet, an incomplete type: the use that
       needs it complete says so) */
    if (!defined || !Type::of_class(*defined->as_class()).is_complete())
        return done;
    Class pattern = *defined->as_class();
    Substitution substitution(context, pattern.where(), from.depth(), given);
    (void)enclose(of, substitution);
    return defined_from(substitution, pattern, c);
}

/* [temp.inst]/2: `made`, defined as `pattern` is, once */
Checked TemplateRules::defined_from(Substitution &substitution, Class pattern,
                                    Class made)
{
    substitution.current_instantiation(pattern, made);
    Specializations published(context);
    published.instantiation(made, Instantiation::Defining);
    made.instantiate_from(context, pattern);
    if (Checked checked = instantiate_class(substitution, pattern, made);
        !checked) {
        Instantiation state = Instantiation::Unsupported;
        if (checked.failure().why == Failure::Diagnosed)
            state = Instantiation::Diagnosed;
        published.instantiation(made, state);
        return checked.failure();
    }
    published.instantiation(made, Instantiation::Defined);
    if (made.explicitly() == Explicitly::InstantiatedElsewhere)
        for (Declaration member : made.members())
            published.instantiated_elsewhere(member);
    return done;
}

/* [temp.inst]/3: the friends' declarations are instantiated with the
   class: one declared elsewhere is befriended as it is; one a definition
   here first declared (hidden) is made with the class's arguments, its
   body where it is used */
Checked TemplateRules::instantiate_friends(Substitution &substitution,
                                           Class pattern, Class made)
{
    for (Optional<FriendIndex> f = pattern.first_friend(); f;) {
        Declaration friend_ = context.next_friend(f);
        auto t = friend_.as_template();
        if (t && t->pattern() && friend_.is_hidden())
            return context.not_yet(pattern.where(), "temp.friend",
                                   "a friend function template defined in a "
                                   "class template instantiated");
        auto function = friend_.as_function();
        if (!function || !friend_.is_hidden()) {
            context.befriend(made, friend_);
            continue;
        }
        auto returns_substituted =
            substitution.type(function->declared_return_type());
        if (!returns_substituted)
            return returns_substituted.failure();
        Optional<Type> returns = *returns_substituted;
        auto substituted = substitution.parameters(*function);
        if (!substituted)
            return substituted.failure();
        Optional<FunctionParameters> parameters = *substituted;
        if (!returns || !parameters)
            return context.ill_formed(pattern.where(), "temp.inst",
                                      "a friend's type invalid with the "
                                      "template's arguments");
        if (context.hidden_friend(function->scope(), function->name(),
                                  context.parameter_list(*parameters)))
            return context.not_yet(pattern.where(), "temp.friend",
                                   "a friend function two specializations "
                                   "declare");
        Function declared = context.declare_hidden_function(
            function->scope(), function->where(), function->name(), *returns,
            *parameters, function->constexpr_kind());
        declared.mark_inline(context);
        if (function->is_defaulted())
            (void)ComparisonRules(context, made).declared(declared, made);
        declared.mark_friend_of_instance(context, made);
        context.instantiated_from(declared, *function);
        context.befriend(made, declared);
    }
    return done;
}

Checked TemplateRules::instantiate_class(Substitution &substitution,
                                         Class pattern, Class made)
{
    ImmediateAccess immediate(context);
    Diagnostics::NotImmediate reported(context);
    if (port::stack_guard_low())
        return context.not_yet(pattern.where(), "temp.inst",
                               "an instantiation nested deeper than the "
                               "stack allows");
    if (context.instantiation_depth >= instantiation_limit)
        return context.ill_formed(pattern.where(), "temp.inst",
                                  "recursive template instantiation "
                                  "exceeded maximum depth of 1024");
    Restore<uint32_t> deeper(context.instantiation_depth,
                             context.instantiation_depth + 1);
    if (Checked befriended = instantiate_friends(substitution, pattern, made);
        !befriended)
        return befriended;
    /* [class.derived]/2: the bases, substituted, in the order written
       (the dependent ones among the others by their position); each
       complete before any is added, so that the bases are one run */
    struct MadeBase {
        Class base;
        MemberAccess access;
        Location where;
        bool virtual_;
    };
    OwnedArray<MadeBase> bases;
    uint32_t next_dependent = 0;
    uint32_t written = 0;
    BaseList plain = pattern.bases();
    auto plain_base = plain.begin();
    while (plain_base != plain.end() ||
           next_dependent < pattern.dependent_base_count()) {
        Type pattern_type = Type::placeholder();
        MemberAccess access = MemberAccess::Public;
        Location where = pattern.where();
        bool virtual_ = false;
        if (next_dependent < pattern.dependent_base_count() &&
            pattern.dependent_base(next_dependent).position == written) {
            Class::DependentBase d = pattern.dependent_base(next_dependent++);
            pattern_type = d.type;
            access = d.access;
            where = d.where;
            virtual_ = d.virtual_;
        } else {
            BaseClass b = *plain_base;
            ++plain_base;
            pattern_type = Type::of_class(b.base);
            access = b.access;
            where = b.where;
            virtual_ = b.virtual_;
        }
        written++;
        auto type_substituted = substitution.type(pattern_type);
        if (!type_substituted)
            return type_substituted.failure();
        Optional<Type> type = *type_substituted;
        if (!type || !type->as_class())
            return context.ill_formed(where, "class.derived",
                                      "a base class invalid with the "
                                      "template's arguments");
        Class base = *type->as_class();
        if (Checked complete_base = complete(base); !complete_base)
            return complete_base.failure();
        if (!base.is_defined())
            return context.ill_formed(where, "class.derived",
                                      "base class has incomplete type");
        bases.append({.base = base,
                      .access = access,
                      .where = where,
                      .virtual_ = virtual_});
    }
    if (Checked aligned = instantiate_alignment(substitution, pattern, made,
                                                Type::of_class(made));
        !aligned)
        return aligned.failure();
    for (MadeBase base : bases)
        context.add_base(made, base.base, base.access, base.where,
                         base.virtual_);
    context.bases_complete(made);
    {
        /* [temp.inst]/3: "The implicit instantiation of a class template
           specialization causes the implicit instantiation of the
           declarations, but not of the definitions, ... of the class
           member functions, member classes, scoped member enumerations,
           static data members, member templates, and friends" */
        EnteredScope body(context, made.members());
        for (Declaration member : pattern.members()) {
            /* (an inherited constructor: made from the specialization's own
               using-declaration, below) */
            if (auto f = member.as_function(); f && f->inherited_from())
                continue;
            if (Checked checked =
                    instantiate_member(substitution, made, member);
                !checked)
                return checked.failure();
        }
    }
    /* [class.mem]/7: complete at its closing brace */
    SpecialMemberRules(context).inherit_constructors(made);
    if (Checked laid_out = DeclarationRules(context).close_layout(made);
        !laid_out)
        return laid_out.failure();
    context.define_class(made);
    AllocationRules(context).completed_class_deallocation(made);
    DeclarationRules::overriders_deleted_alike(context, made);
    if (Checked aligned =
            strict_enough(context, made.where(), made.symbol_attributes(),
                          Type::of_class(made));
        !aligned)
        return aligned.failure();
    /* [class.mem]/10: the default member initializers, substituted (an
       anonymous union's with those of the class it is in) */
    if (!pattern.anonymous_object())
        if (Checked checked = instantiate_initializers(substitution, made);
            !checked)
            return checked;
    if (Checked checked = DeclarationRules::exceptions_no_laxer(context, made);
        !checked)
        return checked;
    if (Checked compared = ComparisonRules(context, made).define(made);
        !compared)
        return compared;
    /* (a constexpr destructor's body now, for constant evaluation; another
       one's when an object is known to be made, [temp.inst]/4) */
    if (auto destructor = made.provided_destructor();
        destructor && destructor->constexpr_kind() != ConstexprKind::None)
        if (Checked defined = define(*destructor); !defined)
            return defined.failure();
    return done;
}

Checked TemplateRules::instantiate_initializers(Substitution &substitution,
                                                Class members)
{
    for (Declaration member : members.members()) {
        auto data = member.as_data_member();
        if (!data)
            continue;
        if (auto inner = data->anonymous_class())
            if (Checked checked =
                    instantiate_initializers(substitution, *inner);
                !checked)
                return checked;
        auto origin = member.instantiated_from();
        if (!origin)
            continue;
        Optional<Expression> initializer =
            origin->as_data_member()->default_initializer();
        if (!initializer)
            continue;
        MemberInitializerScope scope(context, members);
        ClosureIndex closures = context.next_closure();
        auto value = substitution.expression(*initializer);
        if (!value)
            return value.failure();
        context.closures_written_in(closures, *data, 0);
        if (members.local_type())
            LocalClassRules(context).initializer(*value, data->type());
        context.default_member_initializer(*data, *value);
    }
    return done;
}

Checked TemplateRules::instantiate_explicit(Substitution &substitution,
                                            Function pattern, Function made)
{
    if (pattern.is_explicit())
        made.mark_explicit(context);
    auto condition = pattern.explicit_condition();
    if (!condition)
        return done;
    uint32_t errors = context.errors();
    auto value = substitution.expression(*condition);
    if (!value)
        return value.failure();
    /* (a function it calls was ill-formed when instantiated: clang's note
       where the constructor is used is not made yet) */
    if (context.errors() != errors)
        return context.not_yet(value->where(), "dcl.fct.spec",
                               "an explicit-specifier ill-formed with the "
                               "template's arguments");
    auto known = ExpressionRules(context).exception_specification(
        value->where(), *value, "explicit specifier argument");
    if (!known)
        return known.failure();
    if (known->state == ExceptionState::Dependent)
        made.explicit_if(context, *value);
    else if (known->non_throwing)
        made.mark_explicit(context);
    return done;
}

Checked TemplateRules::instantiate_alignment(Substitution &substitution,
                                             Declaration pattern,
                                             Declaration made, Type type)
{
    SymbolAttributes of_pattern = pattern.symbol_attributes();
    if (!of_pattern.asks_alignment())
        return done;
    SymbolAttributes asked;
    asked.alignas_ = of_pattern.alignas_;
    asked.alignment = of_pattern.alignment;
    asked.packed = of_pattern.packed;
    asked.alignment_limit = of_pattern.alignment_limit;
    asked.alias_alignment = of_pattern.alias_alignment;
    if (of_pattern.dependent_alignment) {
        auto value = substitution.expression(
            context.expression(*of_pattern.dependent_alignment));
        if (!value)
            return value.failure();
        /* (of a member template's class, for its own instantiation) */
        if (value->is_type_dependent() || value->is_value_dependent()) {
            asked.dependent_alignment = value->index();
        } else {
            auto bytes =
                alignment_value(context, made.where(), *value, asked.alignas_);
            if (!bytes)
                return bytes.failure();
            asked.alignment = std::max(asked.alignment, *bytes);
        }
    }
    if (!made.as_class())
        if (Checked checked = strict_enough(context, made.where(), asked, type);
            !checked)
            return checked;
    made.add_symbol_attributes(context, asked);
    return done;
}

/* (a body may instantiate another class: the list grows as it is walked) */
Checked TemplateRules::instantiate_member(Substitution &substitution,
                                          Class made, Declaration member)
{
    Location at = member.where();
    if (auto data = member.as_data_member()) {
        auto type_substituted = substitution.type(data->type());
        if (!type_substituted)
            return type_substituted.failure();
        Optional<Type> type = *type_substituted;
        if (!type)
            return context.ill_formed(at, "temp.inst",
                                      "a data member's type invalid with the "
                                      "template's arguments");
        /* [class.mem]/7: a non-static data member's type is complete */
        if (Checked complete_type = complete(*type); !complete_type)
            return complete_type.failure();
        if (Checked checked =
                not_abstract(context, at, *type, AbstractUse::DataMember);
            !checked)
            return checked;
        if (Checked checked = DeclarationRules(context).no_reference_in_union(
                made, at, member.name(), *type);
            !checked)
            return checked;
        DataMember declared = context.declare_data_member(
            at, member.name(), *type, data->is_mutable());
        if (data->bit_width())
            context.make_bit_field(declared, data->bit_width());
        context.member_accessed(declared, member.member_access(),
                                member.access_written());
        context.data_member_accessed(made, member.member_access());
        context.instantiated_from(declared, member);
        if (data->anonymous_class()) {
            type->as_class()->become_anonymous(context, declared);
            if (Checked bound = DeclarationRules(context).bind_anonymous(
                    *type->as_class(), "union");
                !bound)
                return bound;
            DeclarationRules(context).names_accessed(*type->as_class(),
                                                     member.member_access(),
                                                     member.access_written());
        }
        return instantiate_alignment(substitution, member, declared, *type);
    }
    if (auto function = member.as_function()) {
        auto returns_substituted =
            substitution.type(function->declared_return_type());
        if (!returns_substituted)
            return returns_substituted.failure();
        Optional<Type> returns = *returns_substituted;
        Optional<FunctionParameters> parameters;
        if (returns) {
            auto substituted = substitution.parameters(*function);
            if (!substituted)
                return substituted.failure();
            parameters = *substituted;
        }
        if (!parameters)
            return context.ill_formed(at, "temp.inst",
                                      "a member function's type invalid "
                                      "with the template's arguments");
        Function declared =
            context.declare_function(at, member.name(), *returns, *parameters,
                                     false, function->constexpr_kind(), false);
        if (function->is_static_member())
            declared.mark_static_member(context);
        if (member.name().is_destructor())
            declared.mark_destructor_of(context, made);
        else if (function->is_constructor())
            declared.mark_constructor_of(context, made);
        if (declared.object_class() && !declared.is_constructor())
            if (Checked checked =
                    DeclarationRules::instantiated_virtual_function(
                        context, declared, made, *function);
                !checked)
                return checked.failure();
        if (function->is_explicit())
            declared.mark_explicit(context);
        if (function->is_defaulted() &&
            ComparisonRules::is_comparison(function->name()))
            (void)ComparisonRules(context, made).declared(declared, made);
        else if (function->is_defaulted())
            declared.mark_defaulted_in(context, made);
        if (function->is_deleted())
            declared.mark_deleted(context, function->deleted_message());
        if (Checked explicit_ =
                instantiate_explicit(substitution, *function, declared);
            !explicit_)
            return explicit_.failure();
        /* [temp.inst]/4: defined where it is used, as an inline function
           is */
        declared.mark_inline(context);
        context.member_accessed(declared, member.member_access(),
                                member.access_written());
        context.instantiated_from(declared, member);
        return done;
    }
    /* [temp.inst]/3: a member template's declaration, with the class's
       arguments: a template of the specialization, its own parameters
       left ([temp.mem]/1) */
    if (auto t = member.as_template()) {
        /* a member class template: its specializations made with the
           class's arguments too (enclose) */
        if ((t->templated() == DeclarationKind::Class ||
             t->templated() == DeclarationKind::TypeAlias) &&
            t->pattern()) {
            Template made_template = context.declare_member_template(
                at, member.name(), *t, *t->pattern());
            context.member_accessed(made_template, member.member_access(),
                                    member.access_written());
            context.instantiated_from(made_template, member);
            return done;
        }
        if (t->templated() != DeclarationKind::Function || !t->pattern())
            return context.not_yet(at, "temp.mem",
                                   "a member class or variable template of "
                                   "a class template instantiated");
        Function pattern = *t->pattern()->as_function();
        auto returns_substituted =
            substitution.type(pattern.declared_return_type());
        if (!returns_substituted)
            return returns_substituted.failure();
        Optional<Type> returns = *returns_substituted;
        Optional<FunctionParameters> parameters;
        if (returns) {
            auto substituted = substitution.parameters(pattern);
            if (!substituted)
                return substituted.failure();
            parameters = *substituted;
        }
        if (!parameters)
            return context.ill_formed(at, "temp.inst",
                                      "a member function template's type "
                                      "invalid with the template's "
                                      "arguments");
        Function declared = context.declare_hidden_function(
            made.members(), at, member.name(), *returns, *parameters,
            pattern.constexpr_kind());
        if (pattern.is_static_member())
            declared.mark_static_member(context);
        if (pattern.is_constructor())
            declared.mark_constructor_template_of(context, made);
        if (pattern.is_deleted())
            declared.mark_deleted(context, pattern.deleted_message());
        if (Checked explicit_ =
                instantiate_explicit(substitution, pattern, declared);
            !explicit_)
            return explicit_.failure();
        declared.mark_inline(context);
        context.instantiated_from(declared, pattern);
        Template made_template =
            context.declare_member_template(at, member.name(), *t, declared);
        context.member_accessed(made_template, member.member_access(),
                                member.access_written());
        context.instantiated_from(made_template, member);
        return DeclarationRules(context).hide_equivalent_templates(
            at, made_template);
    }
    if (auto using_ = member.as_base_using()) {
        auto substituted = substitution.type(using_->qualifier);
        if (!substituted)
            return substituted.failure();
        if (!*substituted)
            return context.ill_formed(at, "namespace.udecl",
                                      "a using-declaration's class invalid "
                                      "with the template's arguments");
        auto base = (*substituted)->as_class();
        if (!base)
            return context.ill_formed(at, "namespace.udecl",
                                      "'{}' is not a class", **substituted);
        return DeclarationRules(context).instantiated_using(made, member,
                                                            *base);
    }
    /* [temp.res]/8: a static_assert, evaluated with these arguments (kept
       again when they are an enclosing template's parameters) */
    if (auto assertion = member.as_static_assert()) {
        auto condition = substitution.expression(assertion->condition);
        if (!condition)
            return condition.failure();
        if (condition->is_type_dependent() || condition->is_value_dependent()) {
            context.keep_static_assert(
                at, {.condition = *condition, .written = assertion->written});
            return done;
        }
        return DeclarationRules(context).static_assert_holds(
            StaticAssertDeclaration(SyntaxRef(NodeIndex(assertion->written))),
            *condition);
    }
    /* [temp.inst]/3: a static data member's declaration; its in-class
       initializer with it (clang's: the value a constant use reads) */
    if (auto variable = member.as_variable()) {
        Optional<Type> type;
        Optional<Expression> converted_initializer;
        if (variable->declared_type().has_placeholder()) {
            auto deduced = substitution.deduced(*variable);
            if (!deduced)
                return deduced.failure();
            type = deduced->type;
            converted_initializer = deduced->initializer;
        } else {
            auto type_substituted = substitution.type(variable->type());
            if (!type_substituted)
                return type_substituted.failure();
            type = *type_substituted;
        }
        if (!type)
            return context.ill_formed(at, "temp.inst",
                                      "a static data member's type invalid "
                                      "with the template's arguments");
        /* [temp.inst]/3: a static data member's definition is instantiated
           where it is used: here an inline one's initialization that its
           class's constructor is to do, the class not complete yet */
        Type element = *type;
        while (auto array = element.as_array())
            element = array->element();
        bool later = !variable->initializer() && element.as_class();
        /* [dcl.constexpr]/1: a constexpr static data member is inline */
        Variable declared = context.declare_variable(
            at, member.name(), *type,
            {.duration = StorageDuration::Static,
             .constexpr_ = variable->is_constexpr(),
             .internal = false,
             .defined = !later && variable->is_defined() &&
                        !variable->is_defined_outside(),
             .inline_ = variable->is_inline() || variable->is_constexpr(),
             .constinit_ = variable->is_constinit()});
        context.member_accessed(declared, member.member_access(),
                                member.access_written());
        context.instantiated_from(declared, member);
        if (Checked aligned =
                instantiate_alignment(substitution, member, declared, *type);
            !aligned)
            return aligned.failure();
        Optional<Expression> initializer = variable->initializer();
        if (!initializer || variable->is_initialized_outside())
            return done;
        /* [class.static.data]/4: "If a non-volatile non-inline const static
           data member is of integral or enumeration type, its declaration
           in the class definition can specify a brace-or-equal-initializer" */
        if (!declared.is_inline() && !variable->is_defined() &&
            !type->is_integral() && !type->is_enumeration() &&
            !type->is_dependent())
            return context.ill_formed(at, "class.static.data",
                                      "in-class initializer for static data "
                                      "member of type '{}' requires "
                                      "'constexpr' specifier",
                                      *type);
        Analysed<Expression> value(*initializer);
        if (converted_initializer)
            value = *converted_initializer;
        else
            value = substitution.expression(*initializer);
        if (!value)
            return value.failure();
        Expression initial = *value;
        /* [dcl.init]/17: copy-initialized (the pattern's conversion was to
           a dependent type) */
        InitializationRules initialization(
            context, {.kind = InitializedEntity::Kind::Variable,
                      .written = SyntaxElement()});
        if (!(initial.type() == *type)) {
            auto converted = initialization.copy_initialize(*type, initial);
            if (!converted)
                return converted.failure();
            initial = *converted;
        }
        if (Checked checked =
                initialization.check_constexpr(at, declared, initial);
            !checked)
            return checked.failure();
        if (Checked checked =
                initialization.check_constinit(at, declared, initial);
            !checked)
            return checked.failure();
        context.initialize_variable(declared, initial);
        return done;
    }
    if (auto aliased = member.as_type_alias()) {
        auto type_substituted = substitution.type(*aliased);
        if (!type_substituted)
            return type_substituted.failure();
        Optional<Type> type = *type_substituted;
        if (!type)
            return context.ill_formed(at, "temp.inst",
                                      "a member typedef's type invalid with "
                                      "the template's arguments");
        context.declare_type_alias(at, member.name(), *type);
        return done;
    }
    /* [temp.inst]/3: a member class's declaration (its definition where it
       must be complete), and an enumeration with its enumerators */
    if (auto pattern = member.as_class()) {
        Class declared =
            context.declare_class(at, member.name(), pattern->key());
        context.member_accessed(declared, member.member_access(),
                                member.access_written());
        context.instantiated_from(declared, member);
        return done;
    }
    if (auto pattern = member.as_enumeration())
        return DeclarationRules(context).instantiated_enumeration(substitution,
                                                                  *pattern);
    /* (with its enumeration) */
    if (member.as_enumerator())
        return done;
    return context.not_yet(at, "temp.inst",
                           "this member of a class template instantiated");
}

} // namespace cplusplus::sema2
