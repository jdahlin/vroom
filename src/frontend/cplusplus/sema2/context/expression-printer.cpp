/*
 * expression-printer.cpp: [impl.clang] expressions and values as clang
 * prints them in a diagnostic (expression-printer.h).
 */
module;

#include <array>
#include <stdint.h>
#include <stdio.h>

module cplusplus;

import :internal;
import :context;

extern "C++" {

namespace cplusplus::sema2
{

namespace
{

/* the spellings of the binary operators and their precedence ([expr.mul]
   binds tighter than [expr.add], ...: a smaller number) */
struct BinarySpelling {
    BinaryOperator op;
    const char *text;
    unsigned precedence;
};
static constexpr std::array binary_spellings{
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
    BinarySpelling{
        .op = BinaryOperator::ThreeWay, .text = "<=>", .precedence = 7},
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
    case UnaryOperator::Real:
        return "__real__ ";
    case UnaryOperator::Imag:
        return "__imag__ ";
    }
    return "";
}

} // namespace

Expression written_expression(Expression e)
{
    while ((e.kind() == ExpressionKind::Conversion && !e.is_explicit()) ||
           e.kind() == ExpressionKind::LvalueToRvalue)
        e = e.operand();
    return e;
}

Location beginning(Expression e)
{
    while (e.operand_count() &&
           SourceReader::precedes(e.operand(0).where(), e.where()))
        e = e.operand(0);
    return e.where();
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

/* [lex.string]: a string-literal as clang prints it, its pieces one */
void ExpressionPrinter::string_literal(Expression e)
{
    switch (e.type().as_array()->element().representation()) {
    case FundamentalType::WcharT:
        out.append("L");
        break;
    case FundamentalType::Char8T:
        out.append("u8");
        break;
    case FundamentalType::Char16T:
        out.append("u");
        break;
    case FundamentalType::Char32T:
        out.append("U");
        break;
    default:
        break;
    }
    /* [lex.ccon]/8: the simple-escape-sequences */
    struct Escape {
        uint32_t unit;
        const char *text;
    };
    constexpr auto escapes = std::to_array<Escape>({
        {.unit = '\n', .text = "\\n"},
        {.unit = '\t', .text = "\\t"},
        {.unit = '\v', .text = "\\v"},
        {.unit = '\b', .text = "\\b"},
        {.unit = '\r', .text = "\\r"},
        {.unit = '\f', .text = "\\f"},
        {.unit = '\a', .text = "\\a"},
        {.unit = '\\', .text = "\\\\"},
        {.unit = '"', .text = "\\\""},
    });
    out.append("\"");
    StringUnits units = e.string_units();
    for (uint32_t i = 0; i < units.count; i++) {
        uint32_t unit = context.code_unit(units, i);
        std::array<char, 16> text{};
        const char *simple = "";
        for (Escape escape : escapes)
            if (escape.unit == unit)
                simple = escape.text;
        if (*simple)
            snprintf(text.data(), text.size(), "%s", simple);
        else if (unit >= 0x20 && unit < 0x7f)
            snprintf(text.data(), text.size(), "%c", static_cast<char>(unit));
        else if (unit < 0x100)
            snprintf(text.data(), text.size(), "\\%03o", unit);
        else
            snprintf(text.data(), text.size(), "\\x%x", unit);
        out.append(text.data());
    }
    out.append("\"");
}

void ExpressionPrinter::literal(Expression e)
{
    Type type = e.type();
    FundamentalType which = type.representation();
    ConstantValue value = e.value();
    if (auto asked = context.concept_id_of(e)) {
        Specialization id = context.specialization(*asked);
        context.append_name(out, id.of().name());
        context.append_template_arguments(out, id);
        return;
    }
    /* (a null pointer: an argument, converted) */
    if (type.fundamental_type() == FundamentalType::StdNullptrT ||
        type.as_pointer() || type.as_member_pointer()) {
        out.append("nullptr");
        return;
    }
    if (which == FundamentalType::Bool) {
        if (value.low)
            out.append("true");
        else
            out.append("false");
        return;
    }
    if (type.is_floating_point()) {
        floating(
            common::softfloat_to_double(context.binary128_of(value, which)),
            true);
        if (which == FundamentalType::Float)
            out.append("F");
        if (which == FundamentalType::LongDouble)
            out.append("L");
        return;
    }
    if (is_character(which)) {
        append_character(out, value.low, which);
        return;
    }
    context.append_value(out, value, which);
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

/* [ext:gnu_offsetof]: the class, then the members and subscripts */
void ExpressionPrinter::designator(Expression e)
{
    switch (e.kind()) {
    case ExpressionKind::Assigned:
        context.format(out, "{}", e.type());
        return;
    case ExpressionKind::Conversion:
        designator(e.operand());
        return;
    case ExpressionKind::Member: {
        Expression object = e.object().without_conversions();
        designator(object);
        const char *separator = ".";
        if (object.kind() == ExpressionKind::Assigned)
            separator = ", ";
        context.format(out, "{}{}", separator,
                       Declaration(e.accessed_member()).name());
        return;
    }
    case ExpressionKind::Indirection:
        designator(e.operand().left());
        out.append("[");
        print(e.operand().right());
        out.append("]");
        return;
    default:
        print(e);
        return;
    }
}

/* a variable's name at `at`: qualified where it is written so, with the
   arguments of a specialization, the default ones too */
void ExpressionPrinter::named(Expression e)
{
    Declaration d = e.named();
    Location at = e.where();
    Restore<Optional<const ShownArguments &>> whole(context.shown, none_value);
    if (context.qualified_start(at) == at) {
        context.append_name(out, d.name());
    } else if (auto through = context.named_through.find(e.index());
               through != context.named_through.end()) {
        Class qualifying = *context.declaration(through->second).as_class();
        context.append_qualified_name(out, qualifying);
        if (auto made = qualifying.specialization())
            context.append_template_arguments(out, *made);
        out.append("::");
        context.append_name(out, d.name());
    } else {
        if (d.scope().is_global())
            out.append("::");
        context.append_qualified_name(out, d);
    }
    if (auto variable = d.as_variable())
        if (auto made = variable->specialization())
            context.append_template_arguments(out, *made);
}

void ExpressionPrinter::print_written(Expression e, unsigned allowed)
{
    switch (e.kind()) {
    case ExpressionKind::Literal:
        literal(e);
        return;
    case ExpressionKind::StringLiteral:
        string_literal(e);
        return;
    case ExpressionKind::Property: {
        print(e.operand(0));
        out.append(".");
        context.append_name(out, e.declaration()->name());
        return;
    }
    case ExpressionKind::Name:
        named(e);
        return;
    /* clang's: the elements braced */
    case ExpressionKind::ValueInitialize:
        out.append("{}");
        return;
    case ExpressionKind::Designated:
        print_written(e.operand(), allowed);
        return;
    case ExpressionKind::BracedList:
    case ExpressionKind::Aggregate: {
        out.append("{");
        bool first = true;
        for (Expression element : e.arguments()) {
            if (!first)
                out.append(", ");
            first = false;
            print(element);
        }
        out.append("}");
        return;
    }
    case ExpressionKind::Call:
    case ExpressionKind::Construct:
    case ExpressionKind::IndirectCall: {
        if (e.kind() != ExpressionKind::IndirectCall) {
            context.append_name(out, e.called().name());
        } else {
            print(e.callee());
        }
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
    /* [conv.rval]: as written, its prvalue */
    case ExpressionKind::Materialize:
        print(e.operand());
        return;
    /* [expr.prim.this] */
    case ExpressionKind::This:
        out.append("this");
        return;
    /* [expr.call]/2: obj.f(args), or this->f(args) of an implicit object */
    case ExpressionKind::MemberCall: {
        Expression object = e.object_pointer().operand();
        if (object.kind() == ExpressionKind::Indirection) {
            print(object.operand());
            out.append("->");
        } else {
            print(object);
            out.append(".");
        }
        context.append_name(out, e.called().name());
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
        case WrittenCast::Const:
            if (e.written_cast() == WrittenCast::Static)
                out.append("static_cast<");
            else if (e.written_cast() == WrittenCast::Const)
                out.append("const_cast<");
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
        case WrittenCast::Braced:
            context.append_type(out, e.type());
            out.append("{");
            print(e.operand());
            out.append("}");
            return;
        case WrittenCast::Notation:
        case WrittenCast::Dynamic:
        case WrittenCast::Implicit:
        case WrittenCast::ConvertVector:
            out.append("(");
            context.append_type(out, e.type());
            out.append(")");
            print(e.operand(), 3);
            return;
        }
        return;
    case ExpressionKind::MemberAddress:
        context.format(out, "&{}", *e.declaration());
        return;
    case ExpressionKind::MemberPointerAccess:
        print(e.left(), 3);
        out.append(".*");
        print(e.right(), 3);
        return;
    case ExpressionKind::VectorElement:
        print(e.left(), 2);
        out.append("[");
        print(e.right());
        out.append("]");
        return;
    /* (no message of clang's shows one) */
    case ExpressionKind::VectorOperation:
        out.append("(vector)");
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
    case ExpressionKind::TypeTrait: {
        out.append(trait_row(e.trait()).name);
        out.append("(");
        const char *separator = "";
        for (Type argument : e.trait_arguments()) {
            out.append(separator);
            context.format(out, "{}", argument);
            separator = ", ";
        }
        out.append(")");
        return;
    }
    /* [expr.ref]: E1.E2 and E1->E2 (whose object is *E1) */
    case ExpressionKind::Member:
        if (e.through_arrow()) {
            print(e.object().operand());
            out.append("->");
        } else {
            print(e.object());
            out.append(".");
        }
        context.format(out, "{}", Declaration(e.accessed_member()).name());
        return;
    case ExpressionKind::Constant:
        print(e.operand());
        return;
    /* [ext:clang_bit_cast], [ext:gnu_offsetof] */
    case ExpressionKind::BitCast:
        context.format(out, "__builtin_bit_cast({}, ", e.type());
        print(e.operand());
        out.append(")");
        return;
    case ExpressionKind::OffsetOf:
        out.append("__builtin_offsetof(");
        designator(e.operand());
        out.append(")");
        return;
    case ExpressionKind::ConstantProbe:
        out.append("__builtin_constant_p(");
        print(e.operand());
        out.append(")");
        return;
    /* [expr.unary.noexcept] */
    case ExpressionKind::Noexcept:
        out.append("noexcept(");
        print(e.operand());
        out.append(")");
        return;
    /* [dcl.enum]: its name, as clang prints it */
    case ExpressionKind::Enumerator:
        context.format(out, "{}", e.named().name());
        return;
    /* [expr.sizeof], [expr.alignof]: clang's `sizeof a`, `sizeof (a)`,
       `sizeof(int *)` */
    case ExpressionKind::SizeOf: {
        if (e.counts_pack())
            out.append("sizeof...");
        else if (e.measures_alignment())
            out.append("alignof");
        else
            out.append("sizeof");
        auto operand = e.measured_operand();
        if (e.counts_pack()) {
            context.format(out, "({})", context.counted_pack_name(e.where()));
            return;
        }
        if (operand) {
            out.append(" ");
            print(*operand);
            return;
        }
        context.format(out, "({})", e.measured_type());
        return;
    }
    case ExpressionKind::VariableSize:
        context.format(out, "sizeof({})", e.measured_type());
        return;
    case ExpressionKind::VariableBound:
        print(e.operand(), allowed);
        return;
    /* [expr.log.and], [expr.log.or]: && binds tighter than || (13 and
       14 of this scale, below | at 12) */
    case ExpressionKind::Logical: {
        unsigned precedence = 14;
        const char *text = " || ";
        if (e.is_logical_and()) {
            precedence = 13;
            text = " && ";
        }
        bool parenthesized = precedence > allowed;
        if (parenthesized)
            out.append("(");
        print(e.left(), precedence);
        out.append(text);
        print(e.right(), precedence - 1);
        if (parenthesized)
            out.append(")");
        return;
    }
    /* [expr.cond]: a logical-or-expression, then two operands */
    case ExpressionKind::Conditional: {
        bool parenthesized = 15 > allowed;
        if (parenthesized)
            out.append("(");
        print(e.condition(), 14);
        out.append(" ? ");
        print(e.if_true(), 16);
        out.append(" : ");
        print(e.if_false(), 15);
        if (parenthesized)
            out.append(")");
        return;
    }
    case ExpressionKind::Caught:
        return;
    /* (of the implicit definitions, never written) */
    case ExpressionKind::ArrayElement:
    case ExpressionKind::Forwarded:
        print_written(e.operand(), allowed);
        return;
    case ExpressionKind::Elementwise:
        print_written(e.right(), allowed);
        return;
    /* [expr.new], [expr.delete], [except.handle]: named by what they do,
       not printed as written */
    case ExpressionKind::New:
        out.append("new ");
        context.append_type(out, e.type().as_pointer()->pointee());
        return;
    case ExpressionKind::Delete:
        out.append("delete ");
        if (e.delete_form().array)
            out.append("[] ");
        print(e.operand(), 3);
        return;
    case ExpressionKind::Destroy:
        print(e.operand());
        out.append(".~");
        context.append_type(out, e.destroyed_type());
        out.append("()");
        return;
    case ExpressionKind::Await:
        out.append("co_await ");
        print(e.argument(0), 3);
        return;
    case ExpressionKind::Throw:
        out.append("throw");
        if (auto thrown = e.thrown()) {
            out.append(" ");
            print(*thrown, 15);
        }
        return;
    case ExpressionKind::TypeId:
        if (e.identifies_guid())
            out.append("__uuidof(");
        else
            out.append("typeid(");
        if (auto object = e.identified_object())
            print(*object);
        else
            context.append_type(out, e.identified_type());
        out.append(")");
        return;
    case ExpressionKind::DynamicCast:
        out.append("dynamic_cast<");
        context.append_type(out, e.type());
        if (!e.is_prvalue())
            out.append(" &");
        out.append(">(");
        print(e.operand());
        out.append(")");
        return;
    /* (clang prints the statements too) */
    case ExpressionKind::StatementExpression:
        out.append("({ ... })");
        return;
    case ExpressionKind::BlockLiteral:
        out.append("^{ ... }");
        return;
    case ExpressionKind::LabelAddress:
        context.format(out, "&&{}", e.label().name());
        return;
    /* [temp.dep.expr]: what an instantiation decides (printed only in
       a template's own diagnostics) */
    case ExpressionKind::TemplateParameterValue:
    case ExpressionKind::Lambda:
    case ExpressionKind::Dependent:
    case ExpressionKind::UnresolvedName:
    case ExpressionKind::DependentMember:
    case ExpressionKind::DependentScopeName:
    case ExpressionKind::Requires:
    case ExpressionKind::Requirement:
        out.append("<dependent>");
        return;
    case ExpressionKind::OverloadSet:
        if (e.overload_address())
            out.append("&");
        context.format(out, "{}", e.unresolved_name());
        return;
    /* clang: the template-id as written */
    case ExpressionKind::VariableTemplateId:
        context.append_type(out, e.written_variable_type());
        return;
    /* [expr.post.incr]: E++ or E-- */
    case ExpressionKind::PostIncrement: {
        Expression assignment = e.operand();
        print(assignment.assigned_object(), 2);
        if (written_expression(assignment.assigned_value()).binary_operator() ==
            BinaryOperator::Add)
            out.append("++");
        else
            out.append("--");
        return;
    }
    /* [expr.comma] */
    case ExpressionKind::Comma: {
        bool parenthesized = 16 > allowed;
        if (parenthesized)
            out.append("(");
        print(e.left(), 16);
        /* (clang's spacing) */
        out.append(" , ");
        print(e.right(), 15);
        if (parenthesized)
            out.append(")");
        return;
    }
    case ExpressionKind::LvalueToRvalue:
    case ExpressionKind::Assigned:
        return;
    }
}

bool ExpressionPrinter::holds_address(Type type)
{
    return type.as_pointer() || type.as_member_pointer() ||
           type.as_function_type() ||
           type.fundamental_type() == FundamentalType::StdNullptrT;
}

void ExpressionPrinter::value(ConstantValue v, Type type)
{
    FundamentalType which = type.representation();
    uint64_t low = v.low;
    if (holds_address(type)) {
        out.append("nullptr");
        return;
    }
    if (which == FundamentalType::Bool) {
        if (low)
            out.append("true");
        else
            out.append("false");
        return;
    }
    if (type.is_floating_point()) {
        floating(common::softfloat_to_double(context.binary128_of(v, which)),
                 false);
        return;
    }
    /* [impl.clang] a character: 'b' (0x62, 98) */
    if (is_character(which)) {
        append_character(out, low, which);
        std::array<char, 48> text{};
        snprintf(text.data(), text.size(), " (0x%llx, ",
                 static_cast<unsigned long long>(
                     context.integral_value(low, FundamentalType::Char32T)));
        out.append(text.data());
        out.append_integer(low, context.is_signed(which));
        out.append(")");
        return;
    }
    context.append_value(out, v, which);
}

void ExpressionPrinter::operation(ConstantValue l, Type left, BinaryOperator op,
                                  ConstantValue r, Type right)
{
    value(l, left);
    out.append(" ");
    out.append(binary_spelling(op).text);
    out.append(" ");
    value(r, right);
}

} // namespace cplusplus::sema2

} // extern "C++"
