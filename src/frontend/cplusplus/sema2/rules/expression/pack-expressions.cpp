/*
 * pack-expressions.cpp: the expressions that name packs
 * ([temp.variadic]/5): an expansion in an initializer-list, a
 * fold-expression ([expr.prim.fold]) and sizeof... ([expr.sizeof]/5), as
 * dependent expressions an instantiation makes the elements of
 * (rules/template/pack-expansion.cpp).
 */
#include "../template/implied-checks.h"
#include "../../syntax/packs.h"
#include "../../context/expression-nodes.h"
#include "../../context/unexpanded.h"
#include "../basic/name-lookup.h"
#include "../initialization/initialization.h"
#include "lambda.h"
#include <array>

namespace cplusplus::sema2
{

Failed ExpressionRules::no_unexpanded_pack(SyntaxElement ellipsis)
{
    return context.ill_formed(ellipsis, "temp.variadic",
                              "pack expansion does not contain any unexpanded "
                              "parameter packs");
}

/* [temp.variadic]/5: `pattern` ..., an element of an expression-list; /8:
   "The pattern of a pack expansion shall name one or more packs that are
   not expanded by a nested pack expansion" */
Analysed<Expression> ExpressionRules::pack_expansion(SyntaxElement ellipsis,
                                                     Expression pattern)
{
    if (!has_unexpanded_pack(context, pattern))
        return no_unexpanded_pack(ellipsis);
    const std::array operand = {pattern};
    return made_dependent(pattern.where(), DependentForm::Expansion, 0,
                          {operand.data(), operand.size()}, none_value);
}

/* [ext:clang_pack_indexing] [expr.const]/10: "the index of a pack indexing
   is ... a converted constant expression of type std::size_t"; its range is
   checked where the pack's elements are known (pack-expansion.cpp) */
Analysed<Expression> ExpressionRules::pack_index(SyntaxElement written)
{
    if (!context.has(LanguageFeature::PackIndexing))
        context.extension_warning(context.location(written), "c++26-extensions",
                                  "pack indexing is a C++2c extension");
    auto index = expression(written);
    if (!index || index->is_value_dependent())
        return index;
    InitializationRules initialization(context);
    auto constant = initialization.converted_constant(
        Type::fundamental(context.size_type()), *index, "pack index");
    if (!constant)
        return constant.failure();
    if (!*constant)
        return context.ill_formed(index->where(), "expr.const",
                                  "pack index is not a constant expression");
    return index;
}

/*
 * [ext:clang_pack_indexing] (C++26's P2662R3, which clang accepts in every
 * mode):
 *
 *     clang-pack-index-expression:
 *         identifier ... [ constant-expression ]
 *
 * the element of a pack, known when the template is instantiated
 */
Analysed<Expression>
ExpressionRules::pack_index_expression(ClangPackIndexExpression written)
{
    auto [name, subscript] = syntax::pack_index_words(written);
    auto pack = expression(name);
    if (!pack)
        return pack.failure();
    if (!has_unexpanded_pack(context, *pack))
        return context.ill_formed(name, "temp.variadic",
                                  "pack indexing of what is no parameter "
                                  "pack");
    auto index = pack_index(subscript);
    if (!index)
        return index.failure();
    const std::array operands = {*pack, *index};
    return made_dependent(context.location(written), DependentForm::PackIndex,
                          0, {operands.data(), operands.size()}, none_value);
}

/* [expr.prim.fold]/1: a fold-operator (none: not analysed) */
static Optional<FoldOperator> fold_operator(SyntaxElement op)
{
    if (op.is(PreprocessingOpOrPunc::AmpersandAmpersand))
        return FoldOperator{.form = DependentForm::Logical, .op = 1};
    if (op.is(PreprocessingOpOrPunc::BarBar))
        return FoldOperator{.form = DependentForm::Logical, .op = 0};
    if (op.is(PreprocessingOpOrPunc::Comma))
        return FoldOperator{.form = DependentForm::Comma};
    if (op.is(PreprocessingOpOrPunc::DotStar))
        return FoldOperator{.form = DependentForm::MemberPointer};
    if (op.is(PreprocessingOpOrPunc::ArrowStar))
        return FoldOperator{.form = DependentForm::MemberPointer, .op = 1};
    if (auto binary = ExpressionRules::binary_operator(op))
        return FoldOperator{.form = DependentForm::Binary,
                            .op = static_cast<uint8_t>(*binary)};
    return ExpressionRules::assignment_fold(op);
}

/*
 * [expr.prim.fold]/1:
 *
 *     fold-expression:
 *         ( cast-expression fold-operator ... )
 *         ( ... fold-operator cast-expression )
 *         ( cast-expression fold-operator ... fold-operator cast-expression )
 */
Analysed<Expression> ExpressionRules::fold_expression(FoldExpression written)
{
    SyntaxElement op;
    SyntaxElement ellipsis = syntax::fold_ellipsis(written);
    ScratchFrame<SyntaxElement> parts(context.scratch);
    bool ellipsis_first = syntax::fold_parts(written, &parts);
    ScratchFrame<SyntaxElement> operands(context.scratch);
    for (SyntaxElement e : parts) {
        if (fold_operator(e))
            op = e;
        else
            operands.append(e);
    }
    Optional<FoldOperator> found;
    if (op)
        found = fold_operator(op);
    if (!found || operands.empty() || operands.size() > 2)
        return context.not_yet(written, "expr.prim.fold",
                               "this fold-expression");
    FoldOperator operation = *found;
    ScratchFrame<Expression> values(context.scratch);
    Failures failures;
    ExpansionChecks checks(context);
    for (SyntaxElement operand : operands) {
        context.lambda_without_packs = false;
        checks.begin();
        auto value = expression(operand);
        failures.add(value);
        if (!value && context.lambda_without_packs)
            (void)no_unexpanded_pack(ellipsis);
        if (!value)
            continue;
        values.append(*value);
        checks.expanded(operand, *value);
    }
    if (failures)
        return failures.failed();
    /* /3: "In a binary fold, op1 and op2 shall be the same fold-operator,
       and either e1 shall contain an unexpanded pack or e2 shall contain
       an unexpanded pack, but not both.  If e2 contains an unexpanded
       pack, the expression is called a binary left fold." */
    operation.left = ellipsis_first;
    if (values.size() == 2) {
        bool first = has_unexpanded_pack(context, values[0]);
        bool second = has_unexpanded_pack(context, values[1]);
        if (first && second)
            return context.ill_formed(written, "expr.prim.fold",
                                      "binary fold expression has unexpanded "
                                      "parameter packs in both operands");
        operation.left = second;
        if (second) {
            Expression pattern = values[1];
            values.set(1, values[0]);
            values.set(0, pattern);
        }
    }
    if (!has_unexpanded_pack(context, values[0]))
        return context.ill_formed(ellipsis, "expr.prim.fold",
                                  "pack expansion does not contain any "
                                  "unexpanded parameter packs");
    return made_dependent(context.location(written), DependentForm::Fold,
                          operation.packed(), values.span(), none_value);
}

/* [expr.sizeof]/5: "The identifier in a sizeof... expression shall name a
   pack"; /6: "a prvalue of type std::size_t" */
Analysed<Expression> ExpressionRules::sizeof_pack(SyntaxElement written,
                                                  SyntaxElement identifier)
{
    Name name = context.name(identifier);
    auto found = NameLookup(context).unqualified(name, identifier);
    if (!found)
        return found.failure();
    auto named = found->first();
    Type size = Type::fundamental(context.size_type());
    Location at = context.location(written);
    if (named) {
        if (auto kind = named->as_template_parameter()) {
            TemplateParameter parameter = named->template_parameter();
            Type of = context.template_parameter_type(parameter.position);
            if (parameter.pack && *kind == TemplateParameterKind::Type)
                return new (context) PackCount(at, size, none_value, of);
            if (parameter.pack) {
                Expression value = new (context) TemplateParameterValueNode(
                    identifier, parameter, context.value_type(parameter));
                return new (context) PackCount(at, size, value, value.type());
            }
        }
        auto variable = named->as_variable();
        if (variable && variable->type().as_pack_expansion()) {
            context.reference(*variable);
            Expression value =
                new (context) VariableName(identifier, *variable);
            return new (context) PackCount(at, size, value, value.type());
        }
        /* [expr.prim.lambda.capture]/17: "an init-capture pack" */
        auto member = named->as_data_member();
        if (auto lambda = context.active_lambda();
            member && member->type().as_pack_expansion() && lambda) {
            Expression value =
                LambdaRules(context).member_of_closure(at, *lambda, *member);
            return new (context) PackCount(at, size, value, value.type());
        }
        /* (a template template-parameter pack: by its place alone) */
        if (auto t = named->as_template();
            t && t->parameter_position() && t->parameter_position()->pack)
            return new (context) PackCount(
                at, size, none_value,
                context.template_parameter_type(*t->parameter_position()));
    }
    if (!named)
        return context.ill_formed(identifier, "basic.lookup.unqual",
                                  "use of undeclared identifier '{}'", name);
    return context.ill_formed(identifier, "expr.sizeof",
                              "'{}' does not refer to the name of a parameter "
                              "pack",
                              name);
}

} // namespace cplusplus::sema2
