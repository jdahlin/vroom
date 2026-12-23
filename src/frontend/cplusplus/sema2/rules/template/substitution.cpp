/*
 * substitution.cpp: [temp.inst] the substitution of a specialization's
 * template arguments into its pattern's types, expressions and
 * statements.
 *
 * A dependent node ([temp.dep]) is rebuilt by the rule that built it, on
 * the substituted operands: [temp.res]/1's two phases, the names that do
 * not depend bound where the template is defined, the others where it is
 * instantiated.  A node that does not depend is kept, or copied with the
 * children that changed (a pattern's variable is the instantiation's).
 * sema1 analysed the syntax again under a binding (sema/instantiation.cpp);
 * only its order and limits are kept (instantiation.cpp here).
 */
#include "../expression/source-location.h"
#include "../declaration/atomic-type.h"
#include "../declaration/type-transformation.h"
#include "../class/abstract-classes.h"
#include "../../context/statement-nodes.h"
#include "../../context/specializations.h"
#include "class-deduction.h"
#include "templates.h"
#include "../basic/argument-dependent-lookup.h"
#include "../expression/lambda.h"
#include "../../context/expression-nodes.h"
#include "../basic/name-lookup.h"
#include "../conversion/standard-conversions.h"
#include "../basic/qualified-lookup.h"
#include "../class/access.h"
#include "../class/member-lookup.h"
#include "../declaration/declarations.h"
#include "../expression/decltype-operand.h"
#include "../expression/decltype-type.h"
#include "../expression/constant-expression.h"
#include "../expression/expressions.h"
#include "../initialization/initialization.h"
#include "../overload/overloaded-address.h"
#include "../statement/range-for.h"
#include "../statement/statements.h"

