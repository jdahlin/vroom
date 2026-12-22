/*
 * size-of.cpp: [expr.sizeof] Sizeof and [expr.alignof] Alignof.
 */
#include "../../context/restore.h"
#include "expressions.h"
#include "../template/templates.h"
#include "../../context/expression-nodes.h"
#include "../declaration/declarations.h"

namespace cplusplus::sema2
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
    Restore<uint32_t> operand_of(context.unevaluated, context.unevaluated + 1);
    SyntaxElement keyword;
    SyntaxElement at = written;
    Optional<Type> operand;
    Optional<Expression> measured;
    if (auto of_type = written.of_type()) {
        keyword = of_type.keyword();
        auto type = DeclarationRules(context).type_id(of_type.type());
        if (!type)
            return type.failure();
        operand = *type;
    } else {
        auto of_expression = written.of_expression();
        keyword = of_expression.keyword();
        at = of_expression.operand();
        /* [ext:gnu_alignof_expression] alignof of an expression */
        if (keyword.keyword() == StandardKeyword::Alignof)
            return context.not_yet(written, "ext:gnu_alignof_expression",
                                   "alignof of an expression");
        auto e = expression(at);
        if (!e)
            return e.failure();
        /* [expr.sizeof]/1: "The sizeof operator shall not be applied to
           ... an lvalue that designates a bit-field" */
        if (designates_bit_field(*e))
            return context.ill_formed(at, "expr.sizeof",
                                      "invalid application of 'sizeof' to "
                                      "bit-field");
        operand = e->type();
        measured = *e;
    }
    return measure(context.location(at), context.location(written),
                   keyword.keyword() == StandardKeyword::Alignof, *operand,
                   measured);
}

/* [expr.sizeof]/1, [expr.alignof]/1: the size or alignment of `operand`,
   the type measured (of the expression `measured`, unevaluated) */
Analysed<Expression> ExpressionRules::measure(Location at, Location written,
                                              bool alignof_, Type operand,
                                              Optional<Expression> measured)
{
    const char *spelled = "sizeof";
    const char *label = "expr.sizeof";
    if (alignof_) {
        spelled = "alignof";
        label = "expr.alignof";
    }
    /* [temp.dep.constexpr]/3: of a dependent type, its value at
       instantiation */
    if (operand.is_instantiation_dependent())
        return new (context)
            SizeOf(written, Type::fundamental(context.size_type()), 0, alignof_,
                   measured, operand);
    Type type = operand;
    if (auto reference = type.as_reference())
        type = reference->referred();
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
    if (Checked made = TemplateRules(context).complete(type); !made)
        return made.failure();
    if (!type.is_complete())
        return incomplete_operand(at, label, spelled, type);
    auto layout = context.layout(type);
    Type element = type;
    while (auto array = element.as_array())
        element = array->element();
    /* [impl.sema2]: a refused member left the class without a layout */
    if (auto c = element.as_class();
        !layout && c && context.member_was_refused(*c))
        return context.refused_quietly(context.last_refusal());
    if (!layout)
        return context.not_yet(at, label, "the size of an object of this type");
    uint64_t value = layout->size;
    if (alignof_)
        value = layout->alignment;
    if (value > UINT32_MAX)
        return context.not_yet(at, "expr.sizeof", "a size of 4 GiB or more");
    return new (context)
        SizeOf(written, Type::fundamental(context.size_type()),
               static_cast<uint32_t>(value), alignof_, measured, operand);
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

} // namespace cplusplus::sema2
