/*
 * dump-struct.cpp: [ext:clang_builtin_functions] __builtin_dump_struct, as
 * the block of the calls it makes.
 */
#include "dump-struct.h"
#include "../../context/expression-nodes.h"
#include "../../context/expression-printer.h"
#include "../../context/statement-nodes.h"
#include "../initialization/initialization.h"
#include "../overload/overload-resolution.h"
#include "../template/templates.h"
#include "constant-expression.h"
#include "source-location.h"

namespace cplusplus::sema2
{

/* [impl.clang]: the conversion specification printf takes a value of `type`
   with, a lane of a vector's when `lane`; "" when there is none */
static const char *arithmetic_format(FundamentalType type, bool lane)
{
    switch (type) {
    case FundamentalType::Bool:
        if (lane)
            return "";
        return "d";
    case FundamentalType::Char:
    case FundamentalType::SignedChar:
        return "hhd";
    case FundamentalType::UnsignedChar:
        return "hhu";
    case FundamentalType::ShortInt:
        return "hd";
    case FundamentalType::UnsignedShortInt:
        return "hu";
    case FundamentalType::Int:
        if (lane)
            return "hld";
        return "d";
    case FundamentalType::UnsignedInt:
        if (lane)
            return "hlu";
        return "u";
    case FundamentalType::LongInt:
        return "ld";
    case FundamentalType::UnsignedLongInt:
        return "lu";
    case FundamentalType::LongLongInt:
        return "lld";
    case FundamentalType::UnsignedLongLongInt:
        return "llu";
    case FundamentalType::Float:
        if (lane)
            return "hlf";
        return "f";
    case FundamentalType::Double:
        if (lane)
            return "lf";
        return "f";
    case FundamentalType::LongDouble:
        return "Lf";
    default:
        return "";
    }
}

/* ... of a value of an enumeration: a character of one of characters */
static const char *enumeration_format(FundamentalType underlying)
{
    switch (underlying) {
    case FundamentalType::Bool:
        return "";
    case FundamentalType::Char:
    case FundamentalType::SignedChar:
    case FundamentalType::UnsignedChar:
        return "c";
    default:
        return arithmetic_format(underlying, false);
    }
}

/* how a pointer to `pointee` is printed: a string's first characters, or
   the address */
static const char *pointer_format(Type pointee)
{
    switch (pointee.fundamental_type()) {
    case FundamentalType::Char:
    case FundamentalType::SignedChar:
    case FundamentalType::UnsignedChar:
    case FundamentalType::Char8T:
        return "\"%.32s\"";
    case FundamentalType::WcharT:
        return "\"%.32ls\"";
    default:
        return "%p";
    }
}

/* appends how a value of `type` is printed; false: nothing prints it, its
   address is */
static bool append_format(DiagnosticText &out, Type type)
{
    if (auto pointer = type.as_pointer()) {
        out.append(pointer_format(pointer->pointee()));
        return true;
    }
    const char *format = "";
    auto vector = type.as_vector();
    if (vector)
        format = arithmetic_format(vector->element().fundamental_type(), true);
    else if (auto enumeration = type.as_enumeration())
        format = enumeration_format(enumeration->underlying_type());
    else
        format = arithmetic_format(type.fundamental_type(), false);
    if (!*format)
        return false;
    out.append("%");
    if (vector) {
        out.append("v");
        out.append_integer(vector->lanes(), false);
    }
    out.append(format);
    return true;
}

Expression StructDump::text(const char *characters) const
{
    return made_string_literal(context, at, characters, strlen(characters));
}

Expression StructDump::text(const DiagnosticText &characters) const
{
    return made_string_literal(context, at, characters.text(),
                               characters.size());
}

/* [impl.clang]: an unnamed class or enumeration without its place */
Expression StructDump::type_name(Type type) const
{
    const char *key = "";
    if (auto c = type.as_class(); c && c->name() == Name(0)) {
        switch (c->key()) {
        case ClassKey::Class:
            key = "class (unnamed)";
            break;
        case ClassKey::Struct:
            key = "struct (unnamed)";
            break;
        case ClassKey::Union:
            key = "union (unnamed)";
            break;
        }
    } else if (auto e = type.as_enumeration(); e && e->name() == Name(0)) {
        key = "enum (unnamed)";
    }
    if (*key)
        return text(key);
    DiagnosticText spelled;
    context.append_type(spelled, type);
    return text(spelled);
}

Expression StructDump::indentation(uint32_t depth) const
{
    DiagnosticText spaces;
    for (uint32_t i = 0; i < depth; i++)
        spaces.append("  ");
    return text(spaces);
}

void StructDump::append_argument(DiagnosticText &out, Expression argument) const
{
    Expression written = argument.without_conversions();
    if (written.kind() == ExpressionKind::OverloadSet) {
        context.append_name(out, written.unresolved_name());
        return;
    }
    ExpressionPrinter(context, out).print(written);
}

Analysed<Expression>
StructDump::called(const ScratchFrame<Expression> &arguments)
{
    ScratchFrame<SyntaxElement> unwritten(context.scratch);
    ExpressionRules rules(context);
    Expression printer = given[1];
    Location place = printer.where();
    if (printer.kind() == ExpressionKind::OverloadSet)
        return rules.overload_set_call(SyntaxElement(), place, printer,
                                       arguments, unwritten);
    /* [over.call.func]: a function's name, resolved to one */
    if (printer.kind() == ExpressionKind::Name)
        if (auto named = printer.named().as_function()) {
            OverloadResolution resolution(context, place, named->name(),
                                          arguments);
            resolution.consider(*named);
            return rules.resolved_call(resolution, SyntaxElement(), place,
                                       arguments, unwritten);
        }
    return rules.called_value(
        {.callee = {}, .at = place, .parenthesis = place, .closing = place},
        printer, arguments, unwritten);
}

Checked StructDump::print(const char *format)
{
    ScratchFrame<Expression> none(context.scratch);
    return print(format, none);
}

Checked StructDump::print(const char *format,
                          const ScratchFrame<Expression> &values)
{
    ScratchFrame<Expression> arguments(context.scratch);
    for (uint32_t i = 2; i < given.size(); i++)
        arguments.append(given[i]);
    arguments.append(text(format));
    for (Expression value : values)
        arguments.append(value);
    auto call = called(arguments);
    if (call) {
        calls.append(new (context) ExpressionStatementNode(at, *call));
        return done;
    }
    DiagnosticText passed;
    for (uint32_t i = 0; i < arguments.size(); i++) {
        if (i)
            passed.append(", ");
        append_argument(passed, arguments[i]);
    }
    if (call.failure().why == Failure::Diagnosed)
        context.note(given[1].where(),
                     "in call to printing function with arguments '({})' "
                     "while dumping struct",
                     passed.text());
    return call.failure();
}

Checked StructDump::member(DataMember member, Expression object, uint32_t depth)
{
    ExpressionRules rules(context);
    Expression value = rules.data_member_access(at, object, member, false);
    /* [class.union.anon]/1: its members are the enclosing class's */
    if (auto anonymous = member.anonymous_class())
        return members(*anonymous, object, depth);
    ScratchFrame<Expression> values(context.scratch);
    values.append(indentation(depth));
    values.append(type_name(member.type()));
    DiagnosticText name;
    if (member.name() != Name(0))
        context.append_name(name, member.name());
    values.append(text(name));
    DiagnosticText format;
    format.append("%s%s %s");
    if (uint32_t width = member.declared_bit_width()) {
        format.append(" : %zu");
        values.append(new (context) LiteralExpression(
            at, Type::fundamental(context.size_type()), width,
            LiteralCategory::Integer));
    }
    /* [impl.clang]: an aggregate's members, any other's address */
    if (auto c = member.type().as_class(); c && c->is_aggregate()) {
        format.append(" =");
        if (Checked printed = print(format.text(), values); !printed)
            return printed;
        return record(*c, value, depth);
    }
    format.append(" = ");
    if (append_format(format, member.type())) {
        values.append(value);
    } else {
        format.append("*%p");
        auto address = rules.built_in_address_or_indirection(at, false, value);
        if (!address)
            return address.failure();
        values.append(*address);
    }
    format.append("\n");
    return print(format.text(), values);
}

Checked StructDump::members(Class c, Expression object, uint32_t depth)
{
    for (Declaration d : c.members())
        if (auto of = d.as_data_member())
            if (Checked printed = member(*of, object, depth); !printed)
                return printed;
    return done;
}

Checked StructDump::record(Class c, Expression object, uint32_t depth)
{
    if (Checked printed = print(" {\n"); !printed)
        return printed;
    for (BaseClass base : c.bases()) {
        Class of = base.base;
        {
            ScratchFrame<Expression> values(context.scratch);
            values.append(indentation(depth + 1));
            values.append(type_name(Type::of_class(of)));
            if (Checked printed = print("%s%s", values); !printed)
                return printed;
        }
        Expression subobject = new (context) BaseSubobject(object, of);
        if (Checked printed = record(of, subobject, depth + 1); !printed)
            return printed;
    }
    if (Checked printed = members(c, object, depth + 1); !printed)
        return printed;
    if (!depth)
        return print("}\n");
    ScratchFrame<Expression> values(context.scratch);
    values.append(indentation(depth));
    return print("%s}\n", values);
}

/* [impl.clang]: what may be a printing function: a function, or a pointer to
   one, a class object or a block */
static bool may_be_called(Expression printer)
{
    if (printer.kind() == ExpressionKind::OverloadSet)
        return true;
    Type type = printer.type();
    if (auto pointer = type.as_pointer())
        type = pointer->pointee();
    return type.as_function_type() || printer.type().as_class() ||
           printer.type().as_block_pointer();
}

Analysed<Expression> StructDump::made()
{
    InitializationRules initialization(context);
    auto pointer = initialization.pointer_value(given[0]);
    if (!pointer)
        return pointer.failure();
    auto to = pointer->type().as_pointer();
    Optional<Class> c;
    if (to)
        c = to->pointee().as_class();
    if (!c)
        return context.ill_formed(
            given[0].where(), "ext:clang_builtin_functions",
            "expected pointer to struct as 1st argument to "
            "'__builtin_dump_struct', found '{}'",
            pointer->type());
    if (Checked complete = TemplateRules(context).complete(*c); !complete)
        return complete.failure();
    if (!to->pointee().is_complete()) {
        Failed failed = context.ill_formed(
            given[0].where(), "ext:clang_builtin_functions",
            "incomplete type '{}' where a complete type is required",
            to->pointee());
        context.note(c->where(), "forward declaration of '{}'", to->pointee());
        return failed;
    }
    if (!may_be_called(given[1]))
        return context.ill_formed(
            given[1].where(), "ext:clang_builtin_functions",
            "expected a callable expression as 2nd argument to "
            "'__builtin_dump_struct', found '{}'",
            given[1].type());
    BlockScope block(context);
    /* (a constant pointer's value is one where an immediate printing function
       takes what it points to) */
    auto constant = ConstantExpressionRules(context).evaluate_operand(
        *pointer, ConstantExpressionRules::Report::Nothing);
    if (!constant)
        return constant.failure();
    Type type = pointer->type();
    if (*constant)
        type = type.qualified({.const_ = true});
    Variable object =
        context.declare_variable(at, context.name_of("p"), type,
                                 {.duration = StorageDuration::Automatic,
                                  .constexpr_ = static_cast<bool>(*constant),
                                  .defined = true});
    context.initialize_variable(object, *pointer);
    {
        ScratchFrame<Variable> variables(context.scratch);
        variables.append(object);
        calls.append(new (context) DeclarationNode(at, variables));
    }
    auto value = initialization.pointer_value(
        Expression(new (context) VariableName(at, object)));
    if (!value)
        return value.failure();
    auto dumped = ExpressionRules(context).built_in_address_or_indirection(
        at, true, *value);
    if (!dumped)
        return dumped.failure();
    {
        ScratchFrame<Expression> values(context.scratch);
        values.append(type_name(to->pointee().unqualified()));
        if (Checked printed = print("%s", values); !printed)
            return printed.failure();
    }
    if (Checked printed = record(*c, *dumped, 0); !printed)
        return printed.failure();
    ScratchFrame<Statement> statements(context.scratch);
    for (Statement call : calls)
        statements.append(call);
    Statement body = new (context) CompoundNode(at, statements);
    return Expression(new (context) StatementExpressionNode(
        at, body, Type::fundamental(FundamentalType::Void), false));
}

} // namespace cplusplus::sema2