namespace cplusplus::sema2
{

/* whether no statement after one of this kind names what it declares: a
   failed statement's declarations have no counterpart to be substituted
   for, so only past such a one does an instantiated block go on */
static bool declares_nothing_after(StatementKind kind)
{
    switch (kind) {
    case StatementKind::Compound:
    case StatementKind::Return:
    case StatementKind::Expression:
    case StatementKind::If:
    case StatementKind::While:
    case StatementKind::Do:
    case StatementKind::For:
    case StatementKind::RangeFor:
    case StatementKind::Switch:
    case StatementKind::Try:
    case StatementKind::Assembly:
    case StatementKind::StaticAssert:
        return true;
    default:
        return false;
    }
}

/* a substituted type: `t` */
static Substituted<Type> made(Type t)
{
    return Optional<Type>(t);
}

/* [temp.deduct]/8: none, the arguments make the type invalid (nothing
   is reported) */
static Substituted<Type> invalid()
{
    return Optional<Type>();
}

/* [dcl.fct]/6: a function type with a cv-qualifier-seq or a ref-qualifier,
   which no pointer or reference is to */
static bool of_object_function(Type t)
{
    auto function = t.as_function_type();
    return function && function->qualifiers().of_object();
}

/* [temp.inst]/1, [temp.deduct]/8: a type with the arguments in place;
   none for one the arguments make invalid (/11.1-/11.11: a pointer to a
   reference, a reference to void, an array of them or of functions); a
   failure, reported, of what substituting it instantiated */
Substituted<Type> Substitution::type_keeping(Type pattern,
                                             AliasAlignment &alias)
{
    Restore<Optional<AliasAlignment &>> keeps(keeps_alias, alias);
    Restore<bool> drops(drops_alias, false);
    return type(pattern);
}

Checked Substitution::reached_alias(AliasAlignment alias)
{
    if (!alias || drops_alias)
        return done;
    if (!keeps_alias)
        return context.not_yet(point, "temp.inst",
                               "a dependent name of a typedef-name of "
                               "another alignment");
    *keeps_alias = alias;
    return done;
}

Substituted<Type> Substitution::type(Type pattern)
{
    if (!pattern.is_instantiation_dependent() && instances.empty() &&
        bindings.empty() && !outside_of && !pattern.is_variably_modified())
        return made(pattern);
    /* (a complex type's part is never dependent) */
    if (pattern.form() == TypeForm::Fundamental || pattern.as_complex())
        return made(pattern);
    if (outside_of) {
        Optional<Declaration> named;
        if (auto enumeration = pattern.as_enumeration())
            named = *enumeration;
        else if (auto c = pattern.as_class())
            named = *c;
        if (named && within_outside(*named)) {
            auto found = type_outside(*named);
            if (!found || !*found)
                return found;
            return made(context.qualified(**found, pattern.qualifiers()));
        }
    }
    if (auto enumeration = pattern.as_enumeration()) {
        if (Checked found = member_specialization(*enumeration); !found)
            return found.failure();
        if (auto instance = instance_of(*enumeration))
            return made(Type::of_enumeration(*instance->as_enumeration())
                            .qualified(pattern.qualifiers()));
        return made(pattern);
    }
    if (pattern.form() == TypeForm::Class) {
        if (Checked found = member_specialization(*pattern.as_class()); !found)
            return found.failure();
        /* [temp.dep.type]/1: the current instantiation */
        if (auto instance = instance_of(*pattern.as_class()))
            return made(Type::of_class(*instance->as_class())
                            .qualified(pattern.qualifiers()));
        return made(pattern);
    }
    if (auto function = pattern.as_function_type()) {
        if (!pattern.is_instantiation_dependent())
            return made(pattern);
        if (pattern.qualifiers() != CvQualifiers{})
            return context.not_yet(point, "temp.inst",
                                   "a qualified dependent function type "
                                   "substituted");
        return function_type(*function);
    }
    if (auto array = pattern.as_array()) {
        auto item = type(array->element());
        if (!item)
            return item.failure();
        if (!*item || (*item)->as_reference() || (*item)->is_void() ||
            (*item)->as_function_type() || abstract_class(**item))
            return invalid();
        if (array->has_dependent_bound()) {
            ExpressionIndex written = array->dependent_bound();
            Optional<Expression> substituted;
            /* [ext:clang_vla]: written in a function body */
            if (context.vla.is_dependent_bound(written) ||
                context.vla.is_refused_bound(written)) {
                auto held = variable_bound(written);
                if (!held)
                    return held.failure();
                if (held->run_time) {
                    if (context.vla.is_refused_bound(written))
                        return context.not_yet(
                            point, "ext:clang_vla",
                            "a variably modified parameter of a template");
                    return made(context.variable_array_of(**item, held->to));
                }
                substituted = held->to;
            }
            Analysed<Optional<Expression>> bound = substituted;
            if (!substituted)
                bound = trapped(context.expression(written));
            if (!bound)
                return bound.failure();
            if (!*bound)
                return invalid();
            if ((*bound)->is_value_dependent())
                return made(context.dependent_array_of(**item, **bound));
            /* [dcl.array]/1: "a converted constant expression of type
               std::size_t" */
            Diagnostics::Trap trap(context);
            auto value = InitializationRules(context).converted_constant(
                Type::fundamental(context.size_type()), **bound, "array size");
            if (!value && value.failure().why == Failure::Diagnosed &&
                trap.sprung())
                return invalid();
            if (!value)
                return value.failure();
            /* [dcl.array]/1: "its value shall be greater than zero" */
            if (!*value || (**value == ConstantValue{} && !empty_arrays) ||
                (**value).bits() > UINT32_MAX)
                return invalid();
            return made(
                context.array_of(**item, static_cast<uint32_t>((**value).low)));
        }
        if (array->is_variable()) {
            auto bound = variable_bound(array->variable_bound());
            if (!bound)
                return bound.failure();
            return made(context.variable_array_of(**item, bound->to));
        }
        if (array->has_bound())
            return made(context.array_of(**item, array->bound()));
        return made(context.array_of(**item, none_value));
    }
    CvQualifiers cv = pattern.qualifiers();
    Type unqualified = pattern.unqualified();
    if (unqualified.is_undeduced())
        return context.not_yet(point, "temp.inst",
                               "the type of a dependent expression "
                               "substituted");
    if (auto position = unqualified.as_template_parameter()) {
        Optional<TemplateArgument> found = argument(*position);
        if (!found)
            return made(pattern);
        const TemplateArgument &argument = *found;
        if (argument.kind != TemplateArgumentKind::Type)
            return invalid();
        Type argument_type = context.bound_type(argument.type);
        /* [dcl.ref]/1: "Cv-qualified references are ill-formed except
           when the cv-qualifiers are introduced through the use of a
           typedef-name ([dcl.typedef], [temp.param]) or decltype-specifier
           ([dcl.type.decltype]), in which case the cv-qualifiers are
           ignored"; [dcl.fct]/7 a function type's likewise */
        if (argument_type.as_reference() || argument_type.as_function_type())
            return made(argument_type);
        /* (of an array, its elements', [basic.type.qualifier]/3) */
        return made(context.qualified(argument_type, cv));
    }
    if (auto constraint = unqualified.placeholder_constraint()) {
        /* [temp.inst]: the type-constraint's arguments substituted */
        ScratchFrame<TemplateArgument> given(context.scratch);
        auto valid = substituted_complete_arguments(*constraint, given);
        if (!valid)
            return valid.failure();
        if (!*valid)
            return invalid();
        Template of = context.specialization(*constraint).of();
        Type written = Specializations(context).written(of, given.span());
        Type base = Type::placeholder();
        if (unqualified.is_decltype_auto())
            base = context.decltype_auto();
        return made(context
                        .constrained_placeholder(
                            base, written.as_dependent_specialization().value())
                        .qualified(cv));
    }
    if (unqualified.is_decltype_auto())
        return made(pattern);
    if (auto pointer = unqualified.as_pointer()) {
        auto pointee = type(pointer->pointee());
        if (!pointee)
            return pointee.failure();
        if (!*pointee || (*pointee)->as_reference() ||
            of_object_function(**pointee))
            return invalid();
        return made(context.pointer_to(**pointee).qualified(cv));
    }
    if (unqualified.is_dependent_bit_int())
        return bit_int_type_of(unqualified, cv);
    if (auto vector = unqualified.as_vector())
        return vector_type(*vector, cv);
    if (auto atomic = unqualified.as_atomic()) {
        auto value = type(atomic->value());
        if (!value)
            return value.failure();
        if (!*value)
            return invalid();
        auto fault = atomic_value_fault(context, **value);
        if (!fault)
            return fault.failure();
        if (*fault)
            return invalid();
        return made(context.atomic_of(**value).qualified(cv));
    }
    if (auto pointer = unqualified.as_member_pointer()) {
        auto of = type(pointer->class_type());
        if (!of)
            return of.failure();
        auto member = type(pointer->member_type());
        if (!member)
            return member.failure();
        /* [temp.deduct]/11: a "pointer to member of T" of a T that is no
           class type is invalid; [dcl.mptr]/3: nor to a member of
           reference type or cv void */
        if (!*of || !*member ||
            (!(*of)->as_class() && !(*of)->is_dependent()) ||
            (*member)->as_reference() || (*member)->is_void())
            return invalid();
        return made(context.member_pointer_to((*of)->unqualified(), **member)
                        .qualified(cv));
    }
    if (auto reference = pattern.as_reference()) {
        auto referred = type(reference->referred());
        if (!referred)
            return referred.failure();
        if (!*referred || (*referred)->is_void() ||
            of_object_function(**referred))
            return invalid();
        /* [dcl.ref]/6: reference collapsing */
        return made(context.reference_to(**referred, reference->is_lvalue()));
    }
    if (auto specialization = unqualified.as_dependent_specialization()) {
        auto instance = specialization_type(*specialization);
        if (!instance)
            return instance.failure();
        if (!*instance)
            return invalid();
        /* (an array's are its elements', [basic.type.qualifier]/3; a
           reference's or function type's, ignored) */
        if ((*instance)->as_reference() || (*instance)->as_function_type())
            return made(**instance);
        return made(context.qualified(**instance, cv));
    }
    if (auto dependent = unqualified.as_dependent_name()) {
        auto named = member_type(unqualified);
        if (!named)
            return named.failure();
        if (!*named)
            return invalid();
        /* (cv-qualifiers on a reference or function type named through a
           typedef-name are ignored: [dcl.ref]/1, [dcl.fct]/7) */
        if ((*named)->as_reference() || (*named)->as_function_type())
            return made(**named);
        return made(context.qualified(**named, cv));
    }
    if (unqualified.as_pack_indexed())
        return pack_indexed_type(unqualified, cv);
    if (auto operand = unqualified.as_dependent_decltype())
        return decltype_type(context.expression(*operand), cv);
    /* [ext:clang_type_traits]: a transformation, of the substituted type */
    if (auto transformation = unqualified.as_transformation()) {
        auto operand = type(transformation->operand);
        if (!operand)
            return operand.failure();
        if (!*operand)
            return invalid();
        Diagnostics::Trap trap(context);
        auto transformed = TypeTransformationRules(context).transformed(
            point, transformation->which, **operand);
        /* (a refusal is no substitution failure) */
        if (!transformed && !transformed.unsupported() && trap.sprung())
            return invalid();
        if (!transformed)
            return transformed.failure();
        if (transformed->as_reference() || transformed->as_function_type())
            return made(*transformed);
        return made(context.qualified(*transformed, cv));
    }
    /* [dcl.type.class.deduct]/1: of the class template the arguments make it
       name; what is initialized deduces the class */
    if (auto of = unqualified.as_deduced_class()) {
        if (auto position = of->parameter_position()) {
            auto found = argument(*position);
            if (!found)
                return made(pattern);
            if (found->kind != TemplateArgumentKind::Template)
                return invalid();
            return made(context.deduced_class(context.named_template(*found))
                            .qualified(cv));
        }
        return made(context.deduced_class(*declaration(*of)->as_template())
                        .qualified(cv));
    }
    return context.not_yet(point, "temp.inst",
                           "this dependent type substituted");
}

/* whether `named` is the class outside() maps, or a member of it at any
   depth */
bool Substitution::within_outside(Declaration named) const
{
    if (!outside_of)
        return false;
    for (Optional<Declaration> d = named; d; d = d->scope().owner())
        if (*d == Declaration(outside_of->pattern))
            return true;
    return false;
}

Substituted<Type> Substitution::type_outside(Declaration named)
{
    if (named == Declaration(outside_of->pattern))
        return made(outside_of->named);
    Optional<Declaration> owner = named.scope().owner();
    auto around = type_outside(*owner);
    if (!around || !*around)
        return around;
    if ((*around)->is_dependent())
        return made(context.dependent_name_type(**around, named.name()));
    return member_type(context.dependent_name_type(**around, named.name()));
}

/* [ext:clang_pack_indexing]: T...[N], of the element N names */
Substituted<Type> Substitution::pack_indexed_type(Type written, CvQualifiers cv)
{
    Type pattern = *written.as_pack_indexed();
    UnexpandedPacks named;
    unexpanded_packs(context, pattern, named);
    Diagnostics::Trap trap(context);
    auto chosen = pack_element(named, context.expression(written.pack_index()));
    /* ([temp.deduct]/8: an index past the pack's end makes the type
       invalid) */
    if (!chosen && !chosen.unsupported() && trap.sprung())
        return invalid();
    if (!chosen)
        return chosen.failure();
    Restore<Optional<uint32_t>> at(element, chosen->element);
    auto one = type(pattern);
    if (!one)
        return one.failure();
    if (!*one)
        return invalid();
    Type result = **one;
    if (!chosen->element)
        result = context.pack_indexed(result, chosen->index);
    /* (as a typedef-name's, a reference's or function's cv is ignored) */
    else if (result.as_reference() || result.as_function_type())
        return made(result);
    return made(context.qualified(result, cv));
}

/* [dcl.type.decltype]/1: of the substituted operand, "an unevaluated
   operand"; invalid when the operand is ([temp.deduct]/8) */
Substituted<Type> Substitution::decltype_type(Expression operand,
                                              CvQualifiers cv)
{
    /* /1.2: naming a non-type template-parameter, "the type of the
       template-parameter after performing any necessary type deduction" */
    if (operand.kind() == ExpressionKind::TemplateParameterValue &&
        !operand.parentheses())
        if (auto given = argument(operand.template_parameter());
            given && given->kind == TemplateArgumentKind::Value)
            return made(context.bound_type(given->type));
    /* (outside its class a member is not named: /1.3's "the type of the
       entity named by E" is) */
    if (outside_of && operand.kind() == ExpressionKind::Member &&
        !operand.parentheses() && within_outside(operand.accessed_member()))
        return type(operand.accessed_member().type());
    DecltypeOperand analysed(context);
    auto e = trapped(operand, analysed);
    if (!e)
        return e.failure();
    if (!*e)
        return invalid();
    if ((*e)->is_type_dependent() || (*e)->is_value_dependent()) {
        if (operand.parentheses() != 0 && (*e)->parentheses() == 0)
            context.parenthesized(**e);
        return made(context.dependent_decltype(**e).qualified(cv));
    }
    bool parenthesized = operand.parentheses() != 0 || (*e)->parentheses() != 0;
    if (!drops_alias) {
        auto alias = expression_alias(context, **e);
        if (!alias)
            return context.not_yet(point, "temp.inst",
                                   "decltype of an expression that may be "
                                   "of a typedef-name of another alignment");
        if (Checked reached = reached_alias(*alias); !reached)
            return reached.failure();
    }
    Type named = decltype_of_operand(context, **e, parenthesized);
    if (named.as_reference() || named.as_function_type())
        return made(named);
    return made(context.qualified(named, cv));
}

Substituted<Type> Substitution::written_name(Type written)
{
    auto parts = written.as_dependent_name();
    Type qualifier = parts->qualifier;
    if (!qualifier.is_placeholder() && !in_object_class(qualifier)) {
        auto enclosing = type(qualifier);
        if (!enclosing)
            return enclosing.failure();
        if (!*enclosing)
            return invalid();
        qualifier = **enclosing;
    }
    Optional<SpecializationIndex> list_index;
    if (parts->arguments) {
        ScratchFrame<TemplateArgument> given(context.scratch);
        auto valid = substituted_written_arguments(*parts->arguments, given);
        if (!valid)
            return valid.failure();
        if (!*valid)
            return invalid();
        TemplateArgument list = Specializations(context).pack(given.span());
        list_index = context.elements(list).index();
    }
    return made(context.dependent_name_type(qualifier, parts->name, list_index,
                                            parts->keyword));
}

/* a qualifier of a member access that names what the object's class holds
   (ExpressionRules::object_qualifier) */
bool Substitution::in_object_class(Type qualifier)
{
    auto name = qualifier.as_dependent_name();
    return name && name->qualifier.is_placeholder();
}

/* ... the class `name` is in that of `object` */
Analysed<Class> Substitution::object_class_member(Location at,
                                                  Expression object, Name name,
                                                  bool arrow)
{
    Type type = object.type();
    if (arrow)
        if (auto pointer = type.as_pointer())
            type = pointer->pointee();
    if (auto c = type.as_class()) {
        if (Checked complete = TemplateRules(context).complete(*c); !complete)
            return complete.failure();
        auto found =
            MemberLookupRules(context).lookup(*c, name, SyntaxElement());
        if (!found)
            return found.failure();
        if (auto first = found->found.first()) {
            Optional<Class> named = first->as_class();
            if (auto aliased = first->as_type_alias())
                named = aliased->as_class();
            if (named)
                return *named;
        }
    }
    return context.ill_formed(at, "basic.lookup.qual",
                              "use of undeclared identifier '{}'", name);
}

/* [temp.arg.template]/1: the class or alias template a substituted
   T::template X names (dependent still: itself) */
Substituted<TemplateArgument> Substitution::dependent_template(Type named,
                                                               bool expansion)
{
    using Result = Optional<TemplateArgument>;
    auto parts = named.as_dependent_name();
    TemplateArgument made = TemplateArgument::of_dependent_template(named);
    made.expansion = expansion;
    if (parts->qualifier.is_dependent())
        return Result(made);
    auto c = parts->qualifier.as_class();
    if (!c)
        return Result();
    if (Checked complete = TemplateRules(context).complete(*c); !complete)
        return complete.failure();
    auto found = QualifiedNameRules(context).lookup(
        QualifiedRegion::of_class(*c), parts->name, SyntaxElement());
    if (!found)
        return found.failure();
    Optional<Template> of;
    if (auto first = found->first())
        of = injected_template(*first);
    if (!of || of->is_concept() ||
        (of->templated() != DeclarationKind::Class &&
         of->templated() != DeclarationKind::TypeAlias))
        return Result();
    TemplateArgument template_ = TemplateArgument::of_template(of->index());
    template_.expansion = expansion;
    return Result(template_);
}

/* [temp.res]/5, [temp.deduct]/8: the type a DependentName names in the class
   its qualifier substitutes to (none: no class, or no type of that name in
   it: invalid with these arguments) */
Substituted<Type> Substitution::member_type(Type written)
{
    auto named = written_name(written);
    if (!named)
        return named.failure();
    if (!*named)
        return invalid();
    auto parts = (*named)->as_dependent_name();
    if (parts->qualifier.is_dependent())
        return made(**named);
    auto c = parts->qualifier.as_class();
    if (!c)
        return invalid();
    /* [temp.inst]/2: its members are needed */
    if (Checked complete = TemplateRules(context).complete(*c); !complete)
        return complete.failure();
    auto found = QualifiedNameRules(context).lookup(
        QualifiedRegion::of_class(*c), parts->name, SyntaxElement());
    if (!found)
        return found.failure();
    Optional<Declaration> first = found->first();
    if (!first)
        return invalid();
    if (first->as_type_alias())
        if (Checked reached = reached_alias(first->symbol_attributes().alias());
            !reached)
            return reached.failure();
    /* [temp.deduct]/8: "Access checking is done as part of the
       substitution process.": a member the substitution's context may not
       name makes the type invalid (reported by none of this; the trap
       keeps the access rule's message out) */
    if (diagnoses_access && !context.is_trapping()) {
        if (Checked checked =
                AccessRules(context).accessible_found(point, *found);
            !checked)
            return checked.failure();
    } else {
        Diagnostics::Trap trap(context);
        Checked checked = AccessRules(context).accessible_found(point, *found);
        /* (a refusal is no substitution failure) */
        if (!checked && !checked.unsupported() && trap.sprung())
            return invalid();
        if (!checked)
            return checked.failure();
    }
    /* [dcl.type.elab]: "enum" names an enumeration, a class-key a class of
       its kind, neither a typedef-name */
    switch (parts->keyword) {
    case ElaboratedKeyword::None:
        break;
    case ElaboratedKeyword::Enum:
        if (!first->as_enumeration())
            return invalid();
        break;
    case ElaboratedKeyword::Class:
    case ElaboratedKeyword::Union: {
        if (parts->arguments)
            break;
        auto member = first->as_class();
        if (!member || (member->key() == ClassKey::Union) !=
                           (parts->keyword == ElaboratedKeyword::Union))
            return invalid();
        break;
    }
    }
    if (parts->arguments) {
        Optional<Template> of = injected_template(*first);
        if (!of || (of->templated() != DeclarationKind::Class &&
                    of->templated() != DeclarationKind::TypeAlias))
            return invalid();
        ScratchFrame<TemplateArgument> given(context.scratch);
        for (TemplateArgument argument :
             context.specialization(*parts->arguments).arguments())
            given.append(argument);
        auto valid = TemplateRules(context).arranged(*of, given, point);
        if (!valid)
            return valid.failure();
        if (!*valid)
            return invalid();
        return template_type(*of, given);
    }
    if (auto member = first->as_class())
        return made(Type::of_class(*member));
    if (auto enumeration = first->as_enumeration())
        return made(Type::of_enumeration(*enumeration));
    if (auto aliased = first->as_type_alias())
        return made(*aliased);
    return invalid();
}

/* [temp.arg]: one template-argument substituted (none: invalid,
   [temp.deduct]/8) */
Substituted<TemplateArgument>
Substitution::substituted_argument(TemplateArgument written,
                                   ArgumentMatching matching)
{
    using Result = Optional<TemplateArgument>;
    switch (written.kind) {
    case TemplateArgumentKind::Value: {
        /* (of the current instantiation's enumeration) */
        auto of = type(context.bound_type(written.type));
        if (!of)
            return of.failure();
        if (!*of)
            return Result();
        return Result(context.value_argument(**of, context.value_of(written)));
    }
    case TemplateArgumentKind::Type: {
        auto substituted = type(context.bound_type(written.type));
        if (!substituted)
            return substituted.failure();
        if (!*substituted)
            return Result();
        return Result(TemplateArgument::of_type(**substituted));
    }
    case TemplateArgumentKind::DependentTemplate: {
        auto substituted = written_name(context.bound_type(written.type));
        if (!substituted)
            return substituted.failure();
        if (!*substituted)
            return Result();
        return dependent_template(**substituted, written.expansion);
    }
    case TemplateArgumentKind::Template: {
        Template named = context.named_template(written);
        if (auto position = named.parameter_position()) {
            auto found = argument(*position);
            if (!found)
                return Result(written);
            if (found->kind != TemplateArgumentKind::Template)
                return Result();
            TemplateArgument alone = *found;
            alone.expansion = false;
            return Result(alone);
        }
        return Result(TemplateArgument::of_template(
            declaration(named)->as_template()->index()));
    }
    case TemplateArgumentKind::Pack: {
        ScratchFrame<TemplateArgument> elements(context.scratch);
        for (TemplateArgument one : context.elements(written).arguments()) {
            if (one.expansion) {
                auto valid = expand(one, elements, matching);
                if (!valid)
                    return valid.failure();
                if (!*valid)
                    return Result();
                continue;
            }
            auto substituted = substituted_argument(one, matching);
            if (!substituted)
                return substituted.failure();
            if (!*substituted)
                return Result();
            elements.append(**substituted);
        }
        return Result(Specializations(context).pack(elements.span()));
    }
    case TemplateArgumentKind::Expression:
        break;
    }
    /* an argument of a dependent name, whose parameter is not known yet:
       converted when the arguments are matched */
    if (matching == ArgumentMatching::AwaitingCandidate) {
        auto value = expression(context.expression(*written.dependent));
        if (!value)
            return value.failure();
        return Result(
            TemplateArgument::of_expression(value->type(), value->index()));
    }
    auto substituted = type(context.bound_type(written.type));
    if (!substituted)
        return substituted.failure();
    if (!*substituted)
        return Result();
    Expression named = context.expression(*written.dependent);
    /* (decltype(auto) of a parameter's name is its argument's type) */
    if (named.kind() == ExpressionKind::TemplateParameterValue &&
        !named.parentheses() && (*substituted)->is_decltype_auto())
        if (auto given = argument(named.template_parameter());
            given && given->kind == TemplateArgumentKind::Value)
            return Result(*given);
    Diagnostics::Trap trap(context);
    auto value = expression(named);
    if (!value && value.failure().why == Failure::Diagnosed && trap.sprung())
        return Result();
    if (!value)
        return value.failure();
    if (value->is_type_dependent() || value->is_value_dependent() ||
        ClassDeduction::at_instantiation(**substituted))
        return Result(
            TemplateArgument::of_expression(**substituted, value->index()));
    auto constant = TemplateRules(context).non_type_argument(
        **substituted, *value, value->where());
    if (!constant && constant.failure().why == Failure::Diagnosed &&
        trap.sprung())
        return Result();
    if (!constant)
        return constant.failure();
    return Result(*constant);
}

Analysed<bool> Substitution::each_argument(Specialization of, uint32_t from,
                                           ArgumentMatching matching,
                                           ScratchFrame<TemplateArgument> &made)
{
    /* (each read by position: a specialization made below appends to
       their table) */
    for (uint32_t i = from; i < of.argument_count(); i++) {
        TemplateArgument argument = of.argument(i);
        if (argument.expansion) {
            auto valid = expand(argument, made, matching);
            if (!valid || !*valid)
                return valid;
            continue;
        }
        auto substituted = substituted_argument(argument, matching);
        if (!substituted)
            return substituted.failure();
        if (!*substituted)
            return false;
        made.append(**substituted);
    }
    return true;
}

Analysed<bool> Substitution::substituted_written_arguments(
    SpecializationIndex written, ScratchFrame<TemplateArgument> &made)
{
    return each_argument(context.specialization(written), 0,
                         ArgumentMatching::AwaitingCandidate, made);
}

Analysed<bool>
Substitution::substituted_matched_prefix(SpecializationIndex written,
                                         ScratchFrame<TemplateArgument> &made)
{
    return each_argument(context.specialization(written), 0,
                         ArgumentMatching::Matched, made);
}

/* [temp.dep.type]/9.6: a dependent simple-template-id's arguments,
   substituted (none: one invalid, [temp.deduct]/8) */
Analysed<bool> Substitution::substituted_complete_arguments(
    SpecializationIndex written, ScratchFrame<TemplateArgument> &made,
    uint32_t from, Optional<Template> named)
{
    Specialization of = context.specialization(written);
    bool expanded = false;
    for (uint32_t i = from; i < of.argument_count(); i++)
        expanded = expanded || of.argument(i).expansion;
    auto valid = each_argument(of, from, ArgumentMatching::Matched, made);
    if (!valid || !*valid)
        return valid;
    /* (a builtin template has no parameters to arrange them among) */
    if ((!expanded && !named) ||
        context.builtin_template_of(named.value_or(of.of())))
        return true;
    Template among = named.value_or(of.of());
    /* [temp.dep.type]/1: the defaults of a member template of the current
       instantiation are the specialization's */
    if (!named && !among.parameter_position()) {
        if (Checked found = member_specialization(among); !found)
            return found.failure();
        if (auto mapped = declaration(among)->as_template())
            among = *mapped;
    }
    return TemplateRules(context).arranged(among, made, point);
}

/* [temp.deduct]/8: a constraint check `trap` holds the diagnostics of,
   whether it holds: a diagnosed failure makes the type invalid */
static Analysed<bool> held_in_trap(Diagnostics::Trap &trap, Checked checked)
{
    if (!checked && checked.failure().why == Failure::Diagnosed) {
        trap.answered();
        return false;
    }
    if (!checked)
        return checked.failure();
    return true;
}

Substituted<Type> Substitution::specialization_type(SpecializationIndex written)
{
    /* [temp.mem]/1: a member template of the current instantiation is the
       instance's */
    Declaration from = context.specialization(written).of();
    Template of = *from.as_template();
    /* (a template template-parameter is no member of the class whose
       constructor's head declares it) */
    if (!of.parameter_position())
        of = *declaration(from)->as_template();
    /* [temp.arg.template]: a template template-parameter's argument */
    Optional<Template> named;
    if (auto position = of.parameter_position()) {
        auto found = argument(*position);
        if (found && found->kind != TemplateArgumentKind::Template)
            return invalid();
        if (found && of.constraint()) {
            ScratchFrame<TemplateArgument> own(context.scratch);
            auto valid = substituted_matched_prefix(written, own);
            if (valid && *valid)
                valid = TemplateRules(context).arranged(of, own, point);
            if (!valid)
                return valid.failure();
            if (!*valid)
                return invalid();
            Diagnostics::Trap trap(context);
            auto held = held_in_trap(
                trap, TemplateRules(context).parameter_constraints_hold(of, own,
                                                                        point));
            if (!held)
                return held.failure();
            if (!*held)
                return invalid();
        }
        if (found) {
            of = context.named_template(*found);
            named = of;
        }
    }
    ScratchFrame<TemplateArgument> given(context.scratch);
    auto valid = substituted_complete_arguments(written, given, 0, named);
    if (!valid)
        return valid.failure();
    if (!*valid)
        return invalid();
    return template_type(of, given);
}

Substituted<Type>
Substitution::template_type(Template of, ScratchFrame<TemplateArgument> &given)
{
    if (of.parameter_position())
        return made(Specializations(context).written(of, given.span()));
    if (auto builtin = context.builtin_template_of(of)) {
        Diagnostics::Trap trap(context);
        auto applied = TemplateRules(context).builtin_template_type(
            *builtin, of, given, point);
        if (!applied && applied.failure().why == Failure::Diagnosed &&
            trap.sprung()) {
            trap.answered();
            return invalid();
        }
        if (!applied)
            return applied.failure();
        return made(*applied);
    }
    /* [temp.arg.template]/1: an alias template as the argument: the type
       its template-id is ([temp.alias]/2) */
    if (of.templated() == DeclarationKind::TypeAlias) {
        /* [temp.names]/7, [temp.deduct]/8: a constraint the arguments do
           not satisfy makes no type */
        if (of.constraint() &&
            !TemplateRules(context).is_dependent(of, given)) {
            Diagnostics::Trap trap(context);
            auto held =
                held_in_trap(trap, TemplateRules(context).constraints_hold(
                                       of, given.span(), point));
            if (!held)
                return held.failure();
            if (!*held)
                return invalid();
        }
        AliasAlignment named;
        auto aliased =
            TemplateRules(context).aliased_type(of, given.span(), point, named);
        if (aliased && *aliased)
            if (Checked reached = reached_alias(named); !reached)
                return reached.failure();
        if (aliased && *aliased &&
            TemplateRules(context).loses_pack(**aliased, given.span()))
            return made(Specializations(context).written(of, given.span()));
        return aliased;
    }
    /* (an argument of a parameter this substitution leaves: still
       dependent, [temp.dep.type]/9.6) */
    if (TemplateRules(context).is_dependent(of, given))
        return made(TemplateRules(context).dependent_class(of, given.span()));
    auto instance =
        TemplateRules(context).class_specialization(of, given.span(), point);
    if (!instance)
        return instance.failure();
    return made(Type::of_class(*instance));
}

Substituted<FunctionParameters> Substitution::parameters(Function pattern)
{
    FunctionParameters declared = pattern.declared_parameters();
    OwnedArray<Type> parameter_types;
    /* (added when all are made: what substituting one instantiates adds
       parameters of its own) */
    ScratchFrame<Parameter> parameters(context.scratch);
    for (Parameter parameter : pattern.parameters()) {
        uint32_t of_this = 0;
        {
            ScratchFrame<Type> types(context.scratch);
            auto valid = expand_parameter(parameter.type, types);
            if (!valid)
                return valid.failure();
            if (!*valid)
                return Optional<FunctionParameters>();
            for (Type type : types) {
                parameter_types.append(type);
                of_this++;
            }
        }
        for (uint32_t i = parameter_types.size() - of_this;
             i < parameter_types.size(); i++) {
            Parameter one = parameter;
            one.type = parameter_types[i];
            parameters.append(one);
        }
    }
    FunctionParameters made = context.parameters_start();
    made.qualify_as(declared);
    made.scope = none_value;
    /* [temp.inst]/15: "The noexcept-specifier of a function template
       specialization is not instantiated along with the function
       declaration; it is instantiated when needed ([except.spec])." */
    if (pattern.parameters().exception_state() == ExceptionState::Known) {
        made.exception = none_value;
        made.non_throwing = pattern.parameters().non_throwing();
    } else {
        made.exception = context.exception_specification(
            {.state = ExceptionState::Uninstantiated});
    }
    for (Parameter parameter : parameters)
        context.add_parameter(made, parameter);
    return Optional<FunctionParameters>(made);
}

/* [temp.deduct]/11: a function type of the substituted return and
   parameter types (invalid: "a function type with a function or array
   return type", or a parameter of type void) */
Substituted<Type> Substitution::function_type(FunctionType pattern)
{
    auto returns = type(pattern.return_type());
    if (!returns || !*returns)
        return returns;
    if ((*returns)->as_array() || (*returns)->as_function_type())
        return invalid();
    ScratchFrame<Type> parameters(context.scratch);
    for (Type parameter : pattern.parameter_types()) {
        auto valid = expand_parameter(parameter, parameters);
        if (!valid)
            return valid.failure();
        if (!*valid)
            return invalid();
    }
    FunctionQualifiers qualifiers = pattern.qualifiers();
    Optional<Expression> condition;
    if (qualifiers.dependent_noexcept) {
        auto value =
            expression(context.expression(pattern.dependent_exception()));
        if (!value)
            return value.failure();
        auto known = ExpressionRules(context).exception_specification(
            point, *value, "noexcept specifier argument");
        if (!known)
            return known.failure();
        qualifiers.dependent_noexcept = false;
        qualifiers.non_throwing = known->non_throwing;
        if (known->state == ExceptionState::Dependent)
            condition = *value;
    }
    FunctionParameters list = context.parameters_start();
    list.set_qualifiers(qualifiers);
    if (condition)
        list.exception =
            context.exception_specification({.state = ExceptionState::Dependent,
                                             .expression = condition->index()});
    for (Type parameter : parameters)
        context.add_parameter(
            list, {.type = parameter, .where = point, .name = none_value});
    Type built = context.function_type(**returns, list);
    context.drop_parameters(list);
    return made(built);
}

Substituted<Type> Substitution::bit_int_type_of(Type pattern, CvQualifiers cv)
{
    auto width =
        expression(context.expression(pattern.bit_int_width_expression()));
    if (!width)
        return width.failure();
    bool is_unsigned = pattern.bit_int_expression_unsigned();
    /* (a member template's own parameters) */
    if (width->is_value_dependent())
        return made(
            context.dependent_bit_int(*width, is_unsigned).qualified(cv));
    Diagnostics::Trap trap(context);
    auto type =
        DeclarationRules(context).bit_int_of_width(*width, is_unsigned, point);
    /* (a refusal is no substitution failure) */
    if (!type && !type.unsupported() && trap.sprung())
        return invalid();
    if (!type)
        return type.failure();
    return made(type->qualified(cv));
}

Substituted<Type> Substitution::vector_type(VectorType pattern, CvQualifiers cv)
{
    auto lane = type(pattern.element());
    if (!lane)
        return lane.failure();
    if (!*lane)
        return invalid();
    Type of = context.unqualified(**lane);
    bool extended = pattern.is_extended();
    Optional<Expression> size;
    if (pattern.has_dependent_size()) {
        auto written = expression(context.expression(pattern.dependent_size()));
        if (!written)
            return written.failure();
        /* (a member template's own parameters) */
        if (written->is_value_dependent() || (of.is_dependent() && !extended))
            return made(context.dependent_vector_of(of, *written, extended)
                            .qualified(cv));
        size = *written;
    }
    if (!of.is_dependent() && !is_lane_type(of, extended))
        return invalid();
    if (!size)
        return made(
            context.vector_of(of, pattern.lanes(), extended).qualified(cv));
    Diagnostics::Trap trap(context);
    auto lanes = vector_lanes(context, point, of, *size, extended);
    /* (a refusal is no substitution failure) */
    if (!lanes && !lanes.unsupported() && trap.sprung())
        return invalid();
    if (!lanes)
        return lanes.failure();
    return made(context.vector_of(of, *lanes, extended).qualified(cv));
}

/* [temp.deduct]/8: an alias argument the signature leaves out, a pack
   expansion's each element (false: invalid) */
Analysed<bool> Substitution::obligation_valid(Type obligation)
{
    if (obligation.as_pack_expansion()) {
        ScratchFrame<Type> elements(context.scratch);
        return expand_parameter(obligation, elements, false);
    }
    auto substituted = type(obligation);
    if (!substituted)
        return substituted.failure();
    return substituted->has_value();
}

Substituted<Type> Substitution::parameter_type(Type pattern)
{
    auto substituted = type(pattern);
    if (!substituted || !*substituted)
        return substituted;
    /* [temp.deduct]/11: "Attempting to create a function type in which a
       parameter has a type of void" */
    if ((*substituted)->is_void())
        return invalid();
    /* [dcl.fct]/5: an argument's array or function type, adjusted */
    return made(context.adjusted_parameter(**substituted));
}

/* [over.over]: the functions are as they were named; the explicit
   arguments substituted, a template-id may name one function now */
Analysed<Expression> Substitution::overload_set(Expression pattern)
{
    Location at = pattern.where();
    auto written = pattern.overload_arguments();
    if ((!written || !pattern.is_type_dependent()) && instances.empty())
        return pattern;
    /* ([temp.dep.type]/1: the current instantiation's members are the
       specialization's) */
    ScratchFrame<Declaration> candidates(context.scratch);
    for (uint32_t i = 0; i < pattern.overload_count(); i++) {
        auto mapped = declaration(pattern.overload(i));
        if (!mapped)
            return context.not_yet(at, "over.over",
                                   "an overload set of the current "
                                   "instantiation's members");
        candidates.append(*mapped);
    }
    if (!written)
        return new (context) OverloadSetNode(at, candidates.span(), none_value,
                                             pattern.overload_address(), false);
    ScratchFrame<TemplateArgument> made(context.scratch);
    auto valid = substituted_written_arguments(*written, made);
    if (!valid)
        return valid.failure();
    if (!*valid)
        return context.ill_formed(at, "temp.deduct",
                                  "an explicit template argument invalid "
                                  "with the template's arguments");
    bool dependent = false;
    for (TemplateArgument argument : made)
        dependent = dependent || context.awaits_instantiation(argument);
    Expression set = new (context)
        OverloadSetNode(at, candidates.span(),
                        Specializations(context).written(
                            context.specialization(*written).of(), made.span()),
                        pattern.overload_address(), dependent);
    if (dependent)
        return set;
    return OverloadedAddress(context).alone(set);
}

/* [temp.inst]/7: the specialization of the substituted arguments */
Analysed<Expression> Substitution::variable_template_id(Expression pattern)
{
    Location at = pattern.where();
    ScratchFrame<TemplateArgument> made(context.scratch);
    auto valid =
        substituted_complete_arguments(pattern.written_variable(), made);
    if (!valid)
        return valid.failure();
    if (!*valid)
        return context.ill_formed(at, "temp.deduct",
                                  "a variable template-id invalid with the "
                                  "template's arguments");
    /* [temp.dep.type]/1: a member template of the current instantiation is
       the specialization's */
    Template of = context.specialization(pattern.written_variable()).of();
    if (Checked found = member_specialization(of); !found)
        return found.failure();
    if (auto mapped = declaration(of)->as_template())
        of = *mapped;
    bool dependent = false;
    for (TemplateArgument argument : made)
        dependent = dependent || context.is_dependent(argument);
    if (dependent)
        return new (context) VariableTemplateIdNode(
            at, pattern.type(),
            Specializations(context).written(of, made.span()),
            pattern.category(), pattern.written_qualifier());
    if (of.is_concept()) {
        auto satisfied =
            TemplateRules(context).concept_satisfied(of, made.span(), at);
        if (!satisfied)
            return satisfied.failure();
        return new (context) LiteralExpression(at, pattern.type(), *satisfied,
                                               LiteralCategory::Boolean);
    }
    auto variable =
        TemplateRules(context).variable_specialization(of, made.span(), at);
    if (!variable)
        return variable.failure();
    return new (context) VariableName(at, *variable);
}

/* [temp.dep.constexpr]: asked again of the substituted types */
Analysed<Expression> Substitution::type_trait(Expression pattern)
{
    Location at = pattern.where();
    if (!pattern.is_value_dependent())
        return pattern;
    OwnedArray<Type> types;
    for (uint32_t i = 0; i < pattern.trait_arity(); i++) {
        auto made = TemplateRules(context).expanded(
            *this, pattern.trait_argument(i), types);
        if (!made)
            return made.failure();
        if (!*made)
            return context.not_yet(at, "temp.inst",
                                   "a type trait of a type invalid with "
                                   "the template's arguments");
    }
    if (auto written = pattern.trait_operand()) {
        Restore<uint32_t> unevaluated(context.unevaluated,
                                      context.unevaluated + 1);
        auto dimension = expression(*written);
        if (!dimension)
            return dimension.failure();
        return ExpressionRules(context).extent_value(at, types[0], *dimension);
    }
    return ExpressionRules(context).trait_value(at, pattern.trait(),
                                                {types.data(), types.size()});
}

/* [temp.dep.constexpr]/3: measured again, of the substituted type or
   operand */
Analysed<Expression> Substitution::size_of(Expression pattern)
{
    Location at = pattern.where();
    /* [temp.dep.constexpr]/3: measured again, of the substituted type
       or operand */
    if (pattern.counts_pack())
        return pack_count(pattern);
    /* (an operand of a value-dependent part is analysed again too: what it
       needs, each specialization's default member initializers among them,
       is needed then) */
    if (!pattern.is_value_dependent() &&
        !(pattern.measured_operand() &&
          pattern.measured_operand()->is_value_dependent()))
        return pattern;
    Optional<Expression> measured;
    Optional<Type> operand;
    AliasAlignment alias;
    if (auto e = pattern.measured_operand()) {
        /* [expr.sizeof]/1: unevaluated, where a non-static member may be
           named alone */
        Restore<uint32_t> unevaluated(context.unevaluated,
                                      context.unevaluated + 1);
        auto made = expression(*e);
        if (!made)
            return made.failure();
        measured = *made;
        operand = made->type();
        /* [ext:gnu_attributes] as ExpressionRules::size_of's */
        if (pattern.measures_alignment() &&
            made->kind() != ExpressionKind::Name &&
            made->kind() != ExpressionKind::Member &&
            !made->is_type_dependent()) {
            auto carried = expression_alias(context, *made);
            if (!carried)
                return context.not_yet(at, "temp.inst",
                                       "__alignof__ of an expression that may "
                                       "be of a typedef-name of another "
                                       "alignment");
            alias = *carried;
        }
    } else {
        auto measured_type = type_keeping(pattern.measured_type(), alias);
        /* (a typedef-name's alignment changes no size) */
        if (!pattern.measures_alignment())
            alias = {};
        if (!measured_type)
            return measured_type.failure();
        operand = *measured_type;
    }
    if (!operand)
        return context.ill_formed(at, "temp.inst",
                                  "a type invalid with the template's "
                                  "arguments");
    return ExpressionRules(context).measure(
        at, at, pattern.measures_alignment(), *operand, measured, false,
        pattern.spelled_vendor_alignof(), alias.bytes);
}

Analysed<Substitution::VariableBound>
Substitution::variable_bound(ExpressionIndex from)
{
    for (const VariableBound &held : variable_bounds)
        if (held.from == from)
            return held;
    auto made = expression(context.expression(from));
    if (!made)
        return made.failure();
    VariableBound held{.from = from, .to = *made};
    bool dependent = context.vla.is_dependent_bound(from);
    bool refused = context.vla.is_refused_bound(from);
    if (dependent || refused) {
        held.run_time = false;
        if (made->is_value_dependent()) {
            /* (of a member template: substituted again) */
            if (dependent)
                context.vla.dependent.append(made->index());
            else
                context.vla.refused.append(made->index());
        } else {
            auto size = run_time_bound(*made);
            if (!size)
                return size.failure();
            if (*size) {
                held.to = **size;
                held.run_time = true;
            }
        }
    }
    variable_bounds.append(held);
    return held;
}

/* [dcl.array]/1, [ext:clang_vla]: as the bound of a declarator outside a
   template is converted; a bound of no integral type is left to be the
   converted constant expression's error */
Analysed<Optional<Expression>> Substitution::run_time_bound(Expression bound)
{
    if (bound.type().as_class()) {
        auto converted = InitializationRules(context).conversion_result(
            Type::fundamental(context.size_type()), bound);
        if (!converted)
            return converted.failure();
        bound = *converted;
    }
    Type read = bound.type().loaded_type();
    if (!read.is_integral() && !read.is_unscoped_enumeration())
        return Optional<Expression>();
    auto constant = InitializationRules(context).promoted_value(bound);
    if (!constant)
        return constant.failure();
    if (*constant)
        return Optional<Expression>();
    return Optional<Expression>(
        ConversionRules(context).integral(bound, context.size_type()));
}

/* [ext:gnu_statement_expressions]: its statements substituted */
Analysed<Expression> Substitution::statement_expression(Expression pattern)
{
    Location at = pattern.where();
    if (!pattern.is_value_dependent())
        return pattern;
    StatementRules statements(context);
    BlockScope whole(context);
    context.restrict_entry(ScopeEntry::StatementExpression);
    BlockScope block(context);
    ScratchFrame<Statement> made(context.scratch);
    Optional<Statement> last;
    Failures failed;
    for (Statement s : pattern.body().statements()) {
        if (last)
            made.append(*last);
        last = none_value;
        auto one = statement(s);
        if (!one) {
            failed.add(one.failure());
            if (!declares_nothing_after(s.kind()))
                break;
            continue;
        }
        last = *one;
    }
    if (failed)
        return failed.failed();
    if (last && last->kind() == StatementKind::Expression && last->operand()) {
        auto value = statements.block_value(*last->operand());
        if (!value)
            return value.failure();
        last = Statement(new (context)
                             ExpressionStatementNode(last->where(), *value));
    }
    if (last)
        made.append(*last);
    return statements.block_expression(
        at, new (context) CompoundNode(pattern.body().where(), made));
}

/* the node `pattern` of its substituted operands (`changed`: one is not the
   pattern's) */
Analysed<Expression>
Substitution::of_operands(Expression pattern,
                          const ScratchFrame<Expression> &substituted,
                          bool changed)
{
    Location at = pattern.where();
    if (pattern.kind() == ExpressionKind::Dependent ||
        pattern.kind() == ExpressionKind::DependentMember)
        return dependent(pattern, substituted);
    /* [dcl.init.list]: a braced-init-list has no type, a designated clause
       its initializer's */
    if (pattern.kind() == ExpressionKind::BracedList ||
        pattern.kind() == ExpressionKind::Designated) {
        if (!changed)
            return pattern;
        Type none = Type::fundamental(FundamentalType::Void);
        if (pattern.kind() == ExpressionKind::Designated)
            none = substituted[0].type();
        return context.rebuilt(pattern, substituted.span(), none, none_value);
    }
    /* (a node of the current instantiation: its type and the member it
       names are the specialization's) */
    Optional<Declaration> named = pattern.declaration();
    Optional<Declaration> renamed;
    /* [temp.inst]/2: a member access completes the object's class, whose
       members are the specialization's only then */
    if (pattern.kind() == ExpressionKind::Member) {
        Type of = substituted[0].type();
        if (auto pointer = of.as_pointer(); pointer && pattern.through_arrow())
            of = pointer->pointee();
        if (auto c = of.unqualified().as_class())
            if (Checked complete = TemplateRules(context).complete(*c);
                !complete)
                return complete.failure();
    }
    if (named) {
        if (Checked found = member_specialization(*named); !found)
            return found.failure();
        renamed = declaration(*named);
    }
    auto substituted_type = type(pattern.type());
    if (!substituted_type)
        return substituted_type.failure();
    Optional<Type> made_type = *substituted_type;
    if (!made_type)
        return context.ill_formed(at, "temp.inst",
                                  "a type invalid with the template's "
                                  "arguments");
    /* [expr.ref]/6: the member's type may be a reference now, and the
       object's class one with bases */
    if (pattern.kind() == ExpressionKind::Member)
        return ExpressionRules(context).data_member_access(
            at, substituted[0], *renamed->as_data_member(),
            pattern.through_arrow());
    bool same_declaration = !named || *renamed == *named;
    /* [temp.inst]/4: a member function of the specialization the pattern
       calls is used, its definition instantiated */
    if (!same_declaration) {
        if (auto function = renamed->as_function();
            function && (!function->is_pure() || pattern.is_qualified_call()))
            if (Checked defined = TemplateRules(context).use(*function, at);
                !defined)
                return defined.failure();
        if (auto variable = renamed->as_variable()) {
            if (Checked defined =
                    TemplateRules(context).variable_named(*variable);
                !defined)
                return defined.failure();
            /* (the bound its definition gave it) */
            if (made_type->as_array())
                made_type = variable->type();
        }
    }
    if (!changed && same_declaration && *made_type == pattern.type())
        return pattern;
    /* [expr.ref]/6.1, [expr.prim.id.unqual]/2: a member or variable of a
       reference type the arguments gave: an lvalue of what it refers to */
    if (auto reference = made_type->as_reference(); reference && renamed) {
        auto member = renamed->as_data_member();
        if (member && pattern.kind() == ExpressionKind::Member)
            return new (context) DataMemberAccess(
                at, substituted[0], *member, reference->referred(),
                ValueCategory::Lvalue, pattern.through_arrow());
        auto variable = renamed->as_variable();
        if (variable && pattern.kind() == ExpressionKind::Name)
            return new (context) VariableName(at, *variable);
    }
    /* [expr.call]/13: a call whose dependent return type became a
       reference is a glvalue of what it refers to */
    bool member_call = pattern.kind() == ExpressionKind::MemberCall;
    if (made_type->as_reference() && renamed && renamed->as_function() &&
        (member_call || pattern.kind() == ExpressionKind::Call)) {
        ScratchFrame<Expression> passed(context.scratch);
        for (uint32_t i = member_call; i < substituted.size(); i++)
            passed.append(substituted[i]);
        if (member_call)
            return Expression(new (context) MemberCall(
                at, *renamed->as_function(), substituted[0], passed,
                pattern.is_qualified_call()));
        return Expression(
            new (context) CallExpression(at, *renamed->as_function(), passed,
                                         false, pattern.is_qualified_call()));
    }
    Expression made =
        context.rebuilt(pattern, substituted.span(), *made_type, renamed);
    if (made.kind() == ExpressionKind::Construct &&
        made.called().is_defaulted() && made.argument_count() == 0)
        if (Checked used = InitializationRules(context).use_default_constructor(
                *made_type->as_class(), at);
            !used)
            return used.failure();
    /* [expr.const]/13: an immediate invocation no longer value-dependent */
    if (made.kind() == ExpressionKind::Call ||
        made.kind() == ExpressionKind::MemberCall ||
        made.kind() == ExpressionKind::Construct)
        if (Function called = made.called();
            called.constexpr_kind() == ConstexprKind::Consteval)
            return ConstantExpressionRules(context).immediate(at, made, called);
    return made;
}

/* (its parts are functions of their own: what one keeps on the stack is not
   kept through each operand's instantiations, [temp.inst]/16) */
/* [expr.typeid]: identified again */
Analysed<Expression> Substitution::type_identity(Expression pattern)
{
    Location at = pattern.where();
    auto object = pattern.identified_object();
    if (object) {
        /* [expr.typeid]/3: unevaluated until its type is known to be a
           polymorphic class, as in type_identification() */
        {
            Restore<uint32_t> unevaluated(context.unevaluated,
                                          context.unevaluated + 1);
            auto made = expression(*object);
            if (!made)
                return made.failure();
            auto identity =
                ExpressionRules(context).typeid_value(at, made->type(), *made);
            if (!identity || !identity->identifies_dynamic_type())
                return identity;
        }
        auto made = expression(*object);
        if (!made)
            return made.failure();
        return ExpressionRules(context).typeid_value(at, made->type(), *made);
    }
    auto identified = type(pattern.identified_type());
    if (!identified)
        return identified.failure();
    if (!*identified)
        return context.ill_formed(at, "temp.inst",
                                  "a type invalid with the template's "
                                  "arguments");
    return ExpressionRules(context).typeid_value(at, **identified, none_value);
}

/* the variable `pattern` names in the instantiation (none: its operands, of
   which it has none, say what it is) */
Analysed<Optional<Expression>> Substitution::named(Expression pattern)
{
    Location at = pattern.where();
    /* the pattern's parameter or local variable is the
       instantiation's */
    Declaration from = pattern.named();
    if (Checked declared = bind_declared_parameters(from); !declared)
        return declared.failure();
    if (auto bound = renamed(from))
        if (auto variable = bound->as_variable()) {
            if (Checked defined =
                    TemplateRules(context).variable_named(*variable);
                !defined)
                return defined.failure();
            return Optional<Expression>(new (context)
                                            VariableName(at, *variable));
        }
    /* ([temp.inst]: ... of a generic lambda's body, whose call operator is
       instantiated apart from the body around it) */
    if (auto local = from.as_variable())
        if (auto made = enclosing_instance(*local))
            return Optional<Expression>(new (context) VariableName(at, *made));
    /* (a default argument's of a local class, used after the body that
       has the variable was made) */
    if (from.scope().is_block() && from.scope().function() && from.is_pattern())
        return context.not_yet(at, "temp.inst",
                               "a variable of a template's body named "
                               "outside it");
    if (Checked found = member_specialization(from); !found)
        return found.failure();
    if (outside_of && within_outside(from)) {
        auto qualifier = type_outside(*from.scope().owner());
        if (!qualifier)
            return qualifier.failure();
        if (!*qualifier)
            return invalid_arguments(at);
        auto made = scoped_name(new (context) DependentScopeNameNode(
            at, context.dependent_name_type(**qualifier, from.name()),
            {.levels = 1}));
        if (!made)
            return made.failure();
        return Optional<Expression>(*made);
    }
    if (instances.empty())
        return Optional<Expression>(pattern);
    /* (its type, the instantiation's: a bound its definition gives) */
    if (pattern.is_type_dependent())
        if (auto variable = declaration(from)->as_variable()) {
            if (Checked defined =
                    TemplateRules(context).variable_named(*variable);
                !defined)
                return defined.failure();
            return Optional<Expression>(new (context)
                                            VariableName(at, *variable));
        }
    return Optional<Expression>();
}

/* [class.dtor], [expr.prim.id.dtor]: a dependent destructor call, analysed
   again of the substituted object */
Analysed<Expression> Substitution::destroyed(Expression pattern)
{
    Location at = pattern.where();
    auto made = expression(pattern.operand());
    if (!made)
        return made.failure();
    /* (a name found nowhere at the definition: the object's class
       has to have it) */
    if (auto unfound = pattern.destroyed_type().as_dependent_name();
        unfound && unfound->qualifier.is_placeholder()) {
        auto c = made->type().as_class();
        bool named_it = c && Declaration(*c).name() == unfound->name;
        if (c && !named_it)
            for (Declaration d : context.lookup_in(c->members(), unfound->name))
                if (auto alias = d.as_type_alias())
                    named_it = alias->as_class() == c;
        if (!named_it && !made->is_type_dependent())
            return context.ill_formed(at, "class.dtor",
                                      "'{}' does not name the type of "
                                      "the object being destroyed",
                                      unfound->name);
        if (!named_it)
            return ExpressionRules(context).destructor_values(
                at, *made, pattern.destroyed_type(),
                !pattern.destroys_virtually());
        return ExpressionRules(context).destructor_values(
            at, *made, made->type().unqualified(),
            !pattern.destroys_virtually());
    }
    auto named = type(pattern.destroyed_type());
    if (!named)
        return named.failure();
    if (!*named)
        return context.ill_formed(at, "temp.inst",
                                  "a type invalid with the template's "
                                  "arguments");
    return ExpressionRules(context).destructor_values(
        at, *made, **named, !pattern.destroys_virtually());
}

Analysed<Expression> Substitution::expression(Expression pattern)
{
    auto made = place(pattern);
    /* [dcl.type.decltype]/1: a parenthesized id-expression or member access
       stays one, whatever it names with the arguments */
    if (made && pattern.parentheses() != 0 && made->parentheses() == 0 &&
        (made->kind() == ExpressionKind::Name ||
         made->kind() == ExpressionKind::Member))
        context.parenthesized(*made);
    /* [ext:microsoft_declspec]: a property used as a value is read */
    if (made && made->kind() == ExpressionKind::Property) {
        ExpressionRules expressions(context);
        expressions.definition = definition;
        return expressions.property_read(*made);
    }
    return made;
}

Analysed<Expression> Substitution::place(Expression pattern)
{
    if (shared && shared->from == pattern)
        return shared->to;
    /* (each in a frame of its own, ended before the operands': what nests
       deeply, a specialization naming the next, needs little stack) */
    switch (pattern.kind()) {
    case ExpressionKind::VariableTemplateId:
        return variable_template_id(pattern);
    case ExpressionKind::DependentScopeName:
        return scoped_name(pattern);
    case ExpressionKind::OverloadSet:
        return overload_set(pattern);
    case ExpressionKind::TypeTrait:
        return type_trait(pattern);
    case ExpressionKind::SizeOf:
        return size_of(pattern);
    case ExpressionKind::VariableBound:
        return variable_bound_value(pattern);
    case ExpressionKind::VariableSize:
        return variable_size(pattern);
    case ExpressionKind::BitCast:
        return bit_cast(pattern);
    case ExpressionKind::OffsetOf:
        return offset_of(pattern);
    case ExpressionKind::Assigned:
        return assigned_value(pattern);
    case ExpressionKind::StatementExpression:
        return statement_expression(pattern);
    default:
        break;
    }
    SubstitutedByKind special = of_kind(pattern);
    if (!special.of_operands())
        return special.made();
    return of_substituted_operands(pattern);
}

Analysed<Expression> Substitution::variable_bound_value(Expression pattern)
{
    Location at = pattern.where();
    auto bound = variable_bound(pattern.operand().index());
    if (!bound)
        return bound.failure();
    /* (a constant's: nothing of it is used) */
    Expression count = bound->to;
    if (!bound->run_time && !count.is_value_dependent())
        count = Expression(new (context) LiteralExpression(
            at, Type::fundamental(context.size_type()), 0,
            LiteralCategory::Integer));
    return Expression(new (context) VariableBoundNode(at, count));
}

Analysed<Expression> Substitution::variable_size(Expression pattern)
{
    Location at = pattern.where();
    auto measured = type(pattern.measured_type());
    if (!measured)
        return measured.failure();
    if (!*measured)
        return context.ill_formed(at, "temp.inst",
                                  "a type invalid with the template's "
                                  "arguments");
    return Expression(new (context)
                          VariableSizeNode(at, pattern.type(), **measured));
}

/* [ext:clang_bit_cast]: made again */
Analysed<Expression> Substitution::bit_cast(Expression pattern)
{
    Location at = pattern.where();
    auto made = expression(pattern.operand());
    if (!made)
        return made.failure();
    auto to = type(pattern.type());
    if (!to)
        return to.failure();
    if (!*to)
        return context.ill_formed(at, "temp.inst",
                                  "a type invalid with the template's "
                                  "arguments");
    if (*made == pattern.operand() && **to == pattern.type())
        return pattern;
    return ExpressionRules(context).bit_cast(at, **to, *made);
}

/* [ext:gnu_offsetof]: made again */
Analysed<Expression> Substitution::offset_of(Expression pattern)
{
    Location at = pattern.where();
    if (!pattern.is_value_dependent())
        return pattern;
    /* [temp.inst]/2: the class is completed before its member is found,
       which nothing else may have asked for */
    Expression object = pattern.operand().designated_object();
    if (object.kind() == ExpressionKind::Assigned) {
        auto queried = type(object.type());
        if (!queried)
            return queried.failure();
        if (*queried)
            if (Checked completed = TemplateRules(context).complete(**queried);
                !completed)
                return completed.failure();
    }
    auto made = expression(pattern.operand());
    if (!made)
        return made.failure();
    return ExpressionRules(context).offset_of(at, *made);
}

Analysed<Expression> Substitution::assigned_value(Expression pattern)
{
    Location at = pattern.where();
    /* (a member or local class of the pattern too: offsetof's) */
    if (!pattern.type().is_instantiation_dependent())
        return pattern;
    auto declared = type(pattern.type());
    if (!declared)
        return declared.failure();
    if (!*declared)
        return context.ill_formed(at, "temp.inst",
                                  "a type invalid with the template's "
                                  "arguments");
    return new (context) DeclaredValue(at, **declared, pattern.category());
}

/* the other kinds substituted by a rule of their own (place has those that
   are a function each) */
SubstitutedByKind Substitution::of_kind(Expression pattern)
{
    Location at = pattern.where();
    auto location = SourceLocationRules(context).substituted(pattern);
    if (!location)
        return location.failure();
    if (*location)
        return **location;
    switch (pattern.kind()) {
    case ExpressionKind::TemplateParameterValue: {
        /* [temp.param]/8: what the parameter names with its argument */
        TemplateParameterPosition position = pattern.template_parameter();
        Optional<TemplateArgument> found = argument(position);
        if (!found)
            return pattern;
        const TemplateArgument &argument = *found;
        if (argument.kind != TemplateArgumentKind::Value &&
            argument.kind != TemplateArgumentKind::Expression)
            return context.ill_formed(at, "temp.arg.nontype",
                                      "a type for a non-type parameter");
        return TemplateRules(context).argument_expression(argument, at);
    }
    /* ([temp.dep.type]/1: an object of the current instantiation: the
       specialization's default constructor makes it) */
    case ExpressionKind::ValueInitialize: {
        if (!pattern.type().as_class())
            break;
        auto of = type(pattern.type());
        if (!of)
            return of.failure();
        if (!*of || **of == pattern.type())
            break;
        return InitializationRules(context).value_initialize(**of, at);
    }
    case ExpressionKind::Lambda:
        return LambdaRules(context).instantiated(
            at, *pattern.lambda_type().closure(), *this);
    /* [expr.unary.op]/3: &T::m, a pointer to member when T has a
       non-static m (/4: not in parentheses) */
    case ExpressionKind::Dependent:
        if (pattern.dependent_form() == DependentForm::Fold)
            return fold(pattern);
        if (pattern.dependent_form() == DependentForm::PackIndex)
            return pack_indexed(pattern);
        if (pattern.dependent_form() == DependentForm::AddressOf) {
            Expression named = pattern.operand(0);
            if (named.kind() == ExpressionKind::DependentScopeName &&
                named.parentheses() == 0) {
                auto member = scoped_member_address(at, named);
                if (!member)
                    return member.failure();
                if (*member)
                    return **member;
            }
        }
        break;
    /* [expr.prim.req]/6: its value, the requirements substituted */
    case ExpressionKind::Requires: {
        auto held = requirements(pattern);
        if (!held)
            return held.failure();
        return new (context)
            LiteralExpression(at, Type::fundamental(FundamentalType::Bool),
                              *held, LiteralCategory::Boolean);
    }
    case ExpressionKind::Requirement:
        VBUG("a requirement substituted apart from its requires-expression");
    case ExpressionKind::LabelAddress:
        return StatementRules(context).address_of_label(at,
                                                        pattern.label().name());
    /* [impl.clang]: probed again of the substituted operand */
    case ExpressionKind::ConstantProbe: {
        auto made = expression(pattern.operand());
        if (!made)
            return made.failure();
        if (*made == pattern.operand() && !pattern.is_value_dependent())
            return pattern;
        return ExpressionRules(context).constant_probe(at, *made);
    }
    /* [expr.unary.noexcept]/3: of the substituted operand, unevaluated */
    case ExpressionKind::Noexcept: {
        Restore<uint32_t> operand_of(context.unevaluated,
                                     context.unevaluated + 1);
        auto made = expression(pattern.operand());
        if (!made)
            return made.failure();
        return ExpressionRules(context).noexcept_of(at, *made);
    }
    case ExpressionKind::Name: {
        auto made = named(pattern);
        if (!made)
            return made.failure();
        if (*made)
            return **made;
        break;
    }
    /* (a closure type's: of the type the instantiation's capture has) */
    case ExpressionKind::Member: {
        auto bound = renamed(pattern.accessed_member());
        if (!bound)
            break;
        auto object = expression(pattern.object());
        if (!object)
            return object.failure();
        return ExpressionRules(context).data_member_access(
            at, *object, *bound->as_data_member(), false);
    }
    /* (its type is the instantiation's enumeration, or its value's before
       that is complete) */
    case ExpressionKind::Enumerator: {
        if (Checked found = member_specialization(pattern.named()); !found)
            return found.failure();
        auto instance = declaration(pattern.named());
        if (*instance == pattern.named())
            return pattern;
        return new (context) EnumeratorName(at, *instance->as_enumerator());
    }
    case ExpressionKind::UnresolvedName:
        return context.not_yet(at, "temp.dep.candidate",
                               "a dependent name outside a call");
    case ExpressionKind::New:
        if (pattern.new_form().dependent)
            return dependent_new(pattern);
        break;
    /* (each analysed again of the substituted operand) */
    case ExpressionKind::Delete: {
        if (!pattern.delete_form().dependent)
            break;
        auto made = expression(pattern.operand());
        if (!made)
            return made.failure();
        return ExpressionRules(context).delete_value(
            at, pattern.delete_form().global, pattern.delete_form().array,
            *made);
    }
    case ExpressionKind::Destroy:
        if (pattern.destroys_dependent())
            return destroyed(pattern);
        break;
    case ExpressionKind::Throw: {
        if (Checked allowed = exceptions_available(context, at, "throw");
            !allowed)
            return allowed.failure();
        auto thrown = pattern.thrown();
        if (!thrown || !thrown->is_type_dependent())
            break;
        auto made = expression(*thrown);
        if (!made)
            return made.failure();
        return ExpressionRules(context).throw_value(at, *made);
    }
    case ExpressionKind::TypeId: {
        auto object = pattern.identified_object();
        if (!pattern.identified_type().is_dependent() &&
            !(object && object->is_type_dependent()))
            break;
        return type_identity(pattern);
    }
    default:
        break;
    }
    return SubstitutedByKind::from_operands();
}

Analysed<Expression> Substitution::of_substituted_operands(Expression pattern)
{
    ScratchFrame<Expression> substituted(context.scratch);
    Restore<Optional<SharedOperand>> operand(shared, shared);
    bool assignment = pattern.kind() == ExpressionKind::Assignment;
    bool changed = false;
    /* (a call's callee, unresolved or a dependent member access, is
       looked up by the call) */
    bool call = pattern.kind() == ExpressionKind::Dependent &&
                pattern.dependent_form() == DependentForm::Call;
    bool conditional = pattern.kind() == ExpressionKind::Conditional;
    /* (the first operand of an operation that writes or subscripts it) */
    bool places = pattern.kind() == ExpressionKind::Dependent &&
                  (pattern.dependent_form() == DependentForm::Assignment ||
                   pattern.dependent_form() == DependentForm::Increment ||
                   pattern.dependent_form() == DependentForm::Subscript);
    for (Expression child : pattern.operands()) {
        if (child.kind() == ExpressionKind::UnresolvedName ||
            ((child.kind() == ExpressionKind::DependentMember ||
              child.kind() == ExpressionKind::DependentScopeName) &&
             call && substituted.empty())) {
            substituted.append(child);
            continue;
        }
        if (child.kind() == ExpressionKind::Dependent &&
            child.dependent_form() == DependentForm::Expansion) {
            if (Checked expanded = expand(child, substituted); !expanded)
                return expanded.failure();
            changed = true;
            continue;
        }
        Analysed<Expression> made = Failed{Failure::Diagnosed};
        if (places && substituted.empty())
            made = place(child);
        else
            made = expression(child);
        if (!made)
            return made.failure();
        /* [temp.param]/8: a parameter given a dependent argument (an alias
           template's) is still a prvalue of its type to the built-in
           operation around it: converted when the argument is known */
        if (child.kind() == ExpressionKind::TemplateParameterValue &&
            child.is_prvalue() &&
            made->kind() != ExpressionKind::TemplateParameterValue &&
            (made->is_type_dependent() ||
             (made->is_value_dependent() && !made->is_prvalue())) &&
            pattern.kind() != ExpressionKind::Dependent &&
            pattern.kind() != ExpressionKind::DependentMember) {
            Expression converted = *made;
            made = ExpressionRules(context).made_dependent(
                child.where(), DependentForm::Cast,
                static_cast<uint8_t>(WrittenCast::Static),
                CheckedSpan<const Expression>(&converted, 1), child.type());
        }
        changed = changed || !(*made == child);
        substituted.append(*made);
        if ((assignment && child == pattern.assigned_operand()) ||
            (conditional && pattern.common_operand() == child))
            shared = SharedOperand{.from = child, .to = *made};
    }
    return of_operands(pattern, substituted, changed);
}

/* (scoped_member's lookup, the qualifier complete; its own frame, out of
   the instantiations' recursion) */
[[gnu::noinline]] Analysed<Substitution::ScopedMember>
Substitution::looked_up_member(ScopedMember member, Location at)
{
    auto parts = member.named.as_dependent_name();
    Optional<QualifiedRegion> region;
    if (member.of) {
        region = QualifiedRegion::of_class(*member.of);
    } else if (auto e = parts->qualifier.as_enumeration()) {
        region = QualifiedRegion::of_enumeration(*e);
    }
    if (!region)
        return context.ill_formed(at, "basic.lookup.qual",
                                  "'{}' is not a class, namespace, or "
                                  "enumeration",
                                  parts->qualifier);
    if (parts->name.is_conversion()) {
        Type to = context.specialization(*parts->arguments).argument_type(0);
        auto found =
            ExpressionRules(context).conversion_lookup(at, *member.of, to);
        if (!found)
            return found.failure();
        member.found = *found;
        return member;
    }
    auto found = QualifiedNameRules(context).lookup(*region, parts->name,
                                                    SyntaxElement());
    if (!found)
        return found.failure();
    Optional<Class> of = member.of;
    if (member.address)
        of = none_value;
    if (!found->empty())
        if (Checked checked = ExpressionRules(context).qualified_member_access(
                at, *found, of);
            !checked)
            return checked.failure();
    /* [temp.dep.type]/6: a member of an unknown specialization still: of the
       current instantiation with a dependent base */
    if (found->empty() && member.of && member.of->is_pattern() &&
        member.of->dependent_base_count()) {
        member.waits = true;
        return member;
    }
    if (found->empty())
        return context.ill_formed(at, "basic.lookup.qual",
                                  "no member named '{}' in '{}'", parts->name,
                                  parts->qualifier);
    member.found = *found;
    return member;
}

Analysed<Substitution::ScopedMember>
Substitution::scoped_member(Expression pattern, Location at, bool address)
{
    /* (what the name's specializations require is reported where it is
       written, not at the pattern's place) */
    Restore<Location> written_at(point, at);
    auto named = written_name(pattern.dependent_named());
    if (!named)
        return named.failure();
    if (!*named)
        return context.ill_formed(at, "temp.inst",
                                  "a nested-name-specifier invalid with the "
                                  "template's arguments");
    auto parts = (*named)->as_dependent_name();
    ScopedMember member{.named = **named, .address = address};
    if (parts->qualifier.is_dependent()) {
        member.waits = true;
        return member;
    }
    if (auto c = parts->qualifier.as_class()) {
        if (Checked complete = TemplateRules(context).complete(*c); !complete)
            return complete.failure();
        member.of = *c;
    }
    return looked_up_member(member, at);
}

/* [temp.arg.explicit]/3: the set of `found` with `arguments`, which are
   read against the first template */
Analysed<Expression>
Substitution::explicit_overload_set(const LookupResult &found,
                                    SpecializationIndex written, Location at,
                                    bool address)
{
    ScratchFrame<Declaration> candidates(context.scratch);
    Optional<Template> first;
    for (Declaration d : found) {
        if (auto t = d.as_template())
            if (!first)
                first = *t;
        /* [temp.arg.explicit]: a template-id names templates alone */
        if (d.as_template())
            candidates.append(d);
    }
    if (!first)
        return context.ill_formed(at, "temp.names",
                                  "'{}' following the 'template' keyword does "
                                  "not refer to a template",
                                  found.first()->name());
    /* (kept as written: each template converts them) */
    ScratchFrame<TemplateArgument> read(context.scratch);
    bool dependent = false;
    for (TemplateArgument argument :
         context.specialization(written).arguments()) {
        read.append(argument);
        dependent = dependent || context.awaits_instantiation(argument);
    }
    Expression set = new (context)
        OverloadSetNode(at, candidates.span(),
                        Specializations(context).written(*first, read.span()),
                        address, dependent);
    if (dependent || address)
        return set;
    return OverloadedAddress(context).alone(set);
}

Analysed<Expression> Substitution::scoped_value(const ScopedMember &member,
                                                Location at)
{
    auto parts = member.named.as_dependent_name();
    Optional<Declaration> first = member.found.first();
    ExpressionRules expressions(context);
    if (parts->arguments && !parts->name.is_conversion()) {
        Optional<Template> of;
        if (auto t = first->as_template())
            of = *t;
        if (of && of->templated() == DeclarationKind::Variable) {
            ScratchFrame<TemplateArgument> given(context.scratch);
            for (TemplateArgument argument :
                 context.specialization(*parts->arguments).arguments())
                given.append(argument);
            auto valid = TemplateRules(context).arranged(*of, given, at);
            if (!valid)
                return valid.failure();
            if (!*valid)
                return context.ill_formed(at, "temp.names",
                                          "template arguments invalid for "
                                          "template '{}'",
                                          of->name());
            auto variable = TemplateRules(context).variable_specialization(
                *of, given.span(), at);
            if (!variable)
                return variable.failure();
            return new (context) VariableName(at, *variable);
        }
        return explicit_overload_set(member.found, *parts->arguments, at,
                                     false);
    }
    if (auto variable = first->as_variable()) {
        if (Checked defined = TemplateRules(context).variable_named(*variable);
            !defined)
            return defined.failure();
        return new (context) VariableName(at, *variable);
    }
    if (auto enumerator = first->as_enumerator())
        return new (context) EnumeratorName(at, *enumerator);
    if (auto data_member = first->as_data_member()) {
        auto object = expressions.implicit_object(at, *data_member);
        if (!object)
            return object.failure();
        return expressions.data_member_access(at, *object, *data_member, false);
    }
    uint32_t declarations = 0;
    for (Declaration d : member.found) {
        (void)d;
        declarations++;
    }
    if (auto function = first->as_function()) {
        if (declarations == 1)
            return expressions.function_value(at, *function);
    }
    if (first->as_function() || first->as_template()) {
        ScratchFrame<Declaration> candidates(context.scratch);
        for (Declaration d : member.found)
            candidates.append(d);
        return Expression(new (context) OverloadSetNode(
            at, candidates.span(), none_value, false, false));
    }
    /* [temp.res]/6: a type named where a value is meant */
    return context.ill_formed(at, "temp.res",
                              "a type named by a qualified-id that is not "
                              "prefixed by 'typename'");
}

/* [temp.res]/9: a call no lookup at the definition serves and
   argument-dependent lookup finds nothing for, of a name declared only
   after the template (clang's words) */
Checked
Substitution::declared_too_late(Expression callee,
                                const ScratchFrame<Expression> &call_arguments,
                                Location at)
{
    EnteredScope defined_in(context, callee.unresolved_scope());
    Name name = callee.unresolved_name();
    LookupResult none;
    if (ArgumentDependentLookup(context, name, none, call_arguments).next())
        return done;
    auto later = NameLookup(context).unqualified(name, at);
    if (!later)
        return later.failure();
    if (later->empty())
        return done;
    return context.ill_formed(at, "temp.dep.candidate",
                              "call to function '{}' that is neither visible "
                              "in the template definition nor found by "
                              "argument-dependent lookup",
                              name);
}

/* [temp.dep.expr]/3: a call of a member of a dependent qualifier: the
   functions the substituted class has by the name, or the object's value
   called */
Analysed<Expression>
Substitution::scoped_call(Expression callee, Location at,
                          const ScratchFrame<Expression> &call_arguments,
                          const ScratchFrame<SyntaxElement> &written)
{
    auto member = scoped_member(callee, at);
    if (!member)
        return member.failure();
    if (member->waits)
        return context.not_yet(at, "temp.dep.expr",
                               "a call of a dependent callee");
    auto parts = member->named.as_dependent_name();
    ExpressionRules expressions(context);
    if (!member->found.all_functions() || !member->of) {
        auto target = scoped_value(*member, at);
        if (!target)
            return target.failure();
        return expressions.called_value(
            {.callee = {}, .at = at, .parenthesis = at, .closing = at}, *target,
            call_arguments, written);
    }
    /* (copied: the call's specializations append to their table) */
    ScratchFrame<TemplateArgument> explicit_(context.scratch);
    Optional<CheckedSpan<const TemplateArgument>> substituted;
    if (parts->arguments && !parts->name.is_conversion()) {
        for (TemplateArgument argument :
             context.specialization(*parts->arguments).arguments())
            explicit_.append(argument);
        substituted = explicit_.span();
    }
    /* [temp.dep.expr]/3: of arguments still dependent, chosen later */
    bool waits = false;
    for (TemplateArgument argument : explicit_) {
        /* (of a template not yet known, a value is its expression) */
        if (argument.kind == TemplateArgumentKind::Expression) {
            Expression value = context.expression(*argument.dependent);
            waits = waits || value.is_value_dependent();
        } else
            waits = waits || context.is_dependent(argument);
    }
    for (Expression argument : call_arguments)
        waits = waits || argument.is_type_dependent();
    if (waits)
        return expressions.dependent_call(
            at,
            new (context) DependentScopeNameNode(at, member->named,
                                                 callee.written_qualifier()),
            call_arguments);
    Name name = parts->name;
    if (names_non_static_member(member->found) &&
        expressions.implies_object(*member->found.first())) {
        auto object = expressions.implicit_object(at, *member->found.first());
        if (!object)
            return object.failure();
        auto target = expressions.member_lookup(
            at, SyntaxElement(), at, *object, name, false, *member->of);
        if (!target)
            return target.failure();
        return expressions.member_function_call(
            SyntaxElement(), at, name, target->object, target->found,
            call_arguments, written, at, none_value, substituted, true);
    }
    return expressions.named_call(SyntaxElement(), at, name, member->found,
                                  false, call_arguments, written, none_value,
                                  substituted);
}

Analysed<Expression> Substitution::scoped_name(Expression pattern)
{
    Location at = pattern.where();
    auto member = scoped_member(pattern, at);
    if (!member)
        return member.failure();
    if (member->waits)
        return new (context) DependentScopeNameNode(at, member->named,
                                                    pattern.written_qualifier(),
                                                    pattern.scoped_alias());
    return scoped_value(*member, at);
}

Analysed<Optional<Expression>>
Substitution::scoped_member_address(Location at, Expression named)
{
    auto member = scoped_member(named, at, true);
    if (!member)
        return member.failure();
    auto parts = member->named.as_dependent_name();
    if (member->waits || !member->of)
        return Optional<Expression>();
    if (parts->name.is_conversion() &&
        ExpressionRules(context).has_conversion_template(*member->of))
        return context.not_yet(at, "over.over",
                               "the address of a conversion function beside "
                               "conversion function templates");
    /* &T::template f<args>: the address of the set ([over.over]/1) */
    if (parts->arguments && !parts->name.is_conversion()) {
        auto first = member->found.first()->as_template();
        if (!first || first->templated() != DeclarationKind::Function)
            return Optional<Expression>();
        auto set = explicit_overload_set(member->found, *parts->arguments,
                                         named.where(), true);
        if (!set)
            return set.failure();
        if (set->is_type_dependent())
            return Optional<Expression>(*set);
        /* /3: a template-id of one specialization names it */
        auto single = OverloadedAddress(context).alone(*set);
        if (!single)
            return single.failure();
        return Optional<Expression>(*single);
    }
    return ExpressionRules(context).member_address(at, named.where(),
                                                   member->found, *member->of);
}

/* (those alone that are named without a capture: of static storage
   duration, or a constant) */
void Substitution::record_local(Variable pattern, Variable instance)
{
    if (pattern.storage_duration() != StorageDuration::Automatic ||
        pattern.is_constexpr() || pattern.type().qualifiers().const_)
        context.record_local_instance(pattern, instance);
}

/* the variable that the body around the lambda-expressions being
   instantiated has for the pattern's */
Optional<Variable> Substitution::enclosing_instance(Variable pattern) const
{
    Optional<Function> function = context.scope().function();
    while (function) {
        if (auto instance = context.local_instance(pattern, *function))
            return instance;
        auto member_of = function->member_of();
        if (!member_of || !member_of->is_closure())
            break;
        auto around = member_of->closure()->context();
        if (!around)
            break;
        function = around->as_function();
    }
    return none_value;
}

Optional<Declaration> Substitution::renamed(Declaration from) const
{
    for (uint32_t i = bindings.size(); i > 0; i--)
        if (bindings[i - 1].from == from)
            return bindings[i - 1].to;
    if (!element)
        return none_value;
    /* [temp.variadic]/3: a function parameter pack's element */
    auto pack = variables_of(from);
    if (!pack || *element >= pack->count)
        return none_value;
    return pack_variables[pack->first + *element];
}

/* `member` of an instance is the pattern's `from`: made from it, or both
   from one member of a member template's own pattern */
static bool same_member(Declaration member, Declaration from)
{
    auto origin = member.instantiated_from();
    if (!origin)
        return false;
    if (*origin == from)
        return true;
    auto shared = from.instantiated_from();
    return shared && *shared == *origin;
}

/* [temp.inst]/3: the member, among `members` of an instantiation, made
   from the pattern's member `from` */
static Optional<Declaration> member_instance(const Context &context,
                                             Scope members, Declaration from)
{
    /* (a member typedef keeps no record of what it is instantiated from:
       it is where that is) */
    bool by_place = from.as_type_alias().has_value();
    if (!(from.name() == Name(0))) {
        for (Declaration member : context.lookup_in(members, from.name()))
            if ((by_place && member.kind() == from.kind()) ||
                same_member(member, from))
                return member;
        return none_value;
    }
    for (Declaration member : members)
        if (same_member(member, from))
            return member;
    return none_value;
}

Optional<Declaration> Substitution::instance_of(Declaration pattern) const
{
    for (const Instance &current : instances)
        if (pattern == Declaration(current.pattern))
            return Declaration(current.instance);
    if (auto local = renamed(pattern))
        return local;
    auto owner = pattern.scope().owner();
    if (!owner || !owner->as_class())
        return none_value;
    auto around = instance_of(*owner);
    if (!around)
        return none_value;
    return member_instance(context, around->as_class()->members(), pattern);
}

Checked Substitution::member_specialization(Declaration named)
{
    /* [class.local]: a class of the body, or a member of one */
    if (auto local = named.local_type(); local && local->as_class() &&
                                         !instance_of(*local) &&
                                         local->is_pattern())
        if (auto made =
                TemplateRules(context).local_class(*this, *local->as_class());
            !made)
            return made.failure();
    /* ... and an enumeration of it, by its name or an enumerator's */
    Optional<Enumeration> enumeration = named.as_enumeration();
    if (auto enumerator = named.as_enumerator())
        enumeration = enumerator->enumeration();
    if (enumeration && enumeration->scope().is_block() &&
        enumeration->is_pattern() && !instance_of(*enumeration))
        if (Checked made =
                TemplateRules(context).local_enumeration(*this, *enumeration);
            !made)
            return made;
    if (instances.empty())
        return done;
    if (instance_of(named))
        return done;
    Optional<Class> c = named.as_class();
    Optional<Specialization> specialization;
    if (c)
        specialization = c->specialization();
    else if (auto function = named.as_function())
        specialization = function->specialization();
    else if (auto variable = named.as_variable())
        specialization = variable->specialization();
    if (!specialization) {
        auto owner = named.scope().owner();
        if (!owner || !owner->as_class())
            return done;
        return member_specialization(*owner);
    }
    Template of = specialization->of();
    if (Checked found = member_specialization(of); !found)
        return found;
    Optional<Template> mapped = declaration(of)->as_template();
    if (!mapped || *mapped == of)
        return done;
    /* [temp.inst]/2: the arguments too are the specialization's: a
       default of a member template of the current instantiation names its
       class's parameters.  (Read by position: a specialization made below
       appends to their table) */
    ScratchFrame<TemplateArgument> given(context.scratch);
    for (uint32_t i = 0; i < specialization->argument_count(); i++) {
        TemplateArgument argument = specialization->argument(i);
        if (c) {
            given.append(argument);
            continue;
        }
        auto substituted =
            substituted_argument(argument, ArgumentMatching::Matched);
        if (!substituted)
            return substituted.failure();
        if (!*substituted)
            return context.not_yet(point, "temp.inst",
                                   "a member template's argument invalid "
                                   "with the class's arguments");
        given.append(**substituted);
    }
    if (named.as_variable()) {
        auto made = TemplateRules(context).variable_specialization(
            *mapped, given.span(), point);
        if (!made)
            return made.failure();
        rename(named, *made);
        return done;
    }
    if (!c) {
        auto made = TemplateRules(context).function_specialization(
            *mapped, given.span());
        if (!made)
            return made.failure();
        if (!*made)
            return context.not_yet(point, "temp.inst",
                                   "a member function template's "
                                   "specialization invalid with the class's "
                                   "arguments");
        rename(named, **made);
        return done;
    }
    auto instance = TemplateRules(context).class_specialization(
        *mapped, given.span(), point);
    if (!instance)
        return instance.failure();
    if (Checked complete = TemplateRules(context).complete(*instance);
        !complete)
        return complete;
    current_instantiation(*c, *instance);
    return done;
}

Optional<Declaration> Substitution::declaration(Declaration from)
{
    if (auto bound = renamed(from))
        return bound;
    /* [temp.friend], [temp.inst]/3: a friend a definition in the class
       template first declares: the one its specialization has */
    if (from.as_function() && from.is_hidden())
        for (const Instance &current : instances)
            for (Optional<FriendIndex> f = current.instance.first_friend();
                 f;) {
                Declaration made = context.next_friend(f);
                if (made.instantiated_from() == Optional<Declaration>(from))
                    return made;
            }
    names_member = names_member || within_outside(from);
    auto owner = from.scope().owner();
    if (!owner)
        return from;
    /* (an unscoped enumeration's enumerator is a member of the class, a
       scoped one's of the enumeration) */
    auto instance = instance_of(*owner);
    if (!instance)
        return from;
    Scope members = from.scope();
    if (auto c = instance->as_class())
        members = c->members();
    else if (auto enumeration = instance->as_enumeration()) {
        /* [temp.inst]/3: named: defined (a failure is reported there) */
        (void)TemplateRules(context).define(*enumeration);
        members = enumeration->members();
    }
    if (auto member = member_instance(context, members, from))
        return member;
    return from;
}

/* the callee of a dependent call with what it depends on substituted, the
   name still to be looked up */
Analysed<Expression> Substitution::callee(Expression pattern)
{
    Location at = pattern.where();
    if (pattern.kind() == ExpressionKind::DependentMember) {
        auto object = expression(pattern.dependent_object());
        if (!object)
            return object.failure();
        auto named = written_name(pattern.dependent_named());
        if (!named)
            return named.failure();
        if (!*named)
            return invalid_arguments(at);
        return new (context) DependentMemberNode(at, *object, **named,
                                                 pattern.is_dependent_arrow(),
                                                 pattern.written_qualifier());
    }
    if (pattern.kind() == ExpressionKind::DependentScopeName) {
        auto named = written_name(pattern.dependent_named());
        if (!named)
            return named.failure();
        if (!*named)
            return invalid_arguments(at);
        /* (a class that a template-id named is one more level written) */
        WrittenQualifier written = pattern.written_qualifier();
        if ((*named)->as_dependent_name()->qualifier.as_class() &&
            pattern.scoped_qualifier().as_dependent_specialization())
            written.levels++;
        return new (context) DependentScopeNameNode(at, **named, written);
    }
    if (pattern.kind() != ExpressionKind::UnresolvedName)
        return pattern;
    if (pattern.type().as_dependent_name()) {
        auto named = written_name(pattern.type());
        if (!named)
            return named.failure();
        if (!*named)
            return invalid_arguments(at);
        return new (context) UnresolvedNameNode(
            at, pattern.unresolved_name(), pattern.unresolved_scope(),
            pattern.unresolved_before(), **named, pattern.written_qualifier());
    }
    auto specified = pattern.type().as_dependent_specialization();
    if (!specified)
        return pattern;
    ScratchFrame<TemplateArgument> given(context.scratch);
    auto valid = substituted_written_arguments(*specified, given);
    if (!valid)
        return valid.failure();
    if (!*valid)
        return context.ill_formed(at, "temp.deduct",
                                  "an explicit template argument invalid "
                                  "with the template's arguments");
    return new (context) UnresolvedNameNode(
        at, pattern.unresolved_name(), pattern.unresolved_scope(),
        pattern.unresolved_before(),
        Specializations(context).written(
            context.specialization(*specified).of(), given.span()),
        pattern.written_qualifier());
}

Failed Substitution::invalid_arguments(Location at)
{
    return context.ill_formed(at, "temp.inst",
                              "a type invalid with the template's arguments");
}

/* [temp.dep.expr]/5: whether a member's written name still depends: its
   qualifier or an argument of its template-id */
bool Substitution::waits(Type named) const
{
    auto parts = named.as_dependent_name();
    if (!parts->qualifier.is_placeholder() && parts->qualifier.is_dependent() &&
        !in_object_class(parts->qualifier))
        return true;
    if (parts->arguments)
        for (TemplateArgument argument :
             context.specialization(*parts->arguments).arguments())
            if (context.awaits_instantiation(argument))
                return true;
    return false;
}

/* [temp.mem], [temp.alias]/2: an operation whose operands still depend
   on a template's parameters this substitution leaves, or on the
   template's the arguments came from: made again as it is, on the
   substituted operands (none: nothing does) */
Analysed<Optional<Expression>>
Substitution::still_dependent(Expression pattern,
                              const ScratchFrame<Expression> &operands)
{
    bool call = pattern.dependent_form() == DependentForm::Call;
    bool dependent = false;
    ScratchFrame<Expression> made(context.scratch);
    for (Expression operand : operands) {
        if (!call || !made.empty()) {
            dependent = dependent || operand.is_type_dependent();
            made.append(operand);
            continue;
        }
        auto target = callee(operand);
        if (!target)
            return target.failure();
        made.append(*target);
        if (target->kind() == ExpressionKind::DependentMember)
            dependent = target->dependent_object().is_type_dependent() ||
                        waits(target->dependent_named());
        else if (target->kind() == ExpressionKind::DependentScopeName)
            dependent = target->scoped_qualifier().is_dependent();
        else if (auto specified = target->type().as_dependent_specialization())
            for (TemplateArgument argument :
                 context.specialization(*specified).arguments())
                dependent = dependent || context.awaits_instantiation(argument);
        else if (target->kind() != ExpressionKind::UnresolvedName)
            dependent = target->is_type_dependent();
        else if (target->type().as_dependent_name())
            dependent = waits(target->type());
    }
    Type result = pattern.type();
    if (pattern.dependent_form() == DependentForm::Cast ||
        pattern.dependent_form() == DependentForm::Construct ||
        pattern.dependent_form() == DependentForm::Initialize) {
        auto to = type(result);
        if (!to)
            return to.failure();
        if (!*to)
            return invalid_arguments(pattern.where());
        result = **to;
        /* ([dcl.type.class.deduct]: deduced now from the operands) */
        dependent = dependent || ClassDeduction::at_instantiation(result);
    }
    if (!dependent)
        return Optional<Expression>();
    return Optional<Expression>(
        context.rebuilt(pattern, made.span(), result, none_value));
}

/* [temp.dep.expr]: the operation of a dependent node, analysed on its
   substituted operands by its own rule */
Analysed<Expression>
Substitution::dependent(Expression pattern,
                        const ScratchFrame<Expression> &operands)
{
    Location at = pattern.where();
    ExpressionRules expressions(context);
    if (pattern.kind() == ExpressionKind::DependentMember) {
        auto member = dependent_member(pattern);
        if (!member)
            return member.failure();
        return expressions.member_expression(*member);
    }
    auto kept = still_dependent(pattern, operands);
    if (!kept)
        return kept.failure();
    if (*kept)
        return **kept;
    uint8_t op = pattern.dependent_operator();
    expressions.definition = definition;
    switch (pattern.dependent_form()) {
    case DependentForm::Binary:
        return expressions.binary_values(at, static_cast<BinaryOperator>(op),
                                         operands[0], operands[1]);
    case DependentForm::Unary:
        return expressions.unary_values(at, static_cast<UnaryOperator>(op),
                                        operands[0]);
    case DependentForm::Assignment: {
        Optional<BinaryOperator> compound;
        if (op != 0)
            compound = static_cast<BinaryOperator>(op - 1);
        return expressions.assignment_values(at, compound, operands[0],
                                             operands[1]);
    }
    case DependentForm::Increment:
        return expressions.increment_values(at, op, operands[0]);
    case DependentForm::Logical:
        return expressions.logical_values(at, op != 0, operands[0],
                                          operands[1]);
    case DependentForm::Comma:
        return expressions.comma_values(at, operands[0], operands[1]);
    case DependentForm::MemberPointer:
        return expressions.member_pointer_values(at, op != 0, operands[0],
                                                 operands[1]);
    case DependentForm::Conditional:
        if (op != 0)
            return expressions.omitted_conditional_values(at, at, operands[0],
                                                          operands[1]);
        return expressions.conditional_values(at, at, operands[0], operands[1],
                                              operands[2]);
    case DependentForm::Subscript:
        return expressions.subscript_values(at, operands[0], operands[1]);
    case DependentForm::AddressOf:
        /* [over.over]/1: the address of an overload set waits for its
           target */
        if (operands[0].kind() == ExpressionKind::OverloadSet)
            return OverloadedAddress(context).with_address(at, operands[0]);
        [[fallthrough]];
    case DependentForm::Indirection:
        return expressions.address_or_indirection(
            at, pattern.dependent_form() == DependentForm::Indirection,
            operands[0]);
    case DependentForm::VaArg: {
        auto named = type(pattern.type());
        if (!named)
            return named.failure();
        if (!*named)
            return invalid_arguments(at);
        return expressions.va_arg_value(at, SyntaxElement(), operands[0],
                                        **named);
    }
    case DependentForm::Cast: {
        /* [expr.cast], [expr.type.conv]/2, the named casts: the cast
           written, to the substituted type */
        auto to_substituted = type(pattern.type());
        if (!to_substituted)
            return to_substituted.failure();
        Optional<Type> to = *to_substituted;
        if (!to)
            return context.ill_formed(at, "temp.inst",
                                      "a type invalid with the template's "
                                      "arguments");
        auto written = static_cast<WrittenCast>(pattern.dependent_operator());
        if (written == WrittenCast::ConvertVector)
            return expressions.convert_vector(at, *to, operands[0]);
        /* [expr.type.conv]/2: T(e) of a class type direct-initializes */
        if (written == WrittenCast::Functional && to->as_class()) {
            InitializationRules initialization(
                context,
                {.kind = InitializedEntity::Kind::Variable, .place = at});
            ScratchFrame<Expression> given(context.scratch);
            given.append(operands[0]);
            return initialization.of_type(
                initialization.direct_initialize(*to, at, given), *to);
        }
        return expressions.explicit_conversion(at, *to, operands[0], written);
    }
    case DependentForm::Construct: {
        /* [dcl.init]/17.6.2, /16.3: T(args) direct-initialized */
        auto written =
            static_cast<DependentConstruct>(pattern.dependent_operator());
        auto destination_substituted = type(pattern.type());
        if (!destination_substituted)
            return destination_substituted.failure();
        Optional<Type> destination = *destination_substituted;
        if (!destination)
            return context.ill_formed(at, "temp.inst",
                                      "a type invalid with the template's "
                                      "arguments");
        /* [expr.type.conv]/2: an object of the type: a complete one */
        if (Checked made = TemplateRules(context).complete(*destination, at);
            !made)
            return made.failure();
        if (destination->as_class() && !destination->is_complete())
            return context.ill_formed(at, "expr.type.conv",
                                      "'{}' is an incomplete type",
                                      *destination);
        InitializedEntity::Kind kind = InitializedEntity::Kind::Variable;
        if (written == DependentConstruct::Subobject ||
            written == DependentConstruct::BracedSubobject)
            kind = InitializedEntity::Kind::Base;
        InitializationRules initialization(context,
                                           {.kind = kind, .place = at});
        /* [dcl.init.list]/3: T{args} */
        if (written == DependentConstruct::Braced ||
            written == DependentConstruct::BracedSubobject)
            return initialization.of_type(initialization.list_initialize(
                                              *destination, operands[0], false),
                                          *destination);
        ScratchFrame<Expression> given(context.scratch);
        for (Expression operand : operands)
            given.append(operand);
        return initialization.of_type(
            initialization.direct_initialize(*destination, at, given),
            *destination);
    }
    case DependentForm::Initialize: {
        auto destination_substituted = type(pattern.type());
        if (!destination_substituted)
            return destination_substituted.failure();
        Optional<Type> destination = *destination_substituted;
        if (!destination)
            return context.ill_formed(at, "temp.inst",
                                      "a type invalid with the template's "
                                      "arguments");
        InitializedEntity::Kind kind = InitializedEntity::Kind::Variable;
        if (static_cast<InitializedEntity::Kind>(
                pattern.dependent_operator()) ==
            InitializedEntity::Kind::Return)
            kind = InitializedEntity::Kind::Return;
        InitializationRules initialization(context,
                                           {.kind = kind, .place = at});
        if (kind == InitializedEntity::Kind::Return)
            return initialization.returned_value(*destination, operands[0]);
        return initialization.copy_initialize(*destination, operands[0]);
    }
    case DependentForm::Call: {
        /* [temp.dep.candidate]: "the usual lookup rules ... from the
           template definition context" and argument-dependent lookup from
           both contexts (the instantiation's: the functions declared
           before the end of the translation unit, [temp.point]/7) */
        Expression callee = operands[0];
        ScratchFrame<Expression> call_arguments(context.scratch);
        for (uint32_t i = 1; i < operands.size(); i++)
            call_arguments.append(operands[i]);
        ScratchFrame<SyntaxElement> written(context.scratch);
        if (callee.kind() == ExpressionKind::DependentMember) {
            auto member = dependent_member(callee);
            if (!member)
                return member.failure();
            if (member->found.empty() || !member->found.all_functions()) {
                auto target = expressions.member_expression(*member);
                if (target && target->kind() == ExpressionKind::Property)
                    target = expressions.property_read(*target);
                if (!target)
                    return target.failure();
                return expressions.called_value(
                    {.callee = {}, .at = at, .parenthesis = at, .closing = at},
                    *target, call_arguments, written);
            }
            /* (copied: the call's specializations append to their
               table) */
            ScratchFrame<TemplateArgument> explicit_(context.scratch);
            Optional<CheckedSpan<const TemplateArgument>> substituted;
            if (member->substituted) {
                for (TemplateArgument argument :
                     context.specialization(*member->substituted).arguments())
                    explicit_.append(argument);
                substituted = explicit_.span();
            }
            return expressions.member_function_call(
                SyntaxElement(), at, member->name, member->object,
                member->found, call_arguments, written, at, none_value,
                substituted, member->qualified);
        }
        if (callee.kind() == ExpressionKind::DependentScopeName)
            return scoped_call(callee, at, call_arguments, written);
        /* [over.call.func]: (&f)(...), of the overload set the callee
           became */
        if (callee.kind() == ExpressionKind::OverloadSet &&
            !callee.is_type_dependent())
            return expressions.overload_set_call(SyntaxElement(), at, callee,
                                                 call_arguments, written);
        /* (a callee of any other form is substituted already) */
        if (callee.kind() != ExpressionKind::UnresolvedName)
            return expressions.called_value(
                {.callee = {}, .at = at, .parenthesis = at, .closing = at},
                callee, call_arguments, written);
        Name name = callee.unresolved_name();
        LookupResult found;
        bool qualified = pattern.dependent_operator() == 1;
        {
            EnteredScope defined_in(context, callee.unresolved_scope());
            /* [temp.dep.candidate]/1: "the candidate functions are found
               using the usual lookup rules from the template definition
               context": the declarations made before it (argument-
               dependent lookup adds those of the instantiation context,
               Note 1) */
            NameLookup as_at_definition(context);
            as_at_definition.before(callee.unresolved_before());
            auto looked_up = as_at_definition.unqualified(name, at);
            if (!looked_up)
                return looked_up.failure();
            found = *looked_up;
        }
        /* [temp.dep.type]/5: a member of the current instantiation: the
           specialization's */
        /* (the class the name was looked up in: the member's own, or a
           base's, [class.access.base]/5 naming the derived class) */
        if (auto first = found.first()) {
            Optional<Declaration> owner = first->scope().owner();
            if (auto naming = found.naming())
                owner = Declaration(*naming);
            if (owner)
                if (auto instance = instance_of(*owner);
                    instance && instance->as_class()) {
                    if (Checked made = TemplateRules(context).complete(
                            *instance->as_class());
                        !made)
                        return made.failure();
                    auto members = MemberLookupRules(context).lookup(
                        *instance->as_class(), name, at);
                    if (!members)
                        return members.failure();
                    found = members->found;
                }
        }
        for (Declaration d : found)
            if (!d.as_function() && !d.as_template())
                return context.not_yet(at, "temp.dep.candidate",
                                       "a dependent call through an object");
        if (found.empty() && !qualified) {
            auto builtin = expressions.builtin_call(
                SyntaxElement(), at, name, call_arguments, written, at);
            if (!builtin)
                return builtin.failure();
            if (*builtin)
                return **builtin;
            /* [lex.name]/3: a reserved name nothing declares; with an
               argument of a class type, the classes' friends were asked
               ([basic.lookup.argdep]) and the call is simply invalid */
            bool of_classes = false;
            for (Expression argument : call_arguments) {
                Type type = argument.type();
                while (auto pointer = type.as_pointer())
                    type = pointer->pointee();
                of_classes = of_classes || type.as_class().has_value();
            }
            if (context.is_reserved(name) && !of_classes &&
                !ArgumentDependentLookup(context, name, found, call_arguments)
                     .next())
                return context.not_yet(at, "lex.name",
                                       "a builtin of the implementation");
        }
        /* [temp.arg.explicit]: a template-id's explicit arguments,
           substituted */
        ScratchFrame<TemplateArgument> specified(context.scratch);
        auto explicit_ = callee.type().as_dependent_specialization();
        if (explicit_) {
            auto valid = substituted_written_arguments(*explicit_, specified);
            if (!valid)
                return valid.failure();
            if (!*valid)
                return context.ill_formed(at, "temp.deduct",
                                          "an explicit template argument "
                                          "invalid with the template's "
                                          "arguments");
        }
        /* (of a template-id lookup found no template for) */
        bool unfound = callee.type().as_dependent_name().has_value();
        if (unfound) {
            auto named = written_name(callee.type());
            if (!named)
                return named.failure();
            if (!*named)
                return invalid_arguments(at);
            for (TemplateArgument argument :
                 (*named)->dependent_name_arguments()->arguments())
                specified.append(argument);
        }
        if (found.empty() && !qualified) {
            if (Checked visible = declared_too_late(callee, call_arguments, at);
                !visible)
                return visible.failure();
        }
        Optional<CheckedSpan<const TemplateArgument>> given;
        if (explicit_ || unfound)
            given = CheckedSpan<const TemplateArgument>(specified.span());
        /* [class.mfct.non-static]/3: a member of the instance */
        auto object = expressions.implied_object(at, found);
        if (!object)
            return object.failure();
        if (*object)
            return expressions.member_function_call(
                SyntaxElement(), at, name, **object, found, call_arguments,
                written, at, none_value, given);
        /* ([basic.lookup.argdep]/1: an unqualified name's alone) */
        WrittenQualifier qualifier = callee.written_qualifier();
        bool unqualified = qualifier.levels == 0 && !qualifier.global;
        return expressions.named_call(SyntaxElement(), at, name, found,
                                      unqualified, call_arguments, written,
                                      none_value, given);
    }
    default:
        return context.not_yet(at, "temp.inst",
                               "this dependent expression instantiated");
    }
}

/* [temp.dep.expr]/5: E1.name, E1 substituted, the name looked up in its
   class */
Analysed<MemberLookup> Substitution::dependent_member(Expression pattern)
{
    Location at = pattern.where();
    auto object = expression(pattern.dependent_object());
    if (!object)
        return object.failure();
    auto named = written_name(pattern.dependent_named());
    if (!named)
        return named.failure();
    if (!*named)
        return invalid_arguments(at);
    auto parts = (*named)->as_dependent_name();
    bool arrow = pattern.is_dependent_arrow();
    MemberLookup still{.object = *object,
                       .place = at,
                       .name = parts->name,
                       .found = {},
                       .arrow = arrow,
                       .dependent = true,
                       .written = **named,
                       .written_qualifier = pattern.written_qualifier()};
    bool of_object = in_object_class(parts->qualifier);
    if (object->is_type_dependent() ||
        (!parts->qualifier.is_placeholder() && !of_object &&
         parts->qualifier.is_dependent()))
        return still;
    Optional<Class> naming;
    if (of_object) {
        auto qualified = object_class_member(
            at, *object, parts->qualifier.as_dependent_name()->name, arrow);
        if (!qualified)
            return qualified.failure();
        naming = *qualified;
    } else if (!parts->qualifier.is_placeholder()) {
        naming = parts->qualifier.as_class();
        if (!naming)
            return context.ill_formed(at, "basic.lookup.qual",
                                      "'{}' is not a class, namespace, or "
                                      "enumeration",
                                      parts->qualifier);
    }
    Optional<Type> converts_to;
    if (parts->name.is_conversion()) {
        converts_to =
            context.specialization(*parts->arguments).argument_type(0);
        if (converts_to->is_dependent())
            return still;
    }
    auto found = ExpressionRules(context).member_lookup(
        at, SyntaxElement(), at, *object, parts->name, arrow, naming,
        converts_to);
    if (!found)
        return found.failure();
    MemberLookup looked_up = *found;
    if (looked_up.dependent) {
        looked_up.written = **named;
        return looked_up;
    }
    looked_up.qualified = naming.has_value();
    if (!converts_to)
        looked_up.substituted = parts->arguments;
    return looked_up;
}

/* [stmt.pre]/4: a condition contextually converted to bool, which the
   pattern left unconverted when it was dependent */
Analysed<Expression> Substitution::condition(Expression pattern)
{
    auto made = expression(pattern);
    if (!made)
        return made.failure();
    if (!pattern.is_type_dependent())
        return *made;
    auto converted =
        ExpressionRules(context).contextually_converted(pattern.where(), *made);
    if (!converted)
        return converted.failure();
    if (!*converted)
        return context.ill_formed(pattern.where(), "conv",
                                  "value of type '{}' is not contextually "
                                  "convertible to 'bool'",
                                  made->type());
    return **converted;
}

Analysed<Optional<Statement>>
Substitution::optional(Optional<Statement> pattern)
{
    if (!pattern)
        return Optional<Statement>();
    auto made = statement(*pattern);
    if (!made)
        return made.failure();
    return Optional<Statement>(*made);
}

Analysed<Optional<Expression>>
Substitution::optional(Optional<Expression> pattern)
{
    if (!pattern)
        return Optional<Expression>();
    auto made = expression(*pattern);
    if (!made)
        return made.failure();
    return Optional<Expression>(*made);
}

/* [expr.new]: a dependent one, analysed again of the substituted type,
   bound, new-placement and clauses */
/* one expression of an expression-list, or the elements of a pack
   expansion ([temp.variadic]/5) */
Checked Substitution::operand_of_list(Expression operand,
                                      ScratchFrame<Expression> &made)
{
    if (operand.kind() == ExpressionKind::Dependent &&
        operand.dependent_form() == DependentForm::Expansion)
        return expand(operand, made);
    auto one = expression(operand);
    if (!one)
        return one.failure();
    made.append(*one);
    return done;
}

Analysed<Expression> Substitution::dependent_new(Expression pattern)
{
    Location at = pattern.where();
    NewForm form = pattern.new_form();
    auto allocated = type(pattern.type().as_pointer()->pointee());
    if (!allocated)
        return allocated.failure();
    if (!*allocated)
        return context.ill_formed(at, "temp.inst",
                                  "a type invalid with the template's "
                                  "arguments");
    NewParts parts{.written = {},
                   .at = at,
                   .global = form.global,
                   .allocated = **allocated,
                   .count = none_value,
                   .form = form.written,
                   .braced = {}};
    if (auto count = pattern.element_count()) {
        auto made = expression(*count);
        if (!made)
            return made.failure();
        parts.count = *made;
    }
    /* (a frame is filled while it is the top one: the clauses, then the
       new-placement's arguments before them) */
    uint32_t start = pattern.placement_start();
    ScratchFrame<Expression> clauses(context.scratch);
    uint32_t position = 0;
    for (Expression operand : pattern.operands())
        if (position++ >= start + form.placement) {
            if (Checked made = operand_of_list(operand, clauses); !made)
                return made.failure();
        }
    ScratchFrame<Expression> placement(context.scratch);
    position = 0;
    for (Expression operand : pattern.operands()) {
        if (position >= start && position < start + form.placement) {
            if (Checked made = operand_of_list(operand, placement); !made)
                return made.failure();
        }
        position++;
    }
    return ExpressionRules(context).new_values(parts, placement, clauses);
}

/* [dcl.spec.auto]/12: the return type of the function instantiated is
   deduced from the return statements made */
bool Substitution::deduces_return() const
{
    auto f = context.enclosing_function();
    return f && f->declared_return_type().has_placeholder();
}

/* [dcl.spec.auto]/1: a variable whose placeholder type this instantiation
   deduces: its type, and its initializer converted to it */
Analysed<Substitution::Deduced> Substitution::deduced(Variable pattern)
{
    Location at = pattern.where();
    auto written = type(pattern.declared_type());
    if (!written)
        return written.failure();
    if (!*written)
        return context.ill_formed(at, "temp.inst",
                                  "a type invalid with the template's "
                                  "arguments");
    auto value = expression(*pattern.initializer());
    if (value)
        value = OverloadedAddress(context).settled(*value);
    if (!value)
        return value.failure();
    auto found = DeclarationRules(context).deduced_type(at, pattern.name(),
                                                        **written, *value);
    if (!found)
        return found.failure();
    /* ([temp.mem]: within an enclosing template still) */
    if (found->completed.is_dependent())
        return context.not_yet(at, "temp.inst",
                               "a placeholder type still dependent once "
                               "instantiated");
    InitializationRules initialization(
        context, {.kind = InitializedEntity::Kind::Variable, .place = at});
    auto converted = initialization.copy_initialize(found->completed, *value);
    if (!converted)
        return converted.failure();
    return Deduced{.type = found->completed, .initializer = *converted};
}

Analysed<Statement> Substitution::statement(Statement pattern)
{
    Restore<bool> empty(empty_arrays, true);
    Location at = pattern.where();
    switch (pattern.kind()) {
    case StatementKind::Compound: {
        /* [basic.scope.block]: its own block scope */
        BlockScope block(context);
        ScratchFrame<Statement> made(context.scratch);
        Failures failed;
        for (Statement s : pattern.statements()) {
            auto one = statement(s);
            if (!one) {
                failed.add(one.failure());
                /* (what a declaration's implied check found invalid is
                   used below it: nothing more is reported) */
                bool implied = s.kind() == StatementKind::StaticAssert &&
                               !s.assertion_written() &&
                               one.failure().why == Failure::Diagnosed;
                if (implied || !declares_nothing_after(s.kind()))
                    break;
                continue;
            }
            made.append(*one);
        }
        if (failed)
            return failed.failed();
        Statement compound = new (context) CompoundNode(at, made);
        /* ([stmt.goto], [stmt.dcl]/3: the function's body) */
        if (context.scope().enclosing()->kind() ==
            ScopeKind::FunctionParameters)
            if (Checked checked = StatementRules(context).check_jumps(true);
                !checked)
                return checked.failure();
        return compound;
    }
    case StatementKind::Return:
    case StatementKind::Expression: {
        auto operand = optional(pattern.operand());
        if (!operand)
            return operand.failure();
        if (pattern.kind() == StatementKind::Return) {
            Analysed<Statement> made =
                Statement(new (context) ReturnNode(at, *operand));
            /* [stmt.return]/2: without an operand, or with one of type
               void, as the return type made allows */
            if (deduces_return() || !*operand || (*operand)->type().is_void())
                made = StatementRules(context).returned(at, *operand, false);
            if (!made || !pattern.is_musttail())
                return made;
            return StatementRules(context).tail_return(*made);
        }
        return new (context) ExpressionStatementNode(at, *operand);
    }
    case StatementKind::Declaration:
        return declaration_statement(pattern);
    case StatementKind::If: {
        BlockScope block(context);
        ScopeEntry entry = ScopeEntry::Free;
        if (pattern.is_constexpr_if())
            entry = ScopeEntry::ConstexprIf;
        auto init = optional(pattern.init_statement());
        if (!init)
            return init.failure();
        auto condition_made = condition(pattern.condition());
        if (!condition_made)
            return condition_made.failure();
        /* [temp.inst]/1, [stmt.if]/2: the discarded substatement is not
           instantiated */
        if (pattern.is_constexpr_if() &&
            !condition_made->is_value_dependent()) {
            StatementRules statements(context);
            auto held = statements.constexpr_if_value(*condition_made);
            if (!held)
                return held.failure();
            Optional<Statement> written = pattern.else_statement();
            if (*held)
                written = pattern.then_statement();
            auto taken = substatement(written, entry);
            if (!taken)
                return taken.failure();
            return statements.constexpr_if_taken(at, *init, *taken);
        }
        auto then = substatement(pattern.then_statement(), entry);
        if (!then)
            return then.failure();
        auto otherwise = substatement(pattern.else_statement(), entry);
        if (!otherwise)
            return otherwise.failure();
        return new (context) IfNode(at, *init, *condition_made, **then,
                                    *otherwise, pattern.is_constexpr_if());
    }
    case StatementKind::While:
    case StatementKind::Do:
    case StatementKind::For: {
        BlockScope block(context);
        auto init = optional(pattern.init_statement());
        if (!init)
            return init.failure();
        auto declared = optional(pattern.condition_declaration());
        if (!declared)
            return declared.failure();
        Optional<Expression> loop_condition;
        if (auto written = pattern.loop_condition()) {
            auto made = condition(*written);
            if (!made)
                return made.failure();
            loop_condition = *made;
        }
        auto increment = optional(pattern.increment());
        if (!increment)
            return increment.failure();
        auto body = substatement(pattern.body(), ScopeEntry::Free);
        if (!body)
            return body.failure();
        if (*declared)
            return new (context)
                ConditionLoopNode(pattern.kind(), at, **declared,
                                  *loop_condition, *increment, **body);
        return new (context) LoopNode(pattern.kind(), at, *init, loop_condition,
                                      *increment, **body);
    }
    case StatementKind::Switch: {
        BlockScope block(context);
        auto init = optional(pattern.init_statement());
        if (!init)
            return init.failure();
        auto given = expression(*pattern.loop_condition());
        if (!given)
            return given.failure();
        StatementRules statements(context);
        Expression switched = *given;
        if (pattern.loop_condition()->is_type_dependent()) {
            auto promoted = statements.switch_condition(at, switched);
            if (!promoted)
                return promoted.failure();
            switched = *promoted;
        }
        Type switch_type = switched.type().unqualified();
        Restore<Context::Nesting> nesting(
            context.nesting, statements.switch_nesting(switch_type));
        auto body = substatement(pattern.body(), ScopeEntry::Free);
        if (!body)
            return body.failure();
        if (Checked distinct = statements.distinct_cases(**body, switch_type);
            !distinct)
            return distinct.failure();
        return new (context) LoopNode(StatementKind::Switch, at, *init,
                                      switched, none_value, **body);
    }
    case StatementKind::Case: {
        StatementRules statements(context);
        if (Checked checked = statements.jump_into_scope(at); !checked)
            return checked.failure();
        auto value = case_constant(pattern.case_expression());
        if (!value)
            return value.failure();
        auto last = case_constant(pattern.case_last_expression());
        if (!last)
            return last.failure();
        auto labeled = statement(pattern.labeled());
        if (!labeled)
            return labeled.failure();
        return new (context) CaseNode(at, *value, *last, *labeled);
    }
    /* [except.pre] */
    case StatementKind::Try: {
        if (Checked allowed = exceptions_available(context, at, "try");
            !allowed)
            return allowed.failure();
        auto body = substatement(pattern.body(), ScopeEntry::Try);
        if (!body)
            return body.failure();
        ScratchFrame<Statement> handlers(context.scratch);
        /* (each handler's errors are its own) */
        Failures failed;
        for (Statement one : pattern.handlers()) {
            auto made = statement(one);
            if (!made) {
                failed.add(made.failure());
                continue;
            }
            handlers.append(*made);
        }
        if (failed)
            return failed.failed();
        if (context.scope().kind() == ScopeKind::FunctionParameters)
            if (Checked checked = StatementRules(context).check_jumps(true);
                !checked)
                return checked.failure();
        return new (context) TryNode(at, **body, handlers);
    }
    case StatementKind::Handler: {
        BlockScope block(context);
        context.restrict_entry(ScopeEntry::Handler);
        Optional<Variable> variable;
        /* (its type as written, decided now) */
        if (auto written = pattern.caught_type();
            written && written->is_dependent()) {
            auto type_made = type(*written);
            if (!type_made)
                return type_made.failure();
            if (!*type_made)
                return context.ill_formed(at, "except.handle",
                                          "a handler's type invalid with the "
                                          "template's arguments");
            Location place = at;
            Optional<Name> name;
            auto declared = pattern.caught_variable();
            if (declared) {
                place = declared->where();
                name = declared->name();
            }
            auto caught =
                StatementRules(context).caught(place, **type_made, name);
            if (!caught)
                return caught.failure();
            if (declared && caught->variable)
                rename(*declared, *caught->variable);
            auto body = statement(pattern.body());
            if (!body)
                return body.failure();
            return new (context)
                HandlerNode(at, caught->type, caught->variable, *body);
        }
        if (auto declared = pattern.caught_variable()) {
            Variable instance = declared_instance(*declared, declared->type());
            context.initialize_variable(instance, *declared->initializer());
            variable = instance;
        }
        auto body = statement(pattern.body());
        if (!body)
            return body.failure();
        return new (context)
            HandlerNode(at, pattern.caught_type(), variable, *body);
    }
    /* [stmt.label]: the instantiation's own labels, of the same names */
    case StatementKind::Label: {
        auto placed =
            StatementRules(context).placed_label(pattern.label().name(), at);
        if (!placed)
            return placed.failure();
        auto labeled = statement(pattern.labeled());
        if (!labeled)
            return labeled.failure();
        return new (context)
            LabelNode(StatementKind::Label, at, *placed, *labeled);
    }
    case StatementKind::LocalLabel: {
        Label made = context.make_label(pattern.label().name(), at, true);
        auto labeled = statement(pattern.labeled());
        if (!labeled)
            return labeled.failure();
        return new (context)
            LabelNode(StatementKind::LocalLabel, at, made, *labeled);
    }
    case StatementKind::Goto: {
        StatementRules statements(context);
        return statements.jump_to(
            at, statements.label_named(pattern.label().name(), at, false));
    }
    case StatementKind::Assume: {
        auto operand = expression(*pattern.operand());
        if (!operand)
            return operand.failure();
        return StatementRules(context).assume(at, *operand, false);
    }
    case StatementKind::Assembly: {
        StatementRules statements(context);
        Assembly assembly = pattern.assembly();
        ScratchFrame<AssemblyPart> parts(context.scratch);
        Failures failed;
        for (AssemblyPart part : assembly.parts()) {
            if (part.operand) {
                auto operand = expression(*part.operand);
                if (!operand) {
                    failed.add(operand.failure());
                    continue;
                }
                part.operand = *operand;
            }
            if (part.label)
                part.label =
                    statements.label_named(part.label->name(), at, false);
            parts.append(part);
        }
        if (failed)
            return failed.failed();
        return statements.assembly(at, assembly.form(), parts);
    }
    case StatementKind::ComputedGoto: {
        auto target = expression(*pattern.operand());
        if (!target)
            return target.failure();
        return StatementRules(context).jump_through(at, *target);
    }
    case StatementKind::RangeFor:
        return range_for(pattern);
    case StatementKind::Fallthrough:
    case StatementKind::Break:
    case StatementKind::Continue:
        return new (context) JumpNode(pattern.kind(), at);
    /* [temp.res]/8: evaluated with this instantiation's arguments */
    case StatementKind::StaticAssert: {
        auto condition = expression(pattern.assertion());
        if (!condition)
            return condition.failure();
        if (condition->is_value_dependent())
            return new (context)
                StaticAssertNode(at, *condition, pattern.assertion_written());
        if (Checked held = DeclarationRules(context).instantiated_assertion(
                pattern.assertion_written(), *condition, at);
            !held)
            return held.failure();
        return new (context) ExpressionStatementNode(at, none_value);
    }
    }
    return context.not_yet(at, "temp.inst", "this statement instantiated");
}

Analysed<Expression> Substitution::initializer(Expression pattern)
{
    Optional<Expression> kept;
    if (auto asked = context.initializer_check(pattern)) {
        auto held = expression(*asked);
        if (!held)
            return held.failure();
        if (held->is_value_dependent())
            kept = *held;
        else if (Checked holds =
                     DeclarationRules(context).instantiated_assertion(
                         0, *held, pattern.where());
                 !holds)
            return holds.failure();
    }
    auto made = expression(pattern);
    /* (a dependent one goes on to what was made) */
    if (made && kept)
        context.record_initializer_check(*made, *kept);
    return made;
}

/* [stmt.select]/2, [stmt.iter]/2: a substatement, a block scope */
Analysed<Optional<Statement>>
Substitution::substatement(Optional<Statement> pattern, ScopeEntry entry)
{
    BlockScope block(context);
    context.restrict_entry(entry);
    return optional(pattern);
}

/* [stmt.switch]/2: a case's constant of the instantiation's switch */
Analysed<Optional<Expression>>
Substitution::case_constant(Optional<Expression> pattern)
{
    if (!pattern)
        return Optional<Expression>();
    auto made = expression(*pattern);
    if (!made)
        return made.failure();
    auto constant = StatementRules(context).case_constant(
        *made, *context.nesting.switch_type);
    if (!constant)
        return constant.failure();
    return Optional<Expression>(*constant);
}

/* [dcl.spec.auto]/1: of the types a placeholder is deduced for */
static bool has_placeholder(Type type)
{
    if (auto reference = type.as_reference())
        return has_placeholder(reference->referred());
    if (auto pointer = type.as_pointer())
        return has_placeholder(pointer->pointee());
    return type.is_placeholder();
}

/* [stmt.ranged]: what the statement is equivalent to, of the range the
   arguments make */
Analysed<Statement> Substitution::range_for(Statement pattern)
{
    Location at = pattern.where();
    BlockScope block(context);
    auto range = expression(pattern.range());
    if (!range)
        return range.failure();
    Variable variable = pattern.range_variable();
    auto declared = type(pattern.range_declared_type());
    if (!declared)
        return declared.failure();
    if (!*declared)
        return context.ill_formed(at, "temp.inst",
                                  "a type invalid with the template's "
                                  "arguments");
    NamedDeclaration again{.at = variable.where(),
                           .id = {},
                           .name = variable.name(),
                           .type = **declared,
                           .placeholder = has_placeholder(**declared),
                           .constexpr_ = variable.is_constexpr()};
    if (range->is_type_dependent())
        return context.not_yet(at, "temp.inst",
                               "a range-based for instantiated with a "
                               "dependent range");
    RangeForRules loop(context, range->where());
    if (Checked begun = loop.begin(*range); !begun)
        return begun.failure();
    BlockScope iteration(context);
    /* [dcl.struct.bind]: the bindings follow their variable */
    ScratchFrame<Variable> bound(context.scratch);
    bool following = true;
    for (Declaration d : variable.scope().members_after(variable)) {
        auto binding = d.as_variable();
        following = following && binding && binding->binding();
        if (following)
            bound.append(*binding);
    }
    ScratchFrame<DeclarationRules::BoundName> names(context.scratch);
    for (Variable binding : bound)
        names.append({.name = binding.name(), .where = binding.where()});
    if (names.empty()) {
        auto one_element = loop.element(again);
        if (!one_element)
            return one_element.failure();
        rename(variable, *one_element);
    } else {
        if (Checked made = loop.bindings(variable.where(), **declared, names);
            !made)
            return made.failure();
        uint32_t next = 0;
        for (Declaration d : context.scope().members_after(none_value))
            if (auto instance = d.as_variable();
                instance && instance->binding())
                rename(bound[next++], *instance);
    }
    auto body = substatement(pattern.body(), ScopeEntry::Free);
    if (!body)
        return body.failure();
    return loop.statement(at, none_value, **body);
}

/* [stmt.dcl]: the pattern's variables declared again, of their
   substituted types, with their substituted initializers */
/* `e` is the variable of a structured binding declaration: its bindings
   follow it */
bool Substitution::is_bound(Statement pattern, Variable e) const
{
    bool after = false;
    for (Variable variable : pattern.variables()) {
        if (after)
            return static_cast<bool>(variable.binding());
        after = variable == e;
    }
    return false;
}

/* [dcl.struct.bind]: the declaration of `e` and its bindings instantiated */
Checked Substitution::bind(Statement pattern, Variable e)
{
    auto declared = type(e.declared_type());
    if (!declared)
        return declared.failure();
    auto initial = expression(*e.initializer());
    if (!initial)
        return initial.failure();
    ScratchFrame<DeclarationRules::BoundName> names(context.scratch);
    bool after = false;
    for (Variable variable : pattern.variables()) {
        if (after && !variable.binding())
            break;
        if (after)
            names.append({.name = variable.name(), .where = variable.where()});
        after = after || variable == e;
    }
    Scope block = context.scope();
    Optional<Declaration> before = block.last();
    if (Checked bound =
            DeclarationRules(context).bind(e.where(), **declared, *initial,
                                           {.duration = e.storage_duration(),
                                            .constexpr_ = false,
                                            .internal = false,
                                            .defined = true},
                                           names);
        !bound)
        return bound.failure();
    /* (the pattern's binding of each new one, by its name) */
    after = false;
    ScratchFrame<Variable> bound_here(context.scratch);
    for (Declaration d : block.members_after(before))
        if (auto variable = d.as_variable())
            bound_here.append(*variable);
    uint32_t next = 0;
    for (Variable variable : pattern.variables()) {
        if (after && !variable.binding())
            break;
        if (after) {
            while (!bound_here[next].binding())
                next++;
            rename(variable, bound_here[next++]);
        }
        after = after || variable == e;
    }
    return done;
}

/* [dcl.constexpr]/10, [dcl.constinit]/2: a local variable's initializer,
   checked once the arguments are known */
Checked Substitution::initialized(Variable instance, Expression value)
{
    Location at = instance.where();
    InitializationRules initialization(
        context, {.kind = InitializedEntity::Kind::Variable, .place = at});
    if (Checked checked = initialization.check_constexpr(at, instance, value);
        !checked)
        return checked;
    if (Checked checked = initialization.check_constinit(at, instance, value);
        !checked)
        return checked;
    context.initialize_variable(instance, value);
    return done;
}

Variable Substitution::declared_instance(Variable pattern, Type type)
{
    Variable instance =
        context.declare_variable(pattern.where(), pattern.name(), type,
                                 {.duration = pattern.storage_duration(),
                                  .constexpr_ = pattern.is_constexpr(),
                                  .internal = false,
                                  .defined = true,
                                  .constinit_ = pattern.is_constinit(),
                                  .thread_ = pattern.thread_storage()});
    rename(pattern, instance);
    record_local(pattern, instance);
    return instance;
}

Checked Substitution::destroyed(Variable instance)
{
    if (auto c = instance.type().element_type().as_class())
        return AccessRules(context).destructor_accessible(
            instance.where(), *c, AccessRules::Destroyed::Variable);
    return done;
}

Analysed<Statement> Substitution::declaration_statement(Statement pattern)
{
    Scope block = context.scope();
    Optional<Declaration> before = block.last();
    /* [class.local]: a class or enumeration no variable is of too */
    if (auto declared = pattern.declared_type()) {
        Type named = Type::placeholder();
        if (auto enumeration = declared->as_enumeration())
            named = Type::of_enumeration(*enumeration);
        else
            named = Type::of_class(*declared);
        if (auto made = type(named); !made)
            return made.failure();
    }
    for (Variable variable : pattern.variables()) {
        /* [dcl.struct.bind]: made with the variable they are of */
        if (variable.binding())
            continue;
        if (is_bound(pattern, variable)) {
            if (Checked bound = bind(pattern, variable); !bound)
                return bound.failure();
            continue;
        }
        if (variable.declared_type().has_placeholder()) {
            auto found = deduced(variable);
            if (!found)
                return found.failure();
            Variable instance = declared_instance(variable, found->type);
            if (Checked aligned = TemplateRules(context).instantiate_alignment(
                    *this, variable, instance, found->type);
                !aligned)
                return aligned.failure();
            if (Checked carried =
                    DeclarationRules(context).cleanup_instantiated(variable,
                                                                   instance);
                !carried)
                return carried.failure();
            if (Checked made = initialized(instance, found->initializer); !made)
                return made.failure();
            if (Checked checked = destroyed(instance); !checked)
                return checked.failure();
            if (Checked kept =
                    DeclarationRules(context).deduced_alias(instance);
                !kept)
                return kept.failure();
            continue;
        }
        AliasAlignment named;
        auto declared_substituted = type_keeping(variable.type(), named);
        if (!declared_substituted)
            return declared_substituted.failure();
        Optional<Type> declared = *declared_substituted;
        if (!declared)
            return context.ill_formed(variable.where(), "temp.inst",
                                      "a type invalid with the template's "
                                      "arguments");
        if (Checked made = TemplateRules(context).complete(*declared); !made)
            return made.failure();
        /* [basic.def]/5 */
        if (declared->as_class() && !declared->is_dependent() &&
            !declared->is_complete())
            return context.ill_formed(variable.where(), "basic.def",
                                      "variable has incomplete type '{}'",
                                      *declared);
        Variable instance = declared_instance(variable, *declared);
        if (instance.type().is_variably_sized() &&
            !variable.type().is_variably_sized()) {
            if (instance.storage_duration() != StorageDuration::Automatic ||
                instance.is_constexpr())
                return context.ill_formed(
                    instance.where(), "ext:clang_vla",
                    "variable length array declaration cannot have 'static' "
                    "storage duration");
            if (variable.initializer())
                return context.ill_formed(instance.where(), "ext:clang_vla",
                                          "variable-sized object may not be "
                                          "initialized");
        }
        if (auto written = context.written_bounds(variable)) {
            auto bounds = expression(*written);
            if (!bounds)
                return bounds.failure();
            context.set_written_bounds(instance, *bounds);
        }
        if (Checked aligned = TemplateRules(context).instantiate_alignment(
                *this, variable, instance, *declared);
            !aligned)
            return aligned.failure();
        if (Checked kept = TemplateRules(context).substituted_alias(
                instance, *declared, named);
            !kept)
            return kept.failure();
        if (Checked carried = DeclarationRules(context).cleanup_instantiated(
                variable, instance);
            !carried)
            return carried.failure();
        if (Checked checked = destroyed(instance); !checked)
            return checked.failure();
        InitializationRules initialization(
            context, {.kind = InitializedEntity::Kind::Variable,
                      .place = variable.where()});
        if (auto initializer = variable.initializer()) {
            auto value = expression(*initializer);
            if (!value)
                return value.failure();
            /* [dcl.init.aggr]/6: an array of unknown bound has as many
               elements as its initializer */
            if (auto array = declared->as_array();
                array && !array->has_bound() && value->type().as_array())
                context.complete_variable_type(instance, value->type());
            if (Checked made = initialized(instance, *value); !made)
                return made.failure();
        } else if (variable.type().is_instantiation_dependent() ||
                   !(*declared == variable.type())) {
            /* [dcl.init]/7: default-initialized by its class's default
               constructor, chosen now */
            auto constructed = initialization.default_initialize(
                SyntaxElement(), variable.where(), *declared);
            if (!constructed)
                return constructed.failure();
            Optional<Expression> value = *constructed;
            if (!value && instance.is_constexpr())
                value = Expression(new (context) ValueInitialized(
                    variable.where(), *declared));
            if (value) {
                if (Checked checked = initialization.check_constexpr(
                        variable.where(), instance, *value);
                    !checked)
                    return checked.failure();
                context.initialize_variable(instance, *value);
            }
        }
    }
    ScratchFrame<Variable> made(context.scratch);
    for (Declaration d : block.members_after(before))
        if (auto variable = d.as_variable())
            made.append(*variable);
    return new (context) DeclarationNode(pattern.where(), made);
}

} // namespace cplusplus::sema2
