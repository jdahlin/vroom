/*
 * builtin-templates.cpp: [ext:clang_builtin_templates] the templates the
 * implementation declares.  Each is a hidden alias template of no
 * parameters: its arguments are read by their written forms, a
 * template-id with a dependent one is kept as written, and substituting
 * into that applies the builtin.
 */
module;

#include <array>
#include <stdint.h>

module cplusplus;

import :internal;
import :context;
import :rules_declaration;
import :rules_expression;
import :rules_initialization;
import :rules_template;

extern "C++" {

namespace cplusplus::sema2
{

/* the arguments give no type because of `cause`: the error, kept for the
   substitution that answers for a trapped one */
static Failed inapplicable(Context &context, Location at,
                           Invalidity::Cause cause)
{
    context.invalidity = Invalidity{.cause = cause};
    Failed failed = invalid_type(context, at, "ext:clang_builtin_templates",
                                 "invalid template arguments");
    if (context.is_trapping())
        context.invalidity = Invalidity{.cause = cause};
    return failed;
}

Analysed<Type>
TemplateRules::builtin_template_type(BuiltinTemplate which, Template of,
                                     ScratchFrame<TemplateArgument> &given,
                                     Location at)
{
    /* (the index's parameter is no pack) */
    if (which == BuiltinTemplate::TypePackElement && !given.empty() &&
        given[0].expansion)
        return context.ill_formed(at, "temp.arg",
                                  "pack expansion used as argument for "
                                  "non-pack parameter of builtin template");
    /* (its index, known before the types, is a std::size_t) */
    if (which == BuiltinTemplate::TypePackElement && !given.empty() &&
        !context.awaits_instantiation(given[0]) &&
        !context.is_dependent(given[0])) {
        Type size = Type::fundamental(context.size_type());
        auto index = builtin_count(size, given[0], at);
        if (!index)
            return index.failure();
        given.set(0, context.value_argument(size.unqualified(),
                                            ConstantValue::of(*index)));
    }
    /* (a pack, kept as written until the expansion that names it) */
    bool dependent = which == BuiltinTemplate::DedupPack;
    for (TemplateArgument argument : given) {
        if (argument.expansion)
            dependent = true;
        else if (argument.kind == TemplateArgumentKind::Expression)
            dependent = dependent || context.awaits_instantiation(argument);
        else
            dependent = dependent || context.is_dependent(argument);
    }
    if (dependent)
        return Specializations(context).written(of, given.span());

    /* __type_pack_element<N, T...>: the N-th of the types */
    if (which == BuiltinTemplate::TypePackElement) {
        if (given.empty())
            return context.ill_formed(at, "temp.arg",
                                      "too few template arguments");
        auto index =
            builtin_count(Type::fundamental(context.size_type()), given[0], at);
        if (!index)
            return index.failure();
        if (*index >= given.size() - 1)
            return inapplicable(context, at,
                                Invalidity::Cause::BuiltinPackIndex);
        TemplateArgument element = given[static_cast<uint32_t>(*index) + 1];
        if (element.kind != TemplateArgumentKind::Type)
            return context.ill_formed(at, "temp.arg.type",
                                      "template argument for template type "
                                      "parameter must be a type");
        return context.bound_type(element.type);
    }

    if (which == BuiltinTemplate::CommonType)
        return builtin_common_type(given, at);

    /* __make_integer_seq<B, T, N>: B<T, 0, 1, ..., N - 1> */
    if (given.size() != 3 || given[0].kind != TemplateArgumentKind::Template ||
        given[1].kind != TemplateArgumentKind::Type)
        return context.ill_formed(at, "temp.arg",
                                  "__make_integer_seq takes a template, a "
                                  "type and a length");
    Template sequence = context.named_template(given[0]);
    Type element = context.bound_type(given[1].type);
    if (!element.is_integral() && !element.is_enumeration())
        return context.ill_formed(at, "temp.arg.nontype",
                                  "the elements of an integer sequence are "
                                  "of an integral type");
    auto count = builtin_count(element, given[2], at);
    if (!count)
        return count.failure();
    if (static_cast<int64_t>(*count) < 0)
        return inapplicable(context, at, Invalidity::Cause::NegativeLength);
    /* (clang's limit of an expansion) */
    if (*count > 1u << 20)
        return context.not_yet(at, "temp.names",
                               "an integer sequence of this length");
    ScratchFrame<TemplateArgument> made(context.scratch);
    made.append(TemplateArgument::of_type(element));
    for (uint64_t i = 0; i < *count; i++)
        made.append(context.value_argument(element.unqualified(),
                                           ConstantValue::of(i)));
    auto valid = arranged(sequence, made, at);
    if (!valid)
        return valid.failure();
    if (!*valid)
        return context.ill_formed(at, "temp.arg",
                                  "too many template arguments for class "
                                  "template '{}'",
                                  sequence.name());
    if (sequence.templated() == DeclarationKind::TypeAlias) {
        auto aliased = aliased_type(sequence, made.span(), at);
        if (!aliased)
            return aliased.failure();
        if (!*aliased)
            return context.ill_formed(at, "temp.alias",
                                      "an integer sequence its template does "
                                      "not take");
        return **aliased;
    }
    if (sequence.parameter_position() || is_dependent(sequence, made))
        return dependent_class(sequence, made.span());
    auto specialized = class_specialization(sequence, made.span(), at);
    if (!specialized)
        return specialized.failure();
    return Type::of_class(*specialized);
}

/* __builtin_dedup_pack<T...>...: the types of T, each once, in the order
   first written, added to `out` (false: they are not all known yet) */
bool TemplateRules::dedup_elements(SpecializationIndex written,
                                   OwnedArray<TemplateArgument> &out) const
{
    Specialization of = context.specialization(written);
    for (uint32_t i = 0; i < of.argument_count(); i++) {
        TemplateArgument argument = of.argument(i);
        if (argument.expansion || context.is_dependent(argument))
            return false;
    }
    for (uint32_t i = 0; i < of.argument_count(); i++) {
        TemplateArgument argument = of.argument(i);
        bool seen = false;
        for (const TemplateArgument &one : out)
            seen = seen || one == argument;
        if (!seen)
            out.append(argument);
    }
    return true;
}

/* `of`<arguments> (none: invalid with them) */
Analysed<Optional<Type>>
TemplateRules::applied_template(Template of, CheckedSpan<const Type> types,
                                Location at)
{
    ScratchFrame<TemplateArgument> made(context.scratch);
    for (Type type : types)
        made.append(TemplateArgument::of_type(type));
    Diagnostics::Trap trap(context);
    auto failed = [&](Failed failure) -> Analysed<Optional<Type>> {
        if (failure.why != Failure::Diagnosed)
            return failure;
        trap.answered();
        return Optional<Type>(none_value);
    };
    auto valid = arranged(of, made, at);
    if (!valid)
        return failed(valid.failure());
    if (!*valid)
        return Optional<Type>(none_value);
    if (of.templated() == DeclarationKind::TypeAlias) {
        auto aliased = aliased_type(of, made.span(), at);
        if (!aliased)
            return failed(aliased.failure());
        return Optional<Type>(*aliased);
    }
    auto specialized = class_specialization(of, made.span(), at);
    if (!specialized)
        return failed(specialized.failure());
    return Optional<Type>(Type::of_class(*specialized));
}

/* [meta.trans.other]/3.3: the common type of two types, `common` the
   template that finds the users' specializations (none: they have none) */
Analysed<Optional<Type>>
TemplateRules::common_type_pair(Template common, Type a, Type b, Location at)
{
    TypeTransformationRules transformation(context);
    auto decayed = [&](Type type) {
        return transformation.transformed(at, TypeTransformation::Decay, type);
    };
    /* 3.3.1: "If is_same_v<T1, D1> is false or is_same_v<T2, D2> is
       false, let C denote the same type, if any, as common_type_t<D1, D2>" */
    auto first = decayed(a);
    if (!first)
        return first.failure();
    auto second = decayed(b);
    if (!second)
        return second.failure();
    if (*first != a || *second != b) {
        std::array<Type, 2> two{*first, *second};
        return applied_template(common, {two.data(), two.size()}, at);
    }
    /* 3.3.3, and 3.3.4 of C++20: the conditional operator's type of the
       two, else of const lvalues of them */
    ExpressionRules expressions(context);
    auto made = expressions.common_conditional(at, *first, *second);
    if (made && !*made) {
        Type one = context.reference_to(
            context.qualified(*first, {.const_ = true}), true);
        Type other = context.reference_to(
            context.qualified(*second, {.const_ = true}), true);
        made = expressions.common_conditional(at, one, other);
    }
    if (!made)
        return made.failure();
    if (!*made)
        return Optional<Type>(none_value);
    auto result = decayed(**made);
    if (!result)
        return result.failure();
    return Optional<Type>(*result);
}

/* __builtin_common_type<Template, TypeIdentity, Empty, T...>:
   TypeIdentity<C> when the types T have the common type C of
   [meta.trans.other]/3, else Empty */
Analysed<Type>
TemplateRules::builtin_common_type(ScratchFrame<TemplateArgument> &given,
                                   Location at)
{
    if (given.size() < 3 || given[0].kind != TemplateArgumentKind::Template ||
        given[1].kind != TemplateArgumentKind::Template ||
        given[2].kind != TemplateArgumentKind::Type)
        return context.ill_formed(at, "temp.arg",
                                  "__builtin_common_type takes two templates "
                                  "and types");
    Template common = context.named_template(given[0]);
    Template identity = context.named_template(given[1]);
    Type empty = context.bound_type(given[2].type);
    /* (copied: applying a template takes scratch frames of its own) */
    OwnedArray<Type> types;
    for (uint32_t i = 3; i < given.size(); i++) {
        if (given[i].kind != TemplateArgumentKind::Type)
            return context.ill_formed(at, "temp.arg.type",
                                      "template argument for template type "
                                      "parameter must be a type");
        types.append(context.bound_type(given[i].type));
    }
    /* 3.1: none of no type; 3.2: one type's is common_type_t<T, T>; 3.4:
       of more than two, common_type_t<common_type_t<T1, T2>, R...> */
    Optional<Type> result;
    if (types.size() == 1) {
        std::array<Type, 2> two{types[0], types[0]};
        auto made = applied_template(common, {two.data(), two.size()}, at);
        if (!made)
            return made.failure();
        result = *made;
    } else if (types.size() == 2) {
        auto made = common_type_pair(common, types[0], types[1], at);
        if (!made)
            return made.failure();
        result = *made;
    } else if (types.size() > 2) {
        result = types[0];
        for (uint32_t i = 1; result && i < types.size(); i++) {
            std::array<Type, 2> two{*result, types[i]};
            auto made = applied_template(common, {two.data(), two.size()}, at);
            if (!made)
                return made.failure();
            result = *made;
        }
    }
    if (!result)
        return empty;
    std::array<Type, 1> one{*result};
    auto made = applied_template(identity, {one.data(), one.size()}, at);
    if (!made)
        return made.failure();
    if (!*made)
        return context.ill_formed(at, "temp.arg",
                                  "__builtin_common_type's second template "
                                  "does not take the common type");
    return **made;
}

/* a constant argument of a builtin template, converted to `type`: not
   negative */
Analysed<uint64_t>
TemplateRules::builtin_count(Type type, TemplateArgument argument, Location at)
{
    if (argument.kind == TemplateArgumentKind::Expression) {
        auto made = non_type_argument(
            type, context.expression(*argument.dependent), at);
        if (!made)
            return made.failure();
        argument = *made;
    }
    if (argument.kind != TemplateArgumentKind::Value)
        return context.ill_formed(at, "temp.arg.nontype",
                                  "template argument for non-type template "
                                  "parameter must be an expression");
    uint64_t value = context.value_of(argument).low;
    return value;
}

} // namespace cplusplus::sema2

} // extern "C++"
