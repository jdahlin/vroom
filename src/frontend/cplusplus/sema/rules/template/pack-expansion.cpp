/*
 * pack-expansion.cpp: [temp.variadic] pack expansions instantiated, and
 * the operations on packs: [expr.prim.fold] fold-expressions, [expr.sizeof]
 * sizeof....
 *
 * An expansion's pattern is substituted once for each element of the
 * packs it names, each pack standing for the element the substitution is
 * at (Substitution::element).  An expansion of packs the substitution
 * leaves (an enclosing or a member template's) stays an expansion; so does
 * an element that is itself one (the packs of a template-id written in
 * another template).
 */
module;

#include <array>
#include <stdint.h>
#include <stdio.h>

module cplusplus;

import :internal;
import :rules_expression;
import :rules_template;
import :rules_initialization;
import :context;

extern "C++" {

namespace cplusplus::sema
{

Optional<const Substitution::PackBinding &>
Substitution::variables_of(Declaration pack) const
{
    for (uint32_t i = packs.size(); i > 0; i--)
        if (packs[i - 1].from == pack)
            return packs[i - 1];
    return none_value;
}

/* [temp.variadic]/7: "The instantiation of a pack expansion that is not a
   sizeof... expression, a fold-expression ... produces a list E1, E2, ...,
   EN, where N is the number of elements in the pack expansion
   parameters"; /5: "All of the packs expanded by a pack expansion shall
   have the same number of arguments specified" */
Analysed<Substitution::Expansion>
Substitution::expansion(const UnexpandedPacks &named)
{
    Optional<uint32_t> count;
    bool kept = false;
    /* each pack with arguments has one, itself an expansion */
    bool renamed = true;
    for (const UnexpandedPack &pack : named) {
        uint32_t mine = 0;
        if (pack.variable) {
            if (Checked bound = bind_declared_parameters(*pack.variable);
                !bound)
                return bound.failure();
            auto variables = variables_of(*pack.variable);
            /* (a member template's own, declared again, is a pack still) */
            if (!variables || (variables->count == 1 &&
                               names_pack(pack_variables[variables->first]))) {
                kept = true;
                continue;
            }
            mine = variables->count;
            renamed = renamed && mine == 1 &&
                      names_pack(pack_variables[variables->first]);
        } else {
            auto argument = whole(*pack.parameter);
            if (!argument) {
                kept = true;
                continue;
            }
            if (argument->kind != TemplateArgumentKind::Pack)
                return Expansion{.state = Expansion::State::Invalid};
            Specialization elements = context.elements(*argument);
            mine = elements.argument_count();
            renamed = renamed && mine == 1 && elements.argument(0).expansion;
        }
        if (count && *count != mine) {
            bool expands = false;
            for (uint32_t i = 0; i < mine || i < *count; i++)
                expands = expands || element_expands(named, i);
            if (expands)
                return context.not_yet(point, "temp.variadic",
                                       "an expansion of packs of unknown "
                                       "lengths");
            return Expansion{.state = Expansion::State::Invalid};
        }
        count = mine;
    }
    if (!count)
        return Expansion{.state = Expansion::State::Kept};
    if (kept && partial) {
        mixed = true;
        return Expansion{.state = Expansion::State::Invalid};
    }
    /* [temp.variadic]/5: with the others' packs renamed (an alias
       template's, given the pack of a template-id written in a template),
       the one element is an expansion of them all */
    if (kept && !renamed)
        return context.not_yet(point, "temp.variadic",
                               "an expansion of packs of a template and of "
                               "a member template of it");
    return Expansion{.state = Expansion::State::Made, .count = *count};
}

/* whether element `i` of one of the packs is an expansion */
bool Substitution::element_expands(const UnexpandedPacks &named,
                                   uint32_t i) const
{
    bool expands = false;
    for (const UnexpandedPack &pack : named) {
        if (pack.variable) {
            auto variables = variables_of(*pack.variable);
            if (variables && i < variables->count)
                expands =
                    expands || names_pack(pack_variables[variables->first + i]);
            continue;
        }
        auto argument = whole(*pack.parameter);
        if (!argument || argument->kind != TemplateArgumentKind::Pack)
            continue;
        Specialization elements = context.elements(*argument);
        if (i < elements.argument_count())
            expands = expands || elements.argument(i).expansion;
    }
    return expands;
}

/* the template-argument expansion `written`, its elements added to `made`
   (false: invalid) */
Analysed<bool> Substitution::expand(TemplateArgument written,
                                    ScratchFrame<TemplateArgument> &made,
                                    ArgumentMatching matching)
{
    TemplateArgument pattern = written;
    pattern.expansion = false;
    /* [ext:clang_builtin_templates]: a dedup pack expands to its types
       once its own arguments are known */
    if (pattern.kind == TemplateArgumentKind::Type)
        if (auto dedup =
                context.dedup_pack_of(context.bound_type(pattern.type))) {
            auto substituted = substituted_argument(pattern, matching);
            if (!substituted)
                return substituted.failure();
            if (!*substituted)
                return false;
            Type again = context.bound_type((*substituted)->type);
            OwnedArray<TemplateArgument> elements;
            auto kept = context.dedup_pack_of(again);
            if (kept &&
                TemplateRules(context).dedup_elements(*kept, elements)) {
                for (const TemplateArgument &one : elements)
                    made.append(one);
                return true;
            }
            TemplateArgument still = **substituted;
            still.expansion = true;
            made.append(still);
            return true;
        }
    UnexpandedPacks named;
    unexpanded_packs(context, pattern, named);
    auto expanding = expansion(named);
    if (!expanding)
        return expanding.failure();
    if (expanding->state == Expansion::State::Invalid)
        return false;
    bool kept = expanding->state == Expansion::State::Kept;
    uint32_t count = expanding->count;
    if (kept)
        count = 1;
    for (uint32_t i = 0; i < count; i++) {
        Optional<uint32_t> here = i;
        if (kept)
            here = none_value;
        Restore<Optional<uint32_t>> at(element, here);
        auto one = substituted_argument(pattern, matching);
        if (!one)
            return one.failure();
        if (!*one)
            return false;
        TemplateArgument argument = **one;
        argument.expansion = kept || element_expands(named, i);
        made.append(argument);
    }
    return true;
}

Substituted<Type> Substitution::substituted_type(Type pattern, bool parameter)
{
    if (parameter)
        return parameter_type(pattern);
    return type(pattern);
}

/* [dcl.fct]/21: a function parameter's type `written`, a pack's one for
   each element, adjusted (false: invalid) */
Analysed<bool> Substitution::expand_parameter(Type written,
                                              ScratchFrame<Type> &made,
                                              bool adjusted)
{
    auto pattern = written.as_pack_expansion();
    if (!pattern) {
        auto one = substituted_type(written, adjusted);
        if (!one)
            return one.failure();
        if (!*one)
            return false;
        made.append(**one);
        return true;
    }
    UnexpandedPacks named;
    unexpanded_packs(context, *pattern, named);
    auto expanding = expansion(named);
    if (!expanding)
        return expanding.failure();
    if (expanding->state == Expansion::State::Invalid)
        return false;
    bool kept = expanding->state == Expansion::State::Kept;
    uint32_t count = expanding->count;
    if (kept)
        count = 1;
    for (uint32_t i = 0; i < count; i++) {
        Optional<uint32_t> here = i;
        if (kept)
            here = none_value;
        Restore<Optional<uint32_t>> at(element, here);
        auto one = substituted_type(*pattern, adjusted);
        if (!one)
            return one.failure();
        if (!*one)
            return false;
        if (kept || element_expands(named, i))
            made.append(context.pack_expansion(**one));
        else
            made.append(**one);
    }
    return true;
}

/* an expansion in a list of expressions, `written` its node */
Checked Substitution::parameter_counts(ParameterList pattern, uint32_t total,
                                       OwnedArray<uint32_t> &counts)
{
    uint32_t packs_written = 0;
    for (Parameter parameter : pattern)
        packs_written += static_cast<uint32_t>(
            parameter.type.as_pack_expansion().has_value());
    for (Parameter parameter : pattern) {
        if (!parameter.type.as_pack_expansion()) {
            counts.append(1);
            continue;
        }
        if (packs_written == 1) {
            counts.append(total - (pattern.size() - 1));
            continue;
        }
        ScratchFrame<Type> made(context.scratch);
        auto valid = expand_parameter(parameter.type, made);
        if (!valid)
            return valid.failure();
        counts.append(made.size());
    }
    return done;
}

Checked Substitution::bind_declared_parameters(Declaration named)
{
    auto variable = named.as_variable();
    if (!variable || named.scope().kind() != ScopeKind::FunctionParameters ||
        renamed(named) || variables_of(named))
        return done;
    /* ([temp.dep.type]/1: of the current instantiation's type as well) */
    if (!variable->type().is_dependent() &&
        !ExpressionRules::associates_current_instantiation(variable->type()))
        return done;
    Restore<Optional<uint32_t>> outside(element, none_value);
    EnteredScope in(context, context.parameter_region());
    /* (CWG2770: the types of the others may be invalid with arguments the
       constraint does not accept) */
    for (Declaration parameter : named.scope()) {
        auto written = parameter.as_variable();
        if (!written || !(parameter == named))
            continue;
        ScratchFrame<Type> types(context.scratch);
        auto valid = expand_parameter(written->type(), types);
        if (!valid)
            return valid.failure();
        if (!*valid)
            return invalid_type(context, point, "temp.deduct",
                                "a parameter's type invalid with the "
                                "template's arguments");
        bool pack = written->type().as_pack_expansion().has_value();
        if (pack)
            rename_pack(parameter);
        for (Type type : types) {
            Variable made = context.declare_variable(
                parameter.where(), parameter.name(), type,
                {.duration = StorageDuration::Automatic,
                 .constexpr_ = false,
                 .internal = false,
                 .defined = true});
            if (pack)
                pack_element(made);
            else {
                rename(parameter, made);
                context.instantiated_from(made, parameter);
            }
        }
    }
    return done;
}

Analysed<Optional<uint32_t>> Substitution::elements_of(Expression pattern)
{
    UnexpandedPacks named;
    unexpanded_packs(context, pattern, named);
    auto expanding = expansion(named);
    if (!expanding)
        return expanding.failure();
    if (expanding->state == Expansion::State::Invalid)
        return context.ill_formed(pattern.where(), "temp.variadic",
                                  "pack expansion contains parameter packs "
                                  "that have different lengths");
    if (expanding->state == Expansion::State::Kept)
        return Optional<uint32_t>();
    for (uint32_t i = 0; i < expanding->count; i++)
        if (element_expands(named, i))
            return context.not_yet(point, "expr.prim.lambda.capture",
                                   "a captured pack that is expanded in "
                                   "part");
    return Optional<uint32_t>(expanding->count);
}

Analysed<Expression> Substitution::element_of(Expression pattern, uint32_t i)
{
    Restore<Optional<uint32_t>> at(element, i);
    return expression(pattern);
}

Checked Substitution::expand(Expression written, ScratchFrame<Expression> &made)
{
    Expression pattern = written.operand(0);
    UnexpandedPacks named;
    unexpanded_packs(context, pattern, named);
    auto expanding = expansion(named);
    if (!expanding)
        return expanding.failure();
    if (expanding->state == Expansion::State::Invalid)
        return context.ill_formed(written.where(), "temp.variadic",
                                  "pack expansion contains parameter packs "
                                  "that have different lengths");
    bool kept = expanding->state == Expansion::State::Kept;
    uint32_t count = expanding->count;
    if (kept)
        count = 1;
    for (uint32_t i = 0; i < count; i++) {
        Optional<uint32_t> here = i;
        if (kept)
            here = none_value;
        Restore<Optional<uint32_t>> at(element, here);
        auto one = expression(pattern);
        if (!one)
            return one.failure();
        if (!kept && !element_expands(named, i)) {
            made.append(*one);
            continue;
        }
        const std::array<Expression, 1> operand{*one};
        made.append(ExpressionRules(context).made_dependent(
            written.where(), DependentForm::Expansion, 0, {operand.data(), 1},
            none_value));
    }
    return done;
}

/* [ext:clang_pack_indexing]: the index substituted, and the element it names
   when the packs and it are both known */
Analysed<Substitution::PackElement>
Substitution::pack_element(const UnexpandedPacks &named, Expression written)
{
    auto index = expression(written);
    if (!index)
        return index.failure();
    auto expanding = expansion(named);
    if (!expanding)
        return expanding.failure();
    if (expanding->state == Expansion::State::Invalid)
        return context.ill_formed(point, "temp.variadic",
                                  "pack expansion contains parameter packs "
                                  "that have different lengths");
    bool known = expanding->state == Expansion::State::Made;
    PackElement chosen{.index = *index};
    if (index->is_value_dependent()) {
        /* (the member template's arguments give the index: kept as written
           until then) */
        if (known && partial) {
            mixed = true;
            return Failed{Failure::Diagnosed};
        }
        if (known)
            return context.not_yet(point, "ext:clang_pack_indexing",
                                   "a pack index that depends on a parameter "
                                   "of a member template, into a pack of its "
                                   "class");
        return chosen;
    }
    InitializationRules initialization(context);
    auto constant = initialization.converted_constant(
        Type::fundamental(context.size_type()), *index, "pack index");
    if (!constant)
        return constant.failure();
    if (!*constant)
        return context.ill_formed(point, "expr.const",
                                  "pack index is not a constant expression");
    if (!known)
        return chosen;
    uint64_t at = (**constant).low;
    if (at >= expanding->count) {
        past_pack =
            Invalidity{.cause = Invalidity::Cause::PackIndex,
                       .name = context.indexed_pack_name(written.where()),
                       .count = expanding->count,
                       .index = at};
        context.invalidity = *past_pack;
        return invalid_type(context, point, "ext:clang_pack_indexing", "");
    }
    chosen.element = static_cast<uint32_t>(at);
    if (element_expands(named, *chosen.element))
        return context.not_yet(point, "ext:clang_pack_indexing",
                               "a pack index of an element that is itself an "
                               "expansion");
    return chosen;
}

Analysed<Expression> Substitution::pack_indexed(Expression pattern)
{
    Expression pack = pattern.operand(0);
    UnexpandedPacks named;
    unexpanded_packs(context, pack, named);
    auto chosen = pack_element(named, pattern.operand(1));
    if (!chosen)
        return chosen.failure();
    Restore<Optional<uint32_t>> at(element, chosen->element);
    auto one = expression(pack);
    if (!one)
        return one.failure();
    if (!chosen->element) {
        const std::array operands = {*one, chosen->index};
        return context.rebuilt(pattern, {operands.data(), operands.size()},
                               pattern.type(), none_value);
    }
    /* ([dcl.type.decltype]/1: (p...[N]) is parenthesized as p's element
       is) */
    if (pattern.parentheses() != 0 && one->parentheses() == 0)
        context.parenthesized(*one);
    return *one;
}

/* [expr.prim.fold]: one operation of a fold's expansion */
Analysed<Expression> Substitution::folded(Expression pattern,
                                          FoldOperator operation,
                                          Expression left, Expression right)
{
    Location at = pattern.where();
    ExpressionRules expressions(context);
    expressions.template_wrote = pattern.operator_lookup_point();
    if (left.is_type_dependent() || right.is_type_dependent()) {
        const std::array<Expression, 2> operands{left, right};
        return expressions.made_dependent(at, operation.form, operation.op,
                                          {operands.data(), 2}, none_value);
    }
    if (operation.form == DependentForm::Logical)
        return expressions.logical_values(at, operation.op != 0, left, right);
    if (operation.form == DependentForm::Comma)
        return expressions.comma_values(at, left, right);
    if (operation.form == DependentForm::MemberPointer)
        return expressions.member_pointer_values(at, operation.op != 0, left,
                                                 right);
    if (operation.form == DependentForm::Assignment) {
        Optional<BinaryOperator> compound;
        if (operation.op != 0)
            compound = static_cast<BinaryOperator>(operation.op - 1);
        return expressions.assignment_values(at, compound, left, right);
    }
    return expressions.binary_values(
        at, static_cast<BinaryOperator>(operation.op), left, right);
}

/* [impl.clang] (an error by default): a comparison of a comparison's
   result, or of what may be one ("a fold of two elements too") */
static void warn_comparison_fold(Context &context, FoldOperator operation,
                                 Expression made)
{
    if (operation.form != DependentForm::Binary ||
        made.kind() != ExpressionKind::Binary)
        return;
    auto op = static_cast<BinaryOperator>(operation.op);
    if (op < BinaryOperator::Less || op > BinaryOperator::NotEqual)
        return;
    constexpr std::array<const char *, 6> spellings{
        "<", ">", "<=", ">=", "==", "!="};
    const char *spelling =
        spellings[operation.op - static_cast<uint8_t>(BinaryOperator::Less)];
    context.ill_formed(made.where(), "temp.variadic",
                       "comparison in fold expression would evaluate to '(X "
                       "{} Y) {} Z' which does not behave the same as a "
                       "mathematical expression",
                       spelling, spelling);
}

/* [temp.variadic]/9: "The instantiation of a fold-expression produces:
   ((E1 op E2) op ...) op EN for a unary left fold, E1 op (... op (EN-1 op
   EN)) for a unary right fold, (((E op E1) op E2) op ...) op EN for a
   binary left fold, and E1 op (... op (EN-1 op (EN op E))) for a binary
   right fold" */
Analysed<Expression> Substitution::fold(Expression pattern)
{
    Location at = pattern.where();
    FoldOperator operation =
        FoldOperator::unpacked(pattern.dependent_operator());
    Expression repeated = pattern.operand(0);
    Optional<Expression> init;
    if (pattern.operand_count() > 1) {
        auto other = expression(pattern.operand(1));
        if (!other)
            return other.failure();
        init = *other;
    }
    UnexpandedPacks named;
    unexpanded_packs(context, repeated, named);
    auto expanding = expansion(named);
    if (!expanding)
        return expanding.failure();
    if (expanding->state == Expansion::State::Invalid)
        return context.ill_formed(at, "temp.variadic",
                                  "pack expansion contains parameter packs "
                                  "that have different lengths");
    bool kept = expanding->state == Expansion::State::Kept;
    bool expands = false;
    for (uint32_t i = 0; i < expanding->count; i++)
        expands = expands || element_expands(named, i);
    if (kept || (expands && expanding->count == 1)) {
        Optional<uint32_t> here = 0;
        if (kept)
            here = none_value;
        Restore<Optional<uint32_t>> at_element(element, here);
        auto one = expression(repeated);
        if (!one)
            return one.failure();
        ScratchFrame<Expression> operands(context.scratch);
        operands.append(*one);
        if (init)
            operands.append(*init);
        return context.rebuilt(pattern, operands.span(), pattern.type(),
                               none_value);
    }
    /* (elements that are expansions still, beside others: each a binary fold
       whose E is what was made before it, which an empty one is; the first of
       a unary fold would have none) */
    uint32_t first = 0;
    if (!operation.left && expanding->count)
        first = expanding->count - 1;
    if (expands && !init && element_expands(named, first))
        return context.not_yet(at, "temp.variadic",
                               "a unary fold of a pack partly expanded, its "
                               "first operand an expansion");
    auto combined = [&](Expression value, Expression one,
                        uint32_t i) -> Analysed<Expression> {
        if (expands && element_expands(named, i)) {
            ScratchFrame<Expression> operands(context.scratch);
            operands.append(one);
            operands.append(value);
            return context.rebuilt(pattern, operands.span(), pattern.type(),
                                   none_value);
        }
        if (operation.left)
            return folded(pattern, operation, value, one);
        return folded(pattern, operation, one, value);
    };
    ScratchFrame<Expression> elements(context.scratch);
    for (uint32_t i = 0; i < expanding->count; i++)
        elements.append(repeated);
    for (uint32_t i = 0; i < expanding->count; i++) {
        /* ([impl.clang]: a right fold's are made, and their closure types
           numbered, from the last) */
        uint32_t which = i;
        if (!operation.left)
            which = expanding->count - 1 - i;
        Restore<Optional<uint32_t>> at_element(element, which);
        auto one = expression(repeated);
        if (!one)
            return one.failure();
        elements.set(which, *one);
    }
    if (elements.empty() && init)
        return *init;
    /* [temp.variadic]/10: "When N is zero for a unary fold-expression, the
       value of the expression is shown in Table 23; if the operator is not
       listed in Table 23, the instantiation is ill-formed." */
    if (elements.empty()) {
        if (operation.form == DependentForm::Logical)
            return new (context)
                LiteralExpression(at, Type::fundamental(FundamentalType::Bool),
                                  operation.op, LiteralCategory::Boolean);
        if (operation.form == DependentForm::Comma)
            return InitializationRules(context).value_initialize(
                Type::fundamental(FundamentalType::Void), at);
        return context.ill_formed(at, "temp.variadic",
                                  "unary fold expression has empty expansion "
                                  "for an operator with no fallback value");
    }
    /* (one element alone keeps its parentheses, [dcl.type.decltype]/1) */
    if (elements.size() == 1 && !init && repeated.parentheses() &&
        !elements[0].parentheses())
        context.parenthesized(elements[0]);
    bool warned = false;
    if (operation.left) {
        Expression value = elements[0];
        uint32_t next = 1;
        if (init) {
            value = *init;
            next = 0;
        }
        for (uint32_t i = next; i < elements.size(); i++) {
            auto one = combined(value, elements[i], i);
            if (!one)
                return one.failure();
            value = *one;
            if (!warned)
                warn_comparison_fold(context, operation, value);
            warned = true;
        }
        return value;
    }
    Expression value = elements.back();
    uint32_t left = elements.size() - 1;
    if (init) {
        value = *init;
        left = elements.size();
    }
    for (uint32_t i = left; i > 0; i--) {
        auto one = combined(value, elements[i - 1], i - 1);
        if (!one)
            return one.failure();
        value = *one;
        if (!warned)
            warn_comparison_fold(context, operation, value);
        warned = true;
    }
    return value;
}

/* [expr.sizeof]/5: "The identifier in a sizeof... expression shall name a
   pack.  The sizeof... operator yields the number of elements in the pack"
   */
Analysed<Expression> Substitution::pack_count(Expression pattern)
{
    if (pattern.counted_pack())
        return pattern;
    if (auto captured = pattern.captured_pack())
        return captured_pack_count(pattern, *captured);
    UnexpandedPacks named;
    if (auto operand = pattern.measured_operand())
        unexpanded_packs(context, *operand, named);
    else
        unexpanded_packs(context, pattern.measured_type(), named);
    auto expanding = expansion(named);
    if (!expanding)
        return expanding.failure();
    Location at = pattern.where();
    if (expanding->state != Expansion::State::Made) {
        /* (a function parameter pack that is one still, of this pattern) */
        auto operand = pattern.measured_operand();
        if (!operand)
            return pattern;
        auto same = expression(*operand);
        if (!same)
            return same.failure();
        return new (context)
            PackCount(at, pattern.type(), *same, pattern.measured_type());
    }
    bool expands = false;
    for (uint32_t i = 0; i < expanding->count; i++)
        expands = expands || element_expands(named, i);
    if (!expands)
        return new (context) PackCount(at, pattern, expanding->count);
    /* (sizeof...(T), T the pack U... of another template, other elements
       beside it or not) */
    if (named.size() != 1 || !named[0].parameter)
        return context.not_yet(at, "expr.sizeof",
                               "sizeof... of a function parameter pack partly "
                               "expanded");
    return new (context)
        PackCount(at, pattern.type(), whole(*named[0].parameter)->pack());
}

/* ... of a pack whose elements are known but for the expansions among them:
   these substituted */
Analysed<Expression>
Substitution::captured_pack_count(Expression pattern,
                                  SpecializationIndex captured)
{
    Location at = pattern.where();
    ScratchFrame<TemplateArgument> elements(context.scratch);
    auto valid = each_argument(context.specialization(captured), 0,
                               ArgumentMatching::Matched, elements);
    if (!valid)
        return valid.failure();
    if (!*valid)
        return invalid_arguments(at);
    bool expands = false;
    for (TemplateArgument one : elements)
        expands = expands || one.expansion;
    if (!expands)
        return new (context)
            LiteralExpression(at, pattern.type(), uint64_t{elements.size()},
                              LiteralCategory::Integer);
    return new (context)
        PackCount(at, pattern.type(),
                  Specializations(context).pack(elements.span()).pack());
}

} // namespace cplusplus::sema

} // extern "C++"
