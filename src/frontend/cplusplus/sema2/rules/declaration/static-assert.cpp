/*
 * static-assert.cpp: [dcl.pre]/6 the static_assert-declaration, ported
 * from the old analysis's static_assert_declaration, with clang's
 * messages: the failed requirement printed as clang prints expressions,
 * and the values of a binary operator's operands.
 *
 *     static_assert-declaration:
 *         static_assert ( constant-expression ) ;
 *         static_assert ( constant-expression , string-literal ) ;
 */
#include "declarations.h"
#include "../expression/expressions.h"
#include "../initialization/initialization.h"

#include <bit>

namespace cplusplus::sema2
{

namespace
{

/* [impl.clang] an expression as clang prints one in a diagnostic: the
   implicit conversions left out, a literal in its canonical spelling, an
   operand in parentheses where the operator's precedence needs them */
class ExpressionPrinter
{
  public:
    ExpressionPrinter(Context &context, DiagnosticText &out)
        : context(context), out(out)
    {
    }
    void print(Expression e, unsigned allowed = 99);
    void print_written(Expression e, unsigned allowed);
    /* a value of the model of `type`, as clang prints an APValue */
    void value(uint64_t v, Type type);

  private:
    void literal(Expression e);
    void floating(double d, bool written);
    void character(uint64_t v);
    Context &context;
    DiagnosticText &out;
};

/* the spellings of the binary operators and their precedence ([expr.mul]
   binds tighter than [expr.add], ...: a smaller number) */
struct BinarySpelling {
    BinaryOperator op;
    const char *text;
    unsigned precedence;
};
constexpr std::array binary_spellings{
    BinarySpelling{
        .op = BinaryOperator::Multiply, .text = "*", .precedence = 5},
    BinarySpelling{.op = BinaryOperator::Divide, .text = "/", .precedence = 5},
    BinarySpelling{
        .op = BinaryOperator::Remainder, .text = "%", .precedence = 5},
    BinarySpelling{.op = BinaryOperator::Add, .text = "+", .precedence = 6},
    BinarySpelling{
        .op = BinaryOperator::Subtract, .text = "-", .precedence = 6},
    BinarySpelling{
        .op = BinaryOperator::ShiftLeft, .text = "<<", .precedence = 7},
    BinarySpelling{
        .op = BinaryOperator::ShiftRight, .text = ">>", .precedence = 7},
    BinarySpelling{.op = BinaryOperator::Less, .text = "<", .precedence = 8},
    BinarySpelling{.op = BinaryOperator::Greater, .text = ">", .precedence = 8},
    BinarySpelling{
        .op = BinaryOperator::LessEqual, .text = "<=", .precedence = 8},
    BinarySpelling{
        .op = BinaryOperator::GreaterEqual, .text = ">=", .precedence = 8},
    BinarySpelling{.op = BinaryOperator::Equal, .text = "==", .precedence = 9},
    BinarySpelling{
        .op = BinaryOperator::NotEqual, .text = "!=", .precedence = 9},
    BinarySpelling{.op = BinaryOperator::BitAnd, .text = "&", .precedence = 10},
    BinarySpelling{.op = BinaryOperator::BitXor, .text = "^", .precedence = 11},
    BinarySpelling{.op = BinaryOperator::BitOr, .text = "|", .precedence = 12},
};

const BinarySpelling &binary_spelling(BinaryOperator op)
{
    for (const BinarySpelling &s : binary_spellings)
        if (s.op == op)
            return s;
    return binary_spellings[0];
}

const char *unary_spelling(UnaryOperator op)
{
    switch (op) {
    case UnaryOperator::Plus:
        return "+";
    case UnaryOperator::Minus:
        return "-";
    case UnaryOperator::Not:
        return "!";
    case UnaryOperator::Complement:
        return "~";
    }
    return "";
}

/* the expression without the implicit conversions around it */
Expression written_expression(Expression e)
{
    while ((e.kind() == ExpressionKind::Conversion && !e.is_explicit()) ||
           e.kind() == ExpressionKind::LvalueToRvalue)
        e = e.operand();
    return e;
}

/* [lex.icon]/2 Table 8's suffixes, as clang prints them */
const char *integer_suffix(FundamentalType type)
{
    switch (type) {
    case FundamentalType::UnsignedInt:
        return "U";
    case FundamentalType::LongInt:
        return "L";
    case FundamentalType::UnsignedLongInt:
        return "UL";
    case FundamentalType::LongLongInt:
        return "LL";
    case FundamentalType::UnsignedLongLongInt:
        return "ULL";
    default:
        return "";
    }
}

bool is_character(FundamentalType type)
{
    switch (type) {
    case FundamentalType::Char:
    case FundamentalType::SignedChar:
    case FundamentalType::UnsignedChar:
    case FundamentalType::Char8T:
    case FundamentalType::Char16T:
    case FundamentalType::Char32T:
    case FundamentalType::WcharT:
        return true;
    default:
        return false;
    }
}

/* a floating-point value with the digits a double needs, clang's 1.5, 2
   or 1.0E+10; a written literal gets a final point when it has neither
   point nor exponent (2.) */
void ExpressionPrinter::floating(double d, bool written_literal)
{
    DiagnosticText shown;
    shown.append_floating(d, 17);
    out.append(shown);
    if (!written_literal)
        return;
    const char *text = shown.text();
    for (const char *p = text; *p; p++)
        if (*p == '.' || *p == 'E' || *p == 'N' || *p == 'I')
            return;
    out.append(".");
}

/* [lex.ccon]: a character literal as clang prints it */
void ExpressionPrinter::character(uint64_t v)
{
    std::array<char, 8> text{};
    if (v >= 0x20 && v < 0x7f && v != '\'' && v != '\\')
        snprintf(text.data(), text.size(), "'%c'", static_cast<char>(v));
    else
        snprintf(text.data(), text.size(), "'\\x%02x'",
                 static_cast<unsigned>(v & 0xff));
    out.append(text.data());
}

void ExpressionPrinter::literal(Expression e)
{
    Type type = e.type();
    FundamentalType which = type.fundamental_type();
    if (which == FundamentalType::Bool) {
        if (e.value())
            out.append("true");
        else
            out.append("false");
        return;
    }
    if (type.is_floating_point()) {
        floating(std::bit_cast<double>(e.value()), true);
        if (which == FundamentalType::Float)
            out.append("F");
        return;
    }
    if (is_character(which)) {
        character(e.value());
        return;
    }
    out.append_integer(e.value(), context.is_signed(which));
    out.append(integer_suffix(which));
}

void ExpressionPrinter::print(Expression e, unsigned allowed)
{
    e = written_expression(e);
    /* ([expr.prim.paren]: as written; clang prints its ParenExpr) */
    uint32_t parentheses = e.parentheses();
    for (uint32_t i = 0; i < parentheses; i++)
        out.append("(");
    if (parentheses)
        allowed = 16;
    print_written(e, allowed);
    for (uint32_t i = 0; i < parentheses; i++)
        out.append(")");
}

void ExpressionPrinter::print_written(Expression e, unsigned allowed)
{
    switch (e.kind()) {
    case ExpressionKind::Literal:
        literal(e);
        return;
    case ExpressionKind::Name: {
        size_t length = 0;
        const char *name = context.spelling(e.named().name(), &length);
        out.append(name, length);
        return;
    }
    case ExpressionKind::Call: {
        size_t length = 0;
        const char *name = context.spelling(e.called().name(), &length);
        out.append(name, length);
        out.append("(");
        bool first = true;
        for (Expression argument : e.arguments()) {
            if (!first)
                out.append(", ");
            first = false;
            print(argument);
        }
        out.append(")");
        return;
    }
    case ExpressionKind::Conversion:
        switch (e.written_cast()) {
        case WrittenCast::Static:
        case WrittenCast::Reinterpret:
            if (e.written_cast() == WrittenCast::Static)
                out.append("static_cast<");
            else
                out.append("reinterpret_cast<");
            context.append_type(out, e.type());
            out.append(">(");
            print(e.operand());
            out.append(")");
            return;
        case WrittenCast::Functional:
            context.append_type(out, e.type());
            out.append("(");
            print(e.operand());
            out.append(")");
            return;
        case WrittenCast::Notation:
        case WrittenCast::Implicit:
            out.append("(");
            context.append_type(out, e.type());
            out.append(")");
            print(e.operand(), 3);
            return;
        }
        return;
    case ExpressionKind::AddressOf:
        out.append("&");
        print(e.operand(), 3);
        return;
    case ExpressionKind::Indirection:
        out.append("*");
        print(e.operand(), 3);
        return;
    case ExpressionKind::Unary:
        out.append(unary_spelling(e.unary_operator()));
        print(e.operand(), 3);
        return;
    case ExpressionKind::Binary: {
        const BinarySpelling &s = binary_spelling(e.binary_operator());
        bool parenthesized = s.precedence > allowed;
        if (parenthesized)
            out.append("(");
        print(e.left(), s.precedence);
        out.append(" ");
        out.append(s.text);
        out.append(" ");
        print(e.right(), s.precedence - 1);
        if (parenthesized)
            out.append(")");
        return;
    }
    /* [expr.ass]: E1 = E2, or E1 op= E2 (whose value is E1 op E2) */
    case ExpressionKind::Assignment: {
        bool parenthesized = 14 > allowed;
        if (parenthesized)
            out.append("(");
        print(e.assigned_object(), 13);
        Expression right = e.assigned_value();
        out.append(" ");
        if (auto op = e.compound_operator()) {
            out.append(binary_spelling(*op).text);
            right = written_expression(right).right();
        }
        out.append("= ");
        print(right, 14);
        if (parenthesized)
            out.append(")");
        return;
    }
    /* [ext:clang_type_traits]: its keyword and types, as clang prints
       them */
    case ExpressionKind::TypeTrait:
        out.append(type_trait_keyword(e.trait()));
        out.append("(");
        for (uint32_t i = 0; i < e.trait_arity(); i++) {
            if (i)
                out.append(", ");
            context.format(out, "{}", e.trait_argument(i));
        }
        out.append(")");
        return;
    /* [expr.unary.noexcept] */
    case ExpressionKind::Noexcept:
        out.append("noexcept(");
        print(e.operand());
        out.append(")");
        return;
    case ExpressionKind::LvalueToRvalue:
    case ExpressionKind::Assigned:
        return;
    }
}

void ExpressionPrinter::value(uint64_t v, Type type)
{
    FundamentalType which = type.fundamental_type();
    if (which == FundamentalType::Bool) {
        if (v)
            out.append("true");
        else
            out.append("false");
        return;
    }
    if (type.is_floating_point()) {
        floating(std::bit_cast<double>(v), false);
        return;
    }
    /* [impl.clang] a character: 'b' (0x62, 98) */
    if (is_character(which)) {
        character(v);
        std::array<char, 48> text{};
        snprintf(text.data(), text.size(), " (0x%llx, ",
                 static_cast<unsigned long long>(
                     context.integral_value(v, FundamentalType::Char32T)));
        out.append(text.data());
        out.append_integer(v, context.is_signed(which));
        out.append(")");
        return;
    }
    out.append_integer(v, context.is_signed(which));
}

/* the expression without the implicit conversions after its value is
   read (its value is the operand's, of the operand's type) */
Expression unconverted(Expression e)
{
    while (e.kind() == ExpressionKind::Conversion && !e.is_explicit())
        e = e.operand();
    return e;
}

/* a piece of a string-literal appended to `message` without its quotes;
   false for one with a prefix or an escape (not read yet) */
bool append_piece(Context &context, SyntaxElement piece,
                  common::Buffer *message)
{
    std::array<char, 512> piece_text{};
    common::Buffer spelled{};
    buffer_fixed(&spelled, piece_text.data(), piece_text.size());
    size_t n = context.spelling(piece, &spelled);
    if (spelled.failed)
        return false;
    /* ([lex.string]/9: adjacent string-literals are one token here,
       spelled as written: each "..." in turn, blanks between) */
    const char *p = spelled.p;
    const char *end = p + n;
    while (p < end) {
        if (*p == ' ' || *p == '\t' || *p == '\n') {
            p++;
            continue;
        }
        if (*p != '"')
            return false;
        const char *close = p + 1;
        while (close < end && *close != '"' && *close != '\\')
            close++;
        if (close == end || *close != '"')
            return false;
        common::buffer_append(message, p + 1,
                              static_cast<size_t>(close - p - 1));
        p = close + 1;
    }
    return true;
}

/* [impl.clang] the error: "due to requirement" when the condition is no
   literal, ": message" when there is one */
Failed assertion_failed(Context &context, Location at, const char *shown,
                        const char *message)
{
    if (!*shown && *message)
        return context.ill_formed(at, "dcl.pre", "static assertion failed: {}",
                                  message);
    if (!*shown)
        return context.ill_formed(at, "dcl.pre", "static assertion failed");
    if (*message)
        return context.ill_formed(at, "dcl.pre",
                                  "static assertion failed due to "
                                  "requirement '{}': {}",
                                  shown, message);
    return context.ill_formed(at, "dcl.pre",
                              "static assertion failed due to requirement "
                              "'{}'",
                              shown);
}

/* [impl.clang] an operand whose value says more than it does: not a
   literal, nor a sign on one; of the binary operators, only arithmetic
   ones */
bool useful_to_print(Expression e)
{
    e = written_expression(e);
    switch (e.kind()) {
    case ExpressionKind::Literal:
        return false;
    case ExpressionKind::Unary:
        return useful_to_print(e.operand());
    case ExpressionKind::Binary:
        switch (e.binary_operator()) {
        case BinaryOperator::Less:
        case BinaryOperator::Greater:
        case BinaryOperator::LessEqual:
        case BinaryOperator::GreaterEqual:
        case BinaryOperator::Equal:
        case BinaryOperator::NotEqual:
            return false;
        default:
            return true;
        }
    default:
        return true;
    }
}

} // namespace

/* [dcl.pre]/6: "In a static_assert-declaration, the constant-expression
   shall be a contextually converted constant expression of type bool
   ([expr.const]).  If the value of the expression when so converted is
   true, the declaration has no effect.  Otherwise, the program is
   ill-formed, and the resulting diagnostic message ([intro.compliance])
   shall include the text of the string-literal, if one is supplied" */
Checked
DeclarationRules::static_assert_declaration(StaticAssertDeclaration written)
{
    SyntaxElement condition = syntax::static_assert_condition(written);
    auto analysed = ExpressionRules(context).expression(condition);
    if (!analysed)
        return analysed.failure();
    InitializationRules initialization(context);
    auto prvalue = initialization.pointer_value(*analysed);
    if (!prvalue)
        return prvalue.failure();
    Type type = prvalue->type();
    if (!type.is_arithmetic())
        return context.not_yet(condition, "dcl.pre",
                               "a static_assert of other than an arithmetic "
                               "value");
    auto value = initialization.constant_value(*prvalue);
    if (!value)
        return value.failure();
    if (!*value) {
        Failed failed = context.ill_formed(
            condition, "dcl.pre",
            "static assertion expression is not an integral constant "
            "expression");
        initialization.explain_not_constant(*prvalue, type);
        return failed;
    }
    /* [conv.bool]/1: zero is false */
    if (**value != 0 &&
        !(type.is_floating_point() && std::bit_cast<double>(**value) == 0))
        return done;
    return static_assert_failed(written, *prvalue);
}

/* [impl.clang] "static assertion failed", "due to requirement 'E'" unless
   E is a literal, ": message"; and of a binary operator, a note of its
   operands' values */
Failed DeclarationRules::static_assert_failed(StaticAssertDeclaration written,
                                              Expression condition)
{
    /* the string-literal's text: one token or several concatenated
       ([lex.string]/9), without its quotes */
    std::array<char, 512> storage_text{};
    common::Buffer message{};
    buffer_fixed(&message, storage_text.data(), storage_text.size() - 1);
    if (SyntaxElement literal = syntax::static_assert_message(written)) {
        bool read = true;
        if (literal.is_token())
            read = append_piece(context, literal, &message);
        else
            for (SyntaxElement piece : literal.elements())
                read = read && append_piece(context, piece, &message);
        if (!read)
            return context.not_yet(literal, "lex.string",
                                   "a static_assert message with a prefix "
                                   "or an escape");
    }
    storage_text[message.n] = '\0';
    Expression shown = written_expression(condition);
    DiagnosticText requirement;
    if (shown.kind() != ExpressionKind::Literal)
        ExpressionPrinter(context, requirement).print_written(shown, 99);
    /* [impl.clang] the failed requirement is reported without its
       parentheses; with none to print, the condition as written */
    SyntaxElement reported = syntax::static_assert_condition(written);
    if (shown.kind() != ExpressionKind::Literal)
        reported = syntax::without_parentheses(reported);
    Failed failed = assertion_failed(context, context.location(reported),
                                     requirement.text(), storage_text.data());
    if (shown.kind() != ExpressionKind::Binary)
        return failed;
    Expression left = unconverted(shown.left());
    Expression right = unconverted(shown.right());
    if (!useful_to_print(left) && !useful_to_print(right))
        return failed;
    if (left.type().fundamental_type() == FundamentalType::Bool &&
        right.type().fundamental_type() == FundamentalType::Bool)
        return failed;
    InitializationRules initialization(context);
    auto l = initialization.constant_value(left);
    auto r = initialization.constant_value(right);
    if (!l || !r || !*l || !*r)
        return failed;
    DiagnosticText values;
    ExpressionPrinter printer(context, values);
    printer.value(**l, left.type());
    values.append(" ");
    values.append(binary_spelling(shown.binary_operator()).text);
    values.append(" ");
    printer.value(**r, right.type());
    context.note(shown.where(), "expression evaluates to '{}'", values.text());
    return failed;
}

} // namespace cplusplus::sema2
