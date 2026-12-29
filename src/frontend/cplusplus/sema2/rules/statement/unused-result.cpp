/*
 * unused-result.cpp: [dcl.attr.nodiscard]/2 and clang's -Wunused-result,
 * -Wunused-value and -Wunused-comparison ([impl.clang]): what a
 * discarded-value expression leaves unused.
 */
module;

#include <array>
#include <string_view>
#include <stdint.h>
#include <stddef.h>
#include <string.h>

module cplusplus;

import :internal;
import :model;
import :rules_statement;
import :context;

extern "C++" {

namespace cplusplus::sema2
{

namespace
{

/* the part of an expression whose value is lost, and where it is warned of */
struct Unused {
    Expression value;
    Location at;
};

/* without what no one wrote around it */
Expression as_written(Expression e)
{
    while (
        (e.kind() == ExpressionKind::Conversion && !e.is_explicit() &&
         !e.is_moved()) ||
        (e.kind() == ExpressionKind::LvalueToRvalue && !e.type().as_class()) ||
        e.kind() == ExpressionKind::Materialize)
        e = e.operand();
    return e;
}

/* the attributes of the class or enumeration a value is of */
UseAdvice type_advice(Type type)
{
    if (auto c = type.as_class())
        return c->use_advice();
    if (auto e = type.as_enumeration())
        return e->use_advice();
    return {};
}

bool advised(const UseAdvice &advice)
{
    return advice.discard != UseAdvice::Discard::Unsaid;
}

/* the function a call or a constructor's names (none through a pointer) */
Optional<Function> callee(Expression e)
{
    if (e.kind() == ExpressionKind::Call ||
        e.kind() == ExpressionKind::MemberCall ||
        e.kind() == ExpressionKind::Construct)
        return e.called();
    return none_value;
}

/* a comparison an operator function does, of no reference */
bool is_comparison_call(Expression e)
{
    if (!e.is_call() || e.kind() == ExpressionKind::IndirectCall ||
        !e.written_as_operator() || !e.is_prvalue() || e.type().is_void())
        return false;
    Name name = e.called().name();
    if (!name.is_operator())
        return false;
    switch (name.operator_token()) {
    case PreprocessingOpOrPunc::EqualEqual:
    case PreprocessingOpOrPunc::ExclamationEqual:
    case PreprocessingOpOrPunc::Less:
    case PreprocessingOpOrPunc::Greater:
    case PreprocessingOpOrPunc::LessEqual:
    case PreprocessingOpOrPunc::GreaterEqual:
        return true;
    default:
        return false;
    }
}

UseAdvice::Purity library_purity(const Context &context, Function f);
Optional<Unused> unused_in(const Context &context, Expression e);

/* (a chosen operand may be there for its effects: both must be unused) */
Optional<Unused> unused_in_both(const Context &context, Expression first,
                                Expression second)
{
    if (!unused_in(context, first))
        return none_value;
    return unused_in(context, second);
}

Optional<Unused> unused_in(const Context &context, Expression e)
{
    e = as_written(e);
    if (e.is_type_dependent() || e.type().is_void())
        return none_value;
    /* ([expr.context]/2: a volatile object is read for its effect) */
    if (e.is_lvalue() && e.type().is_volatile() && !e.type().as_array())
        return none_value;
    switch (e.kind()) {
    case ExpressionKind::Literal:
    case ExpressionKind::StringLiteral:
    case ExpressionKind::Name:
    case ExpressionKind::This:
    case ExpressionKind::AddressOf:
    case ExpressionKind::Indirection:
    case ExpressionKind::Binary:
    case ExpressionKind::Unary:
    case ExpressionKind::TypeTrait:
    case ExpressionKind::BitCast:
    case ExpressionKind::OffsetOf:
    case ExpressionKind::Noexcept:
    case ExpressionKind::Enumerator:
    case ExpressionKind::Member:
    case ExpressionKind::MemberAddress:
    case ExpressionKind::MemberPointerAccess:
    case ExpressionKind::SizeOf:
    case ExpressionKind::Constant:
    case ExpressionKind::VectorElement:
    case ExpressionKind::LabelAddress:
    case ExpressionKind::TemplateParameterValue:
    case ExpressionKind::TypeId:
    case ExpressionKind::DynamicCast:
        return Unused{.value = e, .at = e.where()};
    case ExpressionKind::Conversion: {
        /* (a cast that copies an object calls its constructor) */
        Expression from = as_written(e.operand());
        if (e.is_prvalue() && e.type().as_class())
            return unused_in(context, from);
        return Unused{.value = e, .at = e.where()};
    }
    case ExpressionKind::Aggregate:
        return Unused{.value = e, .at = e.where()};
    case ExpressionKind::ValueInitialize:
    case ExpressionKind::Construct: {
        UseAdvice of_type = type_advice(e.type());
        auto constructor = callee(e);
        bool warned = advised(of_type) || of_type.object ||
                      (constructor && advised(constructor->use_advice())) ||
                      (e.kind() == ExpressionKind::ValueInitialize &&
                       !e.type().as_class());
        if (!warned || (constructor && e.is_implicit_construction()))
            return none_value;
        return Unused{.value = e, .at = e.where()};
    }
    case ExpressionKind::Call:
    case ExpressionKind::MemberCall:
    case ExpressionKind::IndirectCall: {
        if (is_comparison_call(e))
            return Unused{.value = e, .at = e.where()};
        auto function = callee(e);
        bool named = false;
        if (function) {
            const UseAdvice advice = function->use_advice();
            named =
                advised(advice) || advice.purity != UseAdvice::Purity::Unsaid ||
                library_purity(context, *function) != UseAdvice::Purity::Unsaid;
        }
        if (!named && !(e.is_prvalue() && advised(type_advice(e.type()))))
            return none_value;
        return Unused{.value = e, .at = beginning(e)};
    }
    case ExpressionKind::Logical:
        if (!unused_in_both(context, e.left(), e.right()))
            return none_value;
        return Unused{.value = e, .at = e.where()};
    case ExpressionKind::Comma: {
        /* (`(a = b), 0`: how GNU C's macros have no value) */
        Expression right = as_written(e.right());
        if (right.kind() == ExpressionKind::Literal &&
            right.type().is_integral() && right.is_null_pointer_constant())
            return none_value;
        return unused_in(context, right);
    }
    case ExpressionKind::Conditional:
        if (e.common_operand())
            return unused_in(context, e.if_false());
        return unused_in_both(context, e.if_true(), e.if_false());
    case ExpressionKind::StatementExpression: {
        Optional<Expression> last;
        for (Statement s : e.body().statements())
            last = s.kind() == StatementKind::Expression ? s.operand()
                                                         : none_value;
        if (!last)
            return none_value;
        return unused_in(context, *last);
    }
    default:
        return none_value;
    }
}

/* the attribute as the warning names it */
const char *attribute_spelling(UseAdvice::Discard discard)
{
    constexpr auto spellings = std::to_array<const char *>(
        {"", "nodiscard", "warn_unused_result", "gnu::warn_unused_result",
         "clang::warn_unused_result"});
    return spellings[static_cast<size_t>(discard)];
}

void warn_ignored(Context &context, Location at, const char *group,
                  const char *ignored, const UseAdvice &advice)
{
    DiagnosticText text;
    context.format(text, "ignoring {} declared with '{}' attribute", ignored,
                   attribute_spelling(advice.discard));
    if (advice.discard_message) {
        DiagnosticText message;
        context.format(message, "{}: {}", text.text(), *advice.discard_message);
        context.warning(at, group, message.text());
        return;
    }
    context.warning(at, group, text.text());
}

/* the library function whose call became `e` */
Optional<Function> library_function(const Context &context, Expression e)
{
    if (e.kind() != ExpressionKind::Conversion &&
        e.kind() != ExpressionKind::AddressOf)
        return none_value;
    for (uint32_t i = context.library_identities.size(); i-- > 0;)
        if (context.library_identities[i].made == e.index())
            return context.declaration(context.library_identities[i].function)
                .as_function();
    return none_value;
}

/* [impl.clang]: the attribute clang gives a C library function (one with C
   language linkage, or its __builtin_ form): const, or pure for what reads the
   locale or a string */
UseAdvice::Purity library_purity(const Context &context, Function f)
{
    static constexpr auto constant = std::to_array<std::string_view>(
        {"fabs", "ceil", "floor", "trunc", "round", "roundeven", "rint",
         "nearbyint", "cbrt", "copysign", "fmax", "fmin", "fmaximum_num",
         "fminimum_num"});
    static constexpr auto constant_as_named =
        std::to_array<std::string_view>({"abs", "labs", "llabs", "fma"});
    static constexpr auto pure = std::to_array<std::string_view>(
        {"isalnum", "isalpha", "isblank", "iscntrl", "isdigit", "isgraph",
         "islower", "isprint", "ispunct", "isspace", "isupper", "isxdigit",
         "tolower", "toupper", "nan"});
    if (!f.name().is_identifier() || !f.has_c_language_linkage())
        return UseAdvice::Purity::Unsaid;
    size_t length = 0;
    const char *spelled = context.spelling(f.name(), &length);
    std::string_view name(spelled, length);
    constexpr std::string_view builtin = "__builtin_";
    if (name.starts_with(builtin))
        name.remove_prefix(builtin.size());
    for (std::string_view each : constant_as_named)
        if (name == each)
            return UseAdvice::Purity::Const;
    for (std::string_view each : pure)
        if (name == each)
            return UseAdvice::Purity::Pure;
    for (std::string_view each : constant) {
        if (!name.starts_with(each))
            continue;
        std::string_view suffix = name;
        suffix.remove_prefix(each.size());
        if (suffix.empty() || suffix == "f" || suffix == "l")
            return UseAdvice::Purity::Const;
    }
    return UseAdvice::Purity::Unsaid;
}

/* a call or an object made that an attribute asks to use; whether it was one */
bool warned_ignored(Context &context, Expression e, Location at)
{
    bool made = e.kind() == ExpressionKind::Construct;
    auto identity = library_function(context, e);
    if (!identity && !made && !e.is_call() &&
        e.kind() != ExpressionKind::Aggregate &&
        e.kind() != ExpressionKind::ValueInitialize)
        return false;
    auto function = callee(e);
    UseAdvice advice;
    if (identity) {
        advice = identity->use_advice();
        advice.purity = UseAdvice::Purity::Const;
    } else if (function) {
        advice = function->use_advice();
        if (advice.purity == UseAdvice::Purity::Unsaid)
            advice.purity = library_purity(context, *function);
    }
    if (advised(advice)) {
        if (made)
            warn_ignored(context, at, "unused-value",
                         "temporary created by a constructor", advice);
        else
            warn_ignored(context, at, "unused-result",
                         "return value of function", advice);
        return true;
    }
    UseAdvice of_type = type_advice(e.type());
    if (e.is_prvalue() && advised(of_type)) {
        DiagnosticText ignored;
        context.format(ignored, "{} of type '{}'",
                       made ? "temporary" : "return value", e.type());
        warn_ignored(context, at, "unused-value", ignored.text(), of_type);
        return true;
    }
    if (advice.purity == UseAdvice::Purity::Unsaid || context.in_macro_body(at))
        return false;
    context.warning(at, "unused-value",
                    advice.purity == UseAdvice::Purity::Const
                        ? "ignoring return value of function declared with "
                          "const attribute"
                        : "ignoring return value of function declared with "
                          "pure attribute");
    return true;
}

/* -Wunused-comparison: of a whole expression, in no parentheses */
bool warned_comparison(Context &context, Expression e)
{
    if (e.parentheses())
        return false;
    bool equality = false;
    if (e.kind() == ExpressionKind::Binary) {
        BinaryOperator op = e.binary_operator();
        if (op < BinaryOperator::Less || op > BinaryOperator::NotEqual)
            return false;
        equality =
            op == BinaryOperator::Equal || op == BinaryOperator::NotEqual;
    } else if (is_comparison_call(e)) {
        PreprocessingOpOrPunc op = e.called().name().operator_token();
        equality = op == PreprocessingOpOrPunc::EqualEqual ||
                   op == PreprocessingOpOrPunc::ExclamationEqual;
    } else {
        return false;
    }
    context.warning(e.where(), "unused-comparison",
                    equality ? "equality comparison result unused"
                             : "relational comparison result unused");
    return true;
}

} // namespace

void StatementRules::unused_result(Expression discarded, bool before_comma)
{
    if (context.within.unevaluated || context.is_trapping())
        return;
    auto unused = unused_in(context, discarded);
    if (!unused || warned_comparison(context, as_written(discarded)))
        return;
    /* (a call whose value a cast converts is the call) */
    Expression value = unused->value;
    if (value.kind() == ExpressionKind::Conversion &&
        !library_function(context, value))
        value = as_written(value.operand());
    if (warned_ignored(context, value, unused->at))
        return;
    if (context.in_macro_body(unused->at))
        return;
    if (before_comma && context.within.constant_initializer &&
        !context.enclosing_function())
        return;
    if (before_comma)
        context.warning(unused->at, "unused-value",
                        "left operand of comma operator has no effect");
    else
        context.unused_values.append(unused->at);
}

void StatementRules::unused_values(uint32_t from)
{
    for (uint32_t i = from; i < context.unused_values.size(); i++)
        context.warning(context.unused_values[i], "unused-value",
                        "expression result unused");
    context.unused_values.truncate(from);
}

} // namespace cplusplus::sema2
} // extern "C++"
