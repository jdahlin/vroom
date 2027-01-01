/*
 * type-substitution.cpp: [temp.inst] a pattern's types with a
 * specialization's template arguments: the compound types, the names of
 * dependent types looked up in what they are members of ([temp.res]/5), the
 * specializations a template-id names, and a function's parameters
 * ([temp.deduct]/11).  A type invalid with the arguments is none, nothing
 * reported ([temp.deduct]/8).
 */
module;

#include <utility>
#include <initializer_list>
#include <stdint.h>

module cplusplus;

import :internal;
import :rules_declaration;
import :rules_class;
import :context;
import :rules_template;
import :rules_expression;
import :rules_basic;
import :rules_initialization;

extern "C++" {

namespace cplusplus::sema
{

/* a substituted type: `t` */
static Substituted<Type> made(Type t)
{
    return Optional<Type>(t);
}

/* [temp.deduct]/8: none, the arguments make a part of the type invalid
   (nothing is reported) */
static Substituted<Type> invalid_part()
{
    return Optional<Type>();
}

/* ... for no reason that is kept */
Substituted<Type> Substitution::unexplained()
{
    return invalid({});
}

Substituted<Type> Substitution::invalid(const Invalidity &why)
{
    context.invalidity = why;
    return Optional<Type>();
}

Failed invalid_type(Context &context, Location at, const char *subclause,
                    const char *otherwise)
{
    Invalidity why = std::exchange(context.invalidity, {});
    switch (why.cause) {
    case Invalidity::Cause::Unknown:
        break;
    case Invalidity::Cause::NoMembers:
        return context.ill_formed(at, "basic.lookup.qual",
                                  "type '{}' cannot be used prior to '::' "
                                  "because it has no members",
                                  context.bound_type(why.type));
    case Invalidity::Cause::NoTypeNamed:
        if (auto c = context.bound_type(why.type).as_class();
            c && is_undefined_specialization(*c))
            return incomplete_variable_type(context, at, Type::of_class(*c));
        return context.ill_formed(at, "temp.res", "no type named '{}' in '{}'",
                                  why.name, context.bound_type(why.type));
    case Invalidity::Cause::NoMemberNamed:
        return context.ill_formed(at, "temp.res",
                                  "no member named '{}' in '{}'", why.name,
                                  context.bound_type(why.type));
    case Invalidity::Cause::PackIndex:
        return context.ill_formed(at, "ext:clang_pack_indexing",
                                  "invalid index {} for pack '{}' of size {}",
                                  why.index, why.name, why.count);
    case Invalidity::Cause::BuiltinPackIndex:
        return context.ill_formed(at, "ext:clang_builtin_templates",
                                  "a parameter pack may not be accessed at an "
                                  "out of bounds index");
    case Invalidity::Cause::NegativeLength:
        return context.ill_formed(at, "ext:clang_builtin_templates",
                                  "integer sequences must have non-negative "
                                  "sequence length");
    case Invalidity::Cause::TooManyElements:
        return context.ill_formed(
            at, "dcl.array", "array is too large ({} elements)",
            GroupedInteger{static_cast<common::Int128>(why.count)});
    case Invalidity::Cause::NotStructural:
        if (Checked allowed = TemplateRules(context).structural(
                context.bound_type(why.type), at,
                {.how = StructuralPlace::How::Substituted, .argument = at});
            !allowed)
            return allowed.failure();
        break;
    case Invalidity::Cause::UnderlyingIncomplete:
        return context.ill_formed(at, "meta.trans.other",
                                  "cannot determine underlying type of "
                                  "incomplete enumeration type '{}'",
                                  context.bound_type(why.type));
    case Invalidity::Cause::NotAtomic:
        return context.ill_formed(at, "ext:clang_atomic", why.atomic_fault,
                                  context.bound_type(why.type));
    case Invalidity::Cause::VoidParameter:
        return context.ill_formed(at, "dcl.fct",
                                  "argument may not have 'void' type");
    case Invalidity::Cause::ReferenceToVoid:
        return context.ill_formed(at, "dcl.ref",
                                  "cannot form a reference to '{}'",
                                  context.bound_type(why.type));
    }
    return context.ill_formed(at, subclause, "{}", otherwise);
}

bool is_undefined_specialization(Declaration d)
{
    auto c = d.as_class();
    return c && c->specialization() && !c->is_pattern() && !c->is_defined();
}

Failed incomplete_variable_type(Context &context, Location at, Type type)
{
    auto c = type.as_class();
    auto made = c ? c->specialization() : none_value;
    if (!made)
        return context.ill_formed(at, "basic.def",
                                  "variable has incomplete type '{}'", type);
    Failed failed = context.ill_formed(
        at, "temp.inst", "implicit instantiation of undefined template '{}'",
        type.unqualified());
    context.note(made->of().where(), "template is declared here");
    return failed;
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

uint32_t Substitution::how_asked() const
{
    uint32_t how = 0;
    for (bool flag : {drops_alias, names_class, empty_arrays, keeps_pack_counts,
                      keep_concepts, diagnoses_failures})
        how = how << 1 | uint32_t{flag};
    return how;
}

bool Substitution::keeps_types() const
{
    return !keeps_alias && !outside_of && !subobject_type && !partial &&
           invalid_at == 0;
}

Substituted<Type> Substitution::type(Type pattern)
{
    if (!pattern.is_instantiation_dependent() && instances.empty() &&
        bindings.empty() && !outside_of && !pattern.is_variably_modified())
        return made(pattern);
    /* (a complex type's part is never dependent) */
    if (pattern.form() == TypeForm::Fundamental || pattern.as_complex())
        return made(pattern);
    /* (a class or an enumeration is found as fast) */
    if (pattern.form() != TypeForm::Compound || !keeps_types() ||
        pattern.is_variably_modified())
        return type_anew(pattern);
    if (generation == 0 || generation_levels != levels_around) {
        generation = context.substituted_types.next_generation();
        generation_levels = levels_around;
    }
    Context::SubstitutedTypes::Key key{
        .generation = generation,
        .findings = context.substituted_types.current_findings(),
        .element = element,
        .how = how_asked(),
        .pattern = pattern.stored()};
    if (auto kept = context.substituted_types.find(key))
        return made(context.bound_type(*kept));
    auto substituted = type_anew(pattern);
    /* (unless what it instantiated added to this substitution; one with a
       lambda-expression ([expr.prim.lambda.closure]/1: of another type each
       time) completed a class, its closure type, and is not found again) */
    if (substituted && *substituted && generation == key.generation &&
        generation_levels == levels_around)
        context.substituted_types.keep(key, (*substituted)->stored());
    return substituted;
}

Substituted<Type> Substitution::type_anew(Type pattern)
{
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
        if (!*item)
            return invalid_part();
        if ((*item)->as_reference() || (*item)->is_void() ||
            (*item)->as_function_type() || abstract_class(**item))
            return unexplained();
        if (array->has_dependent_bound()) {
            ExpressionIndex written = array->dependent_bound();
            Optional<Expression> substituted;
            /* [ext:clang_vla]: written in a function body */
            bool in_signature = context.vla.is_refused_bound(written);
            if (in_signature || context.vla.is_dependent_bound(written)) {
                Analysed<Optional<VariableBound>> found =
                    Optional<VariableBound>();
                if (in_signature)
                    found = signature_bound(written);
                else if (auto in_body = variable_bound(written))
                    found = Optional<VariableBound>(*in_body);
                else
                    found = in_body.failure();
                if (!found)
                    return found.failure();
                if (!*found)
                    return invalid_part();
                VariableBound held = **found;
                /* ([impl.clang]: "variable length arrays cannot be formed
                   during template argument deduction") */
                if (held.run_time && context.is_trapping())
                    return unexplained();
                if (held.run_time) {
                    if (in_signature)
                        return context.not_yet(
                            point, "ext:clang_vla",
                            "a variably modified parameter of a template");
                    return made(context.variable_array_of(**item, held.to));
                }
                substituted = held.to;
            }
            Analysed<Optional<Expression>> bound = substituted;
            if (!substituted)
                bound = trapped(context.expression(written));
            if (!bound)
                return bound.failure();
            if (!*bound)
                return invalid_part();
            if ((*bound)->is_value_dependent())
                return made(context.dependent_array_of(**item, **bound));
            /* [dcl.array]/1: "a converted constant expression of type
               std::size_t" */
            Diagnostics::Trap trap(context);
            auto value = InitializationRules(context).converted_constant(
                Type::fundamental(context.size_type()), **bound, "array size");
            if (!value && value.failure().why == Failure::Diagnosed &&
                trap.sprung())
                return unexplained();
            if (!value)
                return value.failure();
            /* [dcl.array]/1: "its value shall be greater than zero" */
            if (!*value || (**value == ConstantValue{} && !empty_arrays))
                return unexplained();
            if (!context.array_fits(**item, (**value).bits()))
                return invalid({.cause = Invalidity::Cause::TooManyElements,
                                .count = (**value).low});
            return made(context.array_of(**item, (**value).low));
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
    /* (the type of a dependent expression: known with the expression) */
    if (unqualified.is_undeduced())
        return made(pattern);
    if (auto position = unqualified.as_template_parameter()) {
        Optional<TemplateArgument> found = argument(*position);
        if (!found)
            return made(pattern);
        const TemplateArgument &argument = *found;
        if (argument.kind != TemplateArgumentKind::Type)
            return unexplained();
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
            return invalid_part();
        Specialization id = context.specialization(*constraint);
        Type written = Specializations(context).written(
            id.of(), given.span(),
            static_cast<uint16_t>(id.argument_count() -
                                  id.written_argument_count()));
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
        if (!*pointee)
            return invalid_part();
        if ((*pointee)->as_reference() || of_object_function(**pointee))
            return unexplained();
        Type pointer_made = context.pointer_to(**pointee);
        if (unqualified.is_narrow_pointer() &&
            !pointer_made.is_narrow_pointer())
            return context.not_yet(point, "ext:microsoft_calling_convention",
                                   "a __ptr32 pointer to this type");
        return made(pointer_made.qualified(cv));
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
            return invalid_part();
        auto fault = atomic_value_fault(context, **value);
        if (!fault)
            return fault.failure();
        if (*fault)
            return invalid({.cause = Invalidity::Cause::NotAtomic,
                            .type = (**value).stored(),
                            .atomic_fault = **fault});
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
        if (!*of || !*member)
            return invalid_part();
        if ((!(*of)->as_class() && !(*of)->is_dependent()) ||
            (*member)->as_reference() || (*member)->is_void())
            return unexplained();
        return made(context.member_pointer_to((*of)->unqualified(), **member)
                        .qualified(cv));
    }
    if (auto reference = pattern.as_reference()) {
        auto referred = type(reference->referred());
        if (!referred)
            return referred.failure();
        if (*referred && (*referred)->is_void())
            return invalid({.cause = Invalidity::Cause::ReferenceToVoid,
                            .type = (*referred)->unqualified().stored()});
        if (!*referred)
            return invalid_part();
        if (of_object_function(**referred))
            return unexplained();
        /* [dcl.ref]/6: reference collapsing */
        return made(context.reference_to(**referred, reference->is_lvalue()));
    }
    if (auto specialization = unqualified.as_dependent_specialization()) {
        auto instance = specialization_type(*specialization);
        if (!instance)
            return instance.failure();
        if (!*instance)
            return invalid_part();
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
            return invalid_part();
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
            return invalid_part();
        if (transformation->which == TypeTransformation::AliasNamed)
            return made(context.qualified(**operand, cv));
        Diagnostics::Trap trap(context);
        auto transformed = TypeTransformationRules(context).transformed(
            point, transformation->which, **operand);
        /* (a refusal is no substitution failure) */
        bool refused = !transformed && !transformed.unsupported();
        if (refused && trap.sprung() && (*operand)->is_enumeration() &&
            transformation->which == TypeTransformation::UnderlyingType &&
            !(*operand)->is_complete())
            return invalid({.cause = Invalidity::Cause::UnderlyingIncomplete,
                            .type = (*operand)->stored()});
        if (refused && trap.sprung())
            return unexplained();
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
                return unexplained();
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
    past_pack = none_value;
    auto chosen = pack_element(named, context.expression(written.pack_index()));
    /* ([temp.deduct]/8: an index past the pack's end makes the type
       invalid) */
    if (!chosen && !chosen.unsupported() && past_pack)
        return invalid(*past_pack);
    if (!chosen && !chosen.unsupported() &&
        (trap.sprung() || (partial && mixed)))
        return unexplained();
    if (!chosen)
        return chosen.failure();
    Restore<Optional<uint32_t>> at(element, chosen->element);
    auto one = type(pattern);
    if (!one)
        return one.failure();
    if (!*one)
        return invalid_part();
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
    if (operand.kind() == ExpressionKind::Lambda)
        if (auto known = closure_of(*operand.lambda_type().closure()))
            return made(Type::of_class(*known).qualified(cv));
    /* [class.access]/4: a member typedef-name's names are used where it is
       declared, whatever class names it (that has it: not as its own class is
       instantiated) */
    Scope region = context.scope();
    if (auto alias =
            context.alias_naming(context.dependent_decltype(operand))) {
        /* (a deduction guide's class is not known yet: it has the pattern's) */
        if (outside_of && outside_of->named.is_dependent() &&
            within_outside(*alias))
            region = alias->scope();
        else if (auto own = declaration(*alias); own && !(*own == *alias))
            region = own->scope();
    }
    EnteredScope in_class(context, region);
    DecltypeOperand analysed(context);
    auto e = trapped(operand, analysed);
    if (!e)
        return e.failure();
    if (!*e)
        return invalid_part();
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
    /* (E1.E2 of a static member or enumerator, E1 evaluated first) */
    Expression entity = **e;
    if (!parenthesized && entity.kind() == ExpressionKind::Comma &&
        operand.kind() == ExpressionKind::DependentMember)
        entity = entity.right();
    Type named = decltype_of_operand(context, entity, parenthesized);
    if (named.as_reference() || named.as_function_type())
        return made(named);
    return made(context.qualified(named, cv));
}

Substituted<Type> Substitution::written_name(Type written)
{
    auto parts = written.as_dependent_name();
    Type qualifier = parts->qualifier;
    if (!qualifier.is_placeholder() && !in_object_class(qualifier)) {
        Restore<bool> of_member(names_class, true);
        auto enclosing = type(qualifier);
        if (!enclosing)
            return enclosing.failure();
        if (!*enclosing)
            return invalid_part();
        qualifier = **enclosing;
    }
    Optional<SpecializationIndex> list_index;
    if (parts->arguments) {
        ScratchFrame<TemplateArgument> given(context.scratch);
        auto valid = substituted_written_arguments(*parts->arguments, given);
        if (!valid)
            return valid.failure();
        if (!*valid)
            return invalid_part();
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
        auto found = MemberLookupRules(context).lookup(*c, name, at);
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
        QualifiedRegion::of_class(*c), parts->name, point);
    if (!found)
        return found.failure();
    Optional<Template> of;
    if (auto first = found->first())
        of = injected_template(*first);
    if (!of || of->is_concept() ||
        (of->templated() != DeclarationKind::Class &&
         of->templated() != DeclarationKind::TypeAlias))
        return Result();
    /* [temp.local]/1, [class.qual]/2: T::template A of class A itself names
       its constructor: no template but in no deduction, where clang
       takes it as an extension */
    bool constructor = found->is_injected() && names_own_class(*found, *c);
    if (constructor && context.is_trapping())
        return Result();
    if (constructor)
        context.extension_warning(
            point, "injected-class-name",
            "ISO C++ specifies that qualified reference to '{}' is a "
            "constructor name rather than a template name in this context, "
            "despite preceding 'template' keyword",
            parts->name);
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
        return invalid_part();
    auto parts = (*named)->as_dependent_name();
    Optional<Declaration> named_in = member_alias;
    if (!named_in)
        named_in = context.alias_naming(written);
    if (parts->qualifier.is_dependent()) {
        if (named_in)
            context.named_in_alias(**named, *named_in);
        return made(**named);
    }
    auto c = parts->qualifier.as_class();
    if (!c)
        return invalid({.cause = Invalidity::Cause::NoMembers,
                        .type = parts->qualifier.stored()});
    /* [temp.inst]/2: its members are needed */
    if (Checked complete = TemplateRules(context).complete(*c); !complete)
        return complete.failure();
    /* [basic.lookup.elab]/1: "ignoring any non-type names" */
    LookupFor which = LookupFor::Any;
    if (parts->keyword != ElaboratedKeyword::None)
        which = LookupFor::Type;
    /* [basic.lookup.qual]/1: before a ::, "lookup of the name preceding that ::
       considers only namespaces, types, and templates whose specializations
       are types" */
    if (names_class && !parts->arguments)
        which = LookupFor::Qualifier;
    auto found = QualifiedNameRules(context).lookup(
        QualifiedRegion::of_class(*c), parts->name, point, which);
    if (!found)
        return found.failure();
    Optional<Declaration> first = found->first();
    /* [temp.dep.type]/6: of the template itself, a dependent base may have
       it */
    if (!first && c->is_pattern() && c->dependent_base_count())
        return made(**named);
    if (!first && parts->arguments)
        return invalid({.cause = Invalidity::Cause::NoMemberNamed,
                        .type = parts->qualifier.stored(),
                        .name = parts->name});
    if (!first)
        return invalid({.cause = Invalidity::Cause::NoTypeNamed,
                        .type = parts->qualifier.stored(),
                        .name = parts->name});
    if (first->as_type_alias())
        if (Checked reached = reached_alias(first->symbol_attributes().alias());
            !reached)
            return reached.failure();
    /* [temp.deduct]/8: "Access checking is done as part of the
       substitution process.": a member the substitution's context may not
       name makes the type invalid (reported by none of this; the trap
       keeps the access rule's message out) */
    auto accessible_in = [&](Scope in) {
        EnteredScope around(context, in);
        return AccessRules(context).found_allowed(point, *found);
    };
    /* (the type is one for all that write it alike, and has the alias that
       did so first: the unit needs that one only where it decides) */
    if (named_in && context.watch() && !accessible_in(context.global_scope()))
        context.uses(*named_in);
    /* [class.access]/4: a member alias template's type names it where the
       alias template is declared, whatever class names the alias */
    if (named_in && accessible_in(named_in->scope())) {
        /* (no check of the substitution's own context) */
    } else if (diagnoses_failures && !context.is_trapping()) {
        if (Checked checked =
                AccessRules(context).accessible_found(point, *found);
            !checked)
            return checked.failure();
    } else {
        Diagnostics::Trap trap(context);
        Checked checked = AccessRules(context).accessible_found(point, *found);
        /* (a refusal is no substitution failure) */
        if (!checked && !checked.unsupported() && trap.sprung())
            return unexplained();
        if (!checked)
            return checked.failure();
    }
    if (Checked usable =
            available(context, alias_place.value_or(point), *first);
        !usable)
        return usable.failure();
    /* [dcl.type.elab]: "enum" names an enumeration, a class-key a class of
       its kind, neither a typedef-name */
    if (parts->keyword != ElaboratedKeyword::None && first->as_type_alias() &&
        !parts->arguments && !context.is_trapping()) {
        const char *keyword = "struct";
        if (parts->keyword == ElaboratedKeyword::Enum)
            keyword = "enum";
        else if (parts->keyword == ElaboratedKeyword::Union)
            keyword = "union";
        Failed failed =
            context.ill_formed(point, "dcl.type.elab",
                               "typedef '{}' cannot be referenced with the "
                               "'{}' specifier",
                               parts->name, keyword);
        context.note(first->where(), "declared here");
        return failed;
    }
    switch (parts->keyword) {
    case ElaboratedKeyword::None:
        break;
    case ElaboratedKeyword::Enum:
        if (!first->as_enumeration())
            return unexplained();
        break;
    case ElaboratedKeyword::Class:
    case ElaboratedKeyword::Union: {
        if (parts->arguments)
            break;
        auto member = first->as_class();
        if (!member || (member->key() == ClassKey::Union) !=
                           (parts->keyword == ElaboratedKeyword::Union))
            return unexplained();
        break;
    }
    }
    /* [class.qual]/2: the constructor's name ([impl.clang] a failure, or an
       extension) */
    bool of_base = subobject_type && *subobject_type == written;
    if (!names_class && !of_base && parts->keyword == ElaboratedKeyword::None &&
        found->is_injected() && names_own_class(*found, *c)) {
        if (context.is_trapping())
            return unexplained();
        const char *what = "type";
        const char *keyword = "typename";
        if (parts->arguments) {
            what = "template name";
            keyword = "template";
        }
        context.extension_warning(
            point, "injected-class-name",
            "ISO C++ specifies that qualified reference to '{}' is a "
            "constructor name rather than a {} in this context, despite "
            "preceding '{}' keyword",
            parts->name, what, keyword);
    }
    if (parts->arguments) {
        Optional<Template> of = injected_template(*first);
        if (!of || (of->templated() != DeclarationKind::Class &&
                    of->templated() != DeclarationKind::TypeAlias))
            return unexplained();
        ScratchFrame<TemplateArgument> given(context.scratch);
        for (TemplateArgument argument :
             context.specialization(*parts->arguments).arguments())
            given.append(argument);
        auto valid = TemplateRules(context).arranged(*of, given, point);
        if (!valid)
            return valid.failure();
        if (!*valid)
            return invalid_part();
        return template_type(*of, given);
    }
    if (auto member = first->as_class())
        return made(Type::of_class(*member));
    if (auto enumeration = first->as_enumeration())
        return made(Type::of_enumeration(*enumeration));
    if (auto aliased = first->as_type_alias())
        return made(*aliased);
    return unexplained();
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
    /* (a member alias template kept as written in a deduction guide of its
       class, whose parameters are the guide's) */
    bool of_guide = outside_of && outside_of->named.is_dependent() &&
                    of.templated() == DeclarationKind::TypeAlias &&
                    within_outside(from);
    if (!of.parameter_position() && !of_guide)
        of = *declaration(from)->as_template();
    /* [temp.arg.template]: a template template-parameter's argument */
    Optional<Template> named;
    if (auto position = of.parameter_position()) {
        auto found = argument(*position);
        /* (T::template X, dependent still: T::template X<...>) */
        if (found && found->kind == TemplateArgumentKind::DependentTemplate) {
            ScratchFrame<TemplateArgument> given(context.scratch);
            auto valid = substituted_complete_arguments(written, given, 0, of);
            if (!valid)
                return valid.failure();
            if (!*valid)
                return invalid_part();
            auto parts = context.bound_type(found->type).as_dependent_name();
            Type listed = Specializations(context).written(of, given.span());
            return made(context.dependent_name_type(
                parts->qualifier, parts->name,
                listed.as_dependent_specialization()));
        }
        if (found && found->kind != TemplateArgumentKind::Template)
            return unexplained();
        if (found && of.constraint()) {
            ScratchFrame<TemplateArgument> own(context.scratch);
            auto valid = substituted_matched_prefix(written, own);
            if (valid && *valid)
                valid = TemplateRules(context).arranged(of, own, point);
            if (!valid)
                return valid.failure();
            if (!*valid)
                return invalid_part();
            Diagnostics::Trap trap(context);
            auto held = held_in_trap(
                trap, TemplateRules(context).parameter_constraints_hold(of, own,
                                                                        point));
            if (!held)
                return held.failure();
            if (!*held)
                return invalid_part();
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
        return invalid_part();
    auto substituted = template_type(of, given);
    auto left_out = context.specialization(written).left_out();
    if (left_out && !named && substituted && *substituted &&
        of.templated() == DeclarationKind::Class)
        Specializations(context).left_out(**substituted, *left_out);
    return substituted;
}

Optional<Specialization> Substitution::guided_class(Template of) const
{
    auto owner = of.scope().owner();
    if (!owner || !owner->as_class() || !owner->as_class()->is_pattern())
        return none_value;
    auto class_template = owner->as_class()->class_template();
    if (!class_template || class_template->depth() != depth ||
        !arguments.size())
        return none_value;
    OwnedArray<TemplateArgument> given;
    for (uint32_t i = 0; i < arguments.size(); i++)
        given.append(arguments[i]);
    return context.elements(
        Specializations(context).pack({given.data(), given.size()}));
}

Substituted<Type>
Substitution::template_type(Template of, ScratchFrame<TemplateArgument> &given)
{
    if (of.parameter_position())
        return made(Specializations(context).written(of, given.span()));
    if (auto builtin = context.builtin_template_of(of)) {
        Diagnostics::Trap trap(context);
        context.invalidity = {};
        auto applied = TemplateRules(context).builtin_template_type(
            *builtin, of, given, point);
        if (!applied && applied.failure().why == Failure::Diagnosed &&
            trap.sprung()) {
            trap.answered();
            return Optional<Type>();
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
                return invalid_part();
        }
        AliasAlignment named;
        auto aliased = TemplateRules(context).aliased_type(
            of, given.span(), point, named, guided_class(of));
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
    /* [temp.names]/7, [temp.deduct]/8: a class template whose constraints
       the arguments do not satisfy names no type */
    if (!diagnoses_failures) {
        auto holds = TemplateRules(context).satisfies_constraints(
            of, given.span(), point);
        if (!holds)
            return holds.failure();
        if (!*holds)
            return invalid_part();
    }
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
            mixed = false;
            auto valid = expand_parameter(parameter.type, types);
            if (!valid && !mixed)
                return valid.failure();
            /* (an expansion of a pack of the class and one of its member
               template: kept as written, both substituted with the
               template's arguments) */
            if (mixed && !(valid && *valid)) {
                mixed = false;
                parameter_types.append(parameter.type);
                of_this = 1;
            } else if (!*valid) {
                return Optional<FunctionParameters>();
            } else {
                for (Type type : types) {
                    parameter_types.append(type);
                    of_this++;
                }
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
        return unexplained();
    ScratchFrame<Type> parameters(context.scratch);
    Restore<bool> of_this(array_adjusted, false);
    for (Type parameter : pattern.parameter_types()) {
        auto valid = expand_parameter(parameter, parameters);
        if (!valid)
            return valid.failure();
        if (!*valid)
            return invalid_part();
    }
    FunctionQualifiers qualifiers = pattern.qualifiers();
    Optional<Expression> condition;
    if (qualifiers.dependent_noexcept) {
        auto value =
            expression(context.expression(pattern.dependent_exception()));
        if (!value)
            return value.failure();
        /* [temp.deduct]/8: a condition that is no constant makes the type
           invalid */
        Analysed<ExceptionSpecification> known = Failed{Failure::Diagnosed};
        if (diagnoses_failures && !context.is_trapping()) {
            known = ExpressionRules(context).exception_specification(
                point, *value, "noexcept specifier argument");
        } else {
            Diagnostics::Trap trap(context);
            known = ExpressionRules(context).exception_specification(
                point, *value, "noexcept specifier argument");
            if (!known && !known.unsupported() && trap.sprung())
                return unexplained();
        }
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
    context.written_as(pattern, *built.as_function_type());
    if (array_adjusted)
        context.parameters_written_apart(*built.as_function_type());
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
        return unexplained();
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
        return invalid_part();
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
        return unexplained();
    if (!size)
        return made(context.vector_of(of, pattern.lanes(), pattern.kind())
                        .qualified(cv));
    Diagnostics::Trap trap(context);
    auto lanes = vector_lanes(context, point, of, *size, extended);
    /* (a refusal is no substitution failure) */
    if (!lanes && !lanes.unsupported() && trap.sprung())
        return unexplained();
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
        return unexplained();
    /* [dcl.fct]/5: an argument's array or function type, adjusted */
    array_adjusted = array_adjusted || (*substituted)->as_array();
    return made(context.adjusted_parameter(**substituted));
}

} // namespace cplusplus::sema

} // extern "C++"
