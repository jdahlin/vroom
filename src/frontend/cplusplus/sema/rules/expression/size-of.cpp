/*
 * size-of.cpp: [expr.sizeof] Sizeof and [expr.alignof] Alignof.
 */
module;

#include <algorithm>
#include <stdint.h>

module cplusplus;

import :internal;
import :context;
import :rules_expression;
import :rules_template;
import :rules_declaration;

extern "C++" {

namespace cplusplus::sema
{

/*
 * [expr.sizeof]/1: "The sizeof operator yields the number of bytes
 * occupied by a non-potentially-overlapping object of the type of its
 * operand.  The operand is either an expression, which is an unevaluated
 * operand ([expr.prop]), or a parenthesized type-id.  The sizeof operator
 * shall not be applied to an expression that has function or incomplete
 * type, to the parenthesized name of such types"; /2: "When applied to a
 * reference type, the result is the size of the referenced type";
 * /5: "The result of sizeof and sizeof... is a prvalue of type
 * std::size_t."  [expr.alignof]/1: "An alignof expression yields the
 * alignment requirement of its operand type.  The operand shall be a
 * type-id representing a complete object type, or an array thereof, or a
 * reference to one of those types"; /3: "When alignof is applied to a
 * reference type, the result is the alignment of the referenced type.
 * When alignof is applied to an array type, the result is the alignment
 * of the element type."  (The operand expression is analysed but never
 * evaluated: the result is a literal of its value.)
 */
Analysed<Expression> ExpressionRules::size_or_alignment(UnaryOperation written)
{
    if (auto of_pack = written.sizeof_pack())
        return sizeof_pack(written, of_pack.pack());
    Deeper operand_of(context.within.unevaluated);
    /* [ext:clang_vla] a type-id's bounds are evaluated with its size */
    BoundsCollector bounds(context);
    SyntaxElement keyword;
    SyntaxElement at = written;
    Optional<Type> operand;
    Optional<Expression> measured;
    bool data_size = false;
    SyntaxElement type_written, expression_written;
    if (auto of_type = written.of_type()) {
        keyword = of_type.keyword();
        type_written = of_type.type();
    } else if (auto of_expression = written.of_expression()) {
        keyword = of_expression.keyword();
        expression_written = of_expression.operand();
    } else {
        /* [ext:clang_datasizeof]: sizeof's operands */
        auto of_data = written.datasizeof();
        data_size = true;
        keyword = of_data.keyword();
        if (of_data.operand().is(SyntaxKind::TypeId))
            type_written = of_data.operand();
        else
            expression_written = of_data.operand();
    }
    bool alignof_ = keyword.is(StandardKeyword::Alignof);
    /* [impl.clang]: __alignof__ is mangled apart from alignof */
    bool vendor = alignof_ && context.spells(keyword, "__alignof__");
    AliasAlignment alias;
    SyntaxElement in_parentheses;
    /* /1: the parenthesized name of a type, which the parser may not know of
       a member (one of an alias template's specialization) */
    if (expression_written && !expression_written.is_token() &&
        ParenthesizedOrThis::accepts(expression_written.kind()))
        if (auto inner =
                ParenthesizedOrThis(expression_written).parenthesized())
            in_parentheses = inner.expression();
    if (in_parentheses) {
        DeclarationRules declarations(context);
        auto named = TemplateArgumentRules(declarations)
                         .member_type_named(in_parentheses);
        if (!named)
            return named.failure();
        operand = *named;
    }
    if (operand) {
        at = expression_written;
    } else if (type_written) {
        auto type =
            DeclarationRules(context).type_id(type_written, false, alias);
        if (!type)
            return type.failure();
        operand = *type;
    } else {
        at = expression_written;
        auto e = expression(at);
        if (!e)
            return e.failure();
        /* [expr.sizeof]/1: "The sizeof operator shall not be applied to
           ... an lvalue that designates a bit-field" */
        if (designates_bit_field(*e))
            return context.ill_formed(at, "expr.sizeof",
                                      "invalid application of '{}' to "
                                      "bit-field",
                                      spelled_operator(alignof_));
        operand = e->type();
        measured = *e;
        /* [ext:gnu_attributes] clang's types carry a typedef-name's
           alignment through expressions; here only a declaration's name
           says it */
        if (alignof_ && e->kind() != ExpressionKind::Name &&
            e->kind() != ExpressionKind::Member && !e->is_type_dependent()) {
            auto carried = expression_alias(context, *e);
            if (!carried)
                return context.not_yet(at, "ext:gnu_attributes",
                                       "__alignof__ of an expression that "
                                       "may be of a typedef-name of another "
                                       "alignment");
            alias = *carried;
        }
    }
    if (alignof_ && alias.dependent)
        return context.not_yet(at, "ext:gnu_attributes",
                               "alignof of a typedef-name of a dependent "
                               "alignment");
    auto made =
        measure(context.location(at), context.location(written), alignof_,
                *operand, measured, data_size, vendor, alias.bytes);
    if (!made)
        return made;
    /* (taken whether evaluated or not: the value-dependent ones are a
       variable length array's all the same) */
    Optional<Expression> before = bounds.take(context.location(written));
    /* (no other type's: sizeof(int (*)[n]) evaluates no n, nor alignof;
       a value-dependent array may be variably sized when instantiated) */
    if (alignof_ || (made->kind() != ExpressionKind::VariableSize &&
                     !(made->is_value_dependent() && operand->as_array())))
        return made;
    /* [ext:clang_vla] the operand of a variably sized type is evaluated */
    if (measured && made->kind() == ExpressionKind::VariableSize &&
        measured->kind() != ExpressionKind::Name)
        before = context.sequenced(before, *measured);
    return context.size_after_bounds(before, *made);
}

const char *ExpressionRules::spelled_operator(bool alignof_)
{
    if (alignof_)
        return "alignof";
    return "sizeof";
}

/* [ext:gnu_alignof_expression]: the alignment the declaration of the
   variable or member `e` names asks for, else its type's */
uint32_t ExpressionRules::declared_alignment(Expression e, uint32_t natural)
{
    if (e.kind() == ExpressionKind::Name) {
        auto variable = e.named().as_variable();
        if (!variable)
            return natural;
        auto alias = expression_alias(context, e);
        if (alias && alias->bytes)
            return std::max(alias->bytes,
                            variable->symbol_attributes().alignment);
        if (variable->type().as_reference())
            return natural;
        return std::max(natural, variable->symbol_attributes().alignment);
    }
    if (e.kind() == ExpressionKind::Member) {
        DataMember member = e.accessed_member();
        if (member.type().as_reference())
            return natural;
        auto of = member.scope().owner()->as_class();
        ObjectLayout layout = ClassLayout::member_layout_of(
            context, *of, member, {.size = 0, .alignment = natural});
        return layout.alignment;
    }
    return natural;
}

/* [expr.sizeof]/1, [expr.alignof]/1: the size or alignment of `operand`,
   the type measured (of the expression `measured`, unevaluated) */
Analysed<Expression> ExpressionRules::measure(Location at, Location written,
                                              bool alignof_, Type operand,
                                              Optional<Expression> measured,
                                              bool data_size, bool vendor,
                                              uint32_t alias)
{
    const char *spelled = "sizeof";
    const char *label = "expr.sizeof";
    if (alignof_) {
        spelled = "alignof";
        label = "expr.alignof";
    }
    /* [temp.dep.constexpr]/3: of a dependent type, its value at
       instantiation */
    if (operand.is_instantiation_dependent() && data_size)
        return context.not_yet(at, "ext:clang_datasizeof",
                               "__datasizeof of a dependent operand");
    if (operand.is_instantiation_dependent())
        return new (context)
            SizeOf(written, Type::fundamental(context.size_type()), 0, alignof_,
                   measured, operand, vendor);
    Type type = operand.without_reference();
    /* [expr.alignof]/3: "When alignof is applied to an array type, the
       result is the alignment of the element type." */
    while (alignof_ && type.as_array())
        type = type.as_array()->element();
    /* clang: "invalid application of 'sizeof' to a function type" */
    if (type.as_function_type())
        return context.ill_formed(at, label,
                                  "invalid application of '{}' to a "
                                  "function type",
                                  spelled);
    if (type.is_externref())
        return context.ill_formed(at, label,
                                  "invalid application of '{}' to sizeless "
                                  "type '{}'",
                                  spelled, type);
    if (Checked made = TemplateRules(context).complete(type, at); !made)
        return made.failure();
    if (!type.is_complete())
        return incomplete_operand(at, label, spelled, type);
    /* [ext:clang_vla] a variably sized array's size is known at run time,
       its alignment its element's */
    if (!alignof_ && type.is_variably_sized())
        return Expression(new (context) VariableSizeNode(
            written, Type::fundamental(context.size_type()), type));
    auto layout = context.layout(type);
    Type element = type.element_type();
    /* [impl.sema]: a refused member left the class without a layout */
    if (auto c = element.as_class();
        !layout && c && context.member_was_refused(*c))
        return context.refused_quietly(context.last_refusal());
    if (!layout)
        return context.not_yet(at, label, "the size of an object of this type");
    uint64_t value = layout->size;
    if (alignof_) {
        value = layout->alignment;
        /* (the declaration's own, of an expression that names one) */
        if (measured)
            value = declared_alignment(*measured, layout->alignment);
        /* (the typedef-name the type-id names) */
        if (alias)
            value = alias;
    }
    /* [ext:clang_datasizeof] a class's data size ([abi:layout]) */
    if (auto c = type.as_class(); c && data_size)
        value = c->data_size();
    // TODO: #1858 the node has too few bits for a very large size
    if (value >= SizeOf::limit)
        return context.not_yet(at, "expr.sizeof", "a size this large");
    return new (context) SizeOf(written, Type::fundamental(context.size_type()),
                                value, alignof_, measured, operand, vendor);
}

/* clang: "invalid application of 'sizeof' to an incomplete type 'S'", and
   where a class was declared */
Failed ExpressionRules::incomplete_operand(Location at, const char *label,
                                           const char *spelled, Type type)
{
    Failed failed = context.ill_formed(at, label,
                                       "invalid application of '{}' to an "
                                       "incomplete type '{}'",
                                       spelled, type);
    if (auto class_ = type.as_class())
        context.note(class_->where(), "forward declaration of '{}'",
                     Declaration(*class_));
    return failed;
}

} // namespace cplusplus::sema

} // extern "C++"
