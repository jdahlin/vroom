/*
 * builtin-call.cpp: [impl.clang] calls of the builtins no declaration
 * names, by the generated builtin_table.  The custom-checked ones and
 * __builtin_is_constant_evaluated are rules here; the others are functions
 * declared on first use, so that arguments convert as of any call.
 */
module;

#include <array>
#include <bit>
#include <limits>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <string_view>
#include "common/fail.h"

module cplusplus;

import :internal;
import :rules_expression;
import :rules_class;
import :rules_overload;
import :rules_template;
import :rules_initialization;
import :rules_conversion;
import :context;
import :rules_basic;
import :model;

extern "C++" {

namespace cplusplus::sema
{

/* (the table is in order of the spellings) */
static Optional<const BuiltinDescriptor &>
spelled_builtin(CheckedSpan<const BuiltinDescriptor> table, const char *spelled,
                size_t length)
{
    size_t low = 0;
    size_t high = table.size();
    while (low < high) {
        size_t middle = (low + high) / 2;
        const BuiltinDescriptor &entry = table[middle];
        int order = strncmp(entry.spelling, spelled, length);
        /* (one that the name begins is after it) */
        if (order == 0 && entry.spelling[length])
            order = 1;
        if (order == 0)
            return entry;
        if (order < 0)
            low = middle + 1;
        else
            high = middle;
    }
    return none_value;
}

static Optional<const BuiltinDescriptor &>
spelled_builtin(const Context &context, Name name)
{
    size_t length = 0;
    const char *spelled = context.spelling(name, &length);
    /* ([impl.clang]: Microsoft's name of it, declared by <malloc.h> or not) */
    if (context.microsoft_extensions() &&
        std::string_view(spelled, length) == "_alloca") {
        spelled = "__builtin_alloca";
        length = strlen(spelled);
    }
    if (length < 3 || spelled[0] != '_' || spelled[1] != '_')
        return none_value;
    std::string_view whole(spelled, length);
    if (whole.starts_with("__builtin_arm_") && context.is_x86_64())
        return none_value;
    if (whole.starts_with("__builtin_sve_") &&
        (context.is_x86_64() || context.is_wasm()))
        return none_value;
    /* [impl.clang]: __rdtsc, which clang declares itself, and
       [ext:clang_builtin_functions] the cycle counter of this processor */
    if ((whole == "__rdtsc" || whole == "__builtin_readcyclecounter") &&
        context.is_x86_64()) {
        constexpr std::string_view of = "__builtin_ia32_rdtsc";
        return spelled_builtin(
            {x86_builtin_table.data(), x86_builtin_table.size()}, of.data(),
            of.size());
    }
    if (whole.starts_with("__builtin_ia32_") && context.is_x86_64())
        return spelled_builtin(
            {x86_builtin_table.data(), x86_builtin_table.size()}, spelled,
            length);
    if (whole.starts_with("__builtin_wasm_") && context.is_wasm())
        return spelled_builtin(
            {wasm_builtin_table.data(), wasm_builtin_table.size()}, spelled,
            length);
    return spelled_builtin({builtin_table.data(), builtin_table.size()},
                           spelled, length);
}

/* the float's builtin a name of the _Float16's (__builtin_sinf16) asks for */
static Optional<Name> float16_builtin(Context &context, Name name)
{
    size_t length = 0;
    const char *spelled = context.spelling(name, &length);
    std::string_view whole(spelled, length);
    std::array<char, 64> wider = {};
    /* (a signaling NaN's conversion quiets it) */
    if (!whole.starts_with("__builtin_") || !whole.ends_with("f16") ||
        length >= wider.size() || whole == "__builtin_nansf16")
        return none_value;
    memcpy(wider.data(), spelled, length - 2);
    Name found = context.name_of(wider.data());
    auto builtin = spelled_builtin(context, found);
    if (!builtin || builtin->returns.base != BuiltinBase::Float)
        return none_value;
    return found;
}

/* [ext:clang_matrix_type]: the builtins on matrices, there only with
   -fenable-matrix */
static std::string_view matrix_builtin_name(const Context &context, Name name)
{
    size_t length = 0;
    const char *spelled = context.spelling(name, &length);
    std::string_view whole(spelled, length);
    if (!whole.starts_with("__builtin_matrix_"))
        return {};
    return whole;
}

/* ([impl.clang]: __builtin_matrix_transpose looks at its argument alone,
   which no matrix can be) */
static Failed no_matrix_builtin(Context &context, Location place, Name name,
                                const ScratchFrame<Expression> &arguments)
{
    if (matrix_builtin_name(context, name) == "__builtin_matrix_transpose" &&
        arguments.size() == 1)
        return context.ill_formed(arguments[0].where(), "ext:clang_matrix_type",
                                  "1st argument must be a matrix type (was "
                                  "'{}')",
                                  arguments[0].type());
    return context.ill_formed(place, "ext:clang_matrix_type",
                              "matrix types extension is disabled. Pass "
                              "-fenable-matrix to enable it");
}

bool ExpressionRules::builtin_waits(Name name,
                                    const ScratchFrame<Expression> &arguments)
{
    bool waits = false;
    for (Expression argument : arguments)
        waits = waits || argument.is_value_dependent();
    if (!waits)
        return false;
    auto builtin = spelled_builtin(context, name);
    if (!builtin)
        return !matrix_builtin_name(context, name).empty() ||
               float16_builtin(context, name);
    return builtin && (builtin->id == BuiltinId::ShuffleVector ||
                       builtin->id == BuiltinId::Invoke ||
                       builtin->id == BuiltinId::DumpStruct ||
                       builtin->id == BuiltinId::OsLogFormat ||
                       builtin->id == BuiltinId::OsLogFormatBufferSize ||
                       builtin->id == BuiltinId::EhReturnDataRegno);
}

static FundamentalType builtin_base(const Context &context, BuiltinBase base)
{
    switch (base) {
    case BuiltinBase::Void:
        return FundamentalType::Void;
    case BuiltinBase::Bool:
        return FundamentalType::Bool;
    case BuiltinBase::Char:
        return FundamentalType::Char;
    case BuiltinBase::SignedChar:
        return FundamentalType::SignedChar;
    case BuiltinBase::UnsignedChar:
        return FundamentalType::UnsignedChar;
    case BuiltinBase::ShortInt:
        return FundamentalType::ShortInt;
    case BuiltinBase::UnsignedShortInt:
        return FundamentalType::UnsignedShortInt;
    case BuiltinBase::Int:
        return FundamentalType::Int;
    case BuiltinBase::UnsignedInt:
        return FundamentalType::UnsignedInt;
    case BuiltinBase::LongInt:
        return FundamentalType::LongInt;
    case BuiltinBase::UnsignedLongInt:
        return FundamentalType::UnsignedLongInt;
    case BuiltinBase::LongLongInt:
        return FundamentalType::LongLongInt;
    case BuiltinBase::UnsignedLongLongInt:
        return FundamentalType::UnsignedLongLongInt;
    case BuiltinBase::Wchar:
        return FundamentalType::WcharT;
    case BuiltinBase::Float:
    case BuiltinBase::ComplexFloat:
        return FundamentalType::Float;
    case BuiltinBase::Double:
    case BuiltinBase::ComplexDouble:
        return FundamentalType::Double;
    case BuiltinBase::LongDouble:
    case BuiltinBase::ComplexLongDouble:
        return FundamentalType::LongDouble;
    case BuiltinBase::Size:
        return context.size_type();
    case BuiltinBase::UnsignedInt64:
        return context.uint64_type();
    case BuiltinBase::Float16:
        return FundamentalType::Float16;
    case BuiltinBase::Float128:
        return FundamentalType::Float128;
    case BuiltinBase::SveBool:
        return FundamentalType::SveBool;
    case BuiltinBase::SveUint8:
        return FundamentalType::SveUint8;
    case BuiltinBase::SveUint8x2:
        return FundamentalType::SveUint8x2;
    case BuiltinBase::SveUint32:
        return FundamentalType::SveUint32;
    case BuiltinBase::SveUint64:
        return FundamentalType::SveUint64;
    case BuiltinBase::SveFloat64:
        return FundamentalType::SveFloat64;
    case BuiltinBase::VaList:
        break;
    }
    VBUG("a builtin's type outside its table");
}

static Type builtin_type(Context &context, BuiltinType written, Location at)
{
    /* ([dcl.fct]/5: of an array va_list, a parameter is a pointer) */
    if (written.base == BuiltinBase::VaList) {
        Type list = context.builtin_va_list(at);
        if (auto array = list.as_array())
            return context.pointer_to(array->element());
        return list;
    }
    Type type = Type::fundamental(builtin_base(context, written.base));
    if (written.base == BuiltinBase::ComplexFloat ||
        written.base == BuiltinBase::ComplexDouble ||
        written.base == BuiltinBase::ComplexLongDouble)
        type = context.complex_of(type);
    type = type.qualified(
        {.const_ = written.const_, .volatile_ = written.volatile_});
    for (uint32_t i = 0; i < written.pointers; i++)
        type = context.pointer_to(type);
    return type;
}

Analysed<Expression> ExpressionRules::constant_probe(Location place,
                                                     Expression operand)
{
    /* (an object of class type is no constant to it) */
    bool scalar = !operand.type().as_class() &&
                  operand.kind() != ExpressionKind::StringLiteral;
    if (scalar && !operand.is_prvalue())
        operand = new (context) LvalueToRvalue{operand};
    bool constant = operand.kind() == ExpressionKind::StringLiteral;
    if (scalar && !operand.is_value_dependent()) {
        ConstantExpressionRules rules(context);
        constant = rules.probe(operand);
        if (!constant && rules.refused_quietly())
            return context.not_yet(place, "expr.const",
                                   "__builtin_constant_p of this operand");
    }
    return Expression(new (context) ConstantProbeNode(
        place, Type::fundamental(FundamentalType::Int), operand, constant));
}

/* an infinity, or a NaN of `payload`, of a type whose values are
   kept in binary128's form: the payload at the bottom of its format's
   fraction */
ConstantValue ExpressionRules::wide_special(FundamentalType type,
                                            Optional<uint64_t> payload,
                                            bool signaling) const
{
    uint32_t fraction = 112;
    if (type == FundamentalType::LongDouble)
        fraction = context.long_double_fraction_bits();
    common::UInt128 bits = common::UInt128{0x7fff} << 112;
    if (payload) {
        common::UInt128 kept = *payload;
        kept &= (common::UInt128{1} << (fraction - 1)) - 1;
        /* (a signaling one of no payload would be an infinity: clang sets
           the next bit) */
        if (signaling && !kept)
            kept = common::UInt128{1} << (fraction - 2);
        if (!signaling)
            bits |= common::UInt128{1} << 111;
        bits |= kept << (112 - fraction);
    }
    return ConstantValue::of_bits(bits);
}

/* clang's __builtin_classify_type, GCC's typeclass.h: the class of a type
   once passed */
static Optional<uint32_t> type_class(Type type)
{
    if (auto atomic = type.as_atomic())
        return type_class(atomic->value().unqualified());
    /* (no_type_class, -1) */
    if (type.as_block_pointer())
        return UINT32_MAX;
    if (type.as_vector())
        return 19u;
    if (type.as_complex())
        return 9u;
    /* (a pointer to a member function is a structure of two words) */
    if (auto member = type.as_member_pointer()) {
        if (member->to_function())
            return 12u;
        return 7u;
    }
    if (type.is_void())
        return 0u;
    if (type.is_enumeration())
        return 3u;
    if (type.is_floating_point())
        return 8u;
    if (type.is_integral()) {
        if (type.fundamental_type() == FundamentalType::Bool)
            return 4u;
        if (is_bit_int(type.fundamental_type()))
            return 18u;
        return 1u;
    }
    if (type.as_pointer() || type.as_array() || type.as_function_type() ||
        type.fundamental_type() == FundamentalType::StdNullptrT)
        return 5u;
    if (auto of = type.as_class()) {
        if (of->key() == ClassKey::Union)
            return 13u;
        return 12u;
    }
    return none_value;
}

Analysed<Optional<Expression>>
ExpressionRules::constant_builtin(const BuiltinDescriptor &builtin,
                                  Location place,
                                  const ScratchFrame<Expression> &arguments)
{
    Optional<Expression> none;
    Type type = builtin_type(context, builtin.returns, place);
    auto value =
        std::bit_cast<uint64_t>(std::numeric_limits<double>::infinity());
    Optional<uint64_t> nan;
    switch (builtin.id) {
    case BuiltinId::QuietNan: {
        auto payload = context.nan_payload(arguments[0]);
        if (!payload)
            return none;
        /* (a float's 22 bits at the top of a double's 51) */
        uint64_t bits = *payload & ((uint64_t{1} << 51) - 1);
        if (type.fundamental_type() == FundamentalType::Float)
            bits = (*payload & 0x3fffff) << 29;
        if (type.fundamental_type() == FundamentalType::Float16)
            bits = (*payload & 0x1ff) << 42;
        value = 0x7ff8000000000000 | bits;
        nan = *payload;
        break;
    }
    case BuiltinId::Infinity:
        break;
    /* (of a double or a float, the lowering's: a signaling NaN is quieted
       where a constant is converted) */
    case BuiltinId::SignalingNan: {
        auto payload = context.nan_payload(arguments[0]);
        /* (a _Float16's is its two bytes, which keep it signaling; a
           payload of none is the bit below the quiet one) */
        if (payload && type.fundamental_type() == FundamentalType::Float16) {
            uint64_t bits = *payload & 0x1ff;
            if (!bits)
                bits = 0x100;
            return Optional<Expression>(new (context) LiteralExpression(
                place, type, ConstantValue::of(0x7ff0000000000000 | bits << 42),
                LiteralCategory::Floating));
        }
        if (!payload)
            return none;
        /* (a float or a double is a double's bits, a float's payload at
           its top; one of no payload would be an infinity: clang sets the
           bit below the quiet one) */
        if (!has_two_words(type.representation())) {
            unsigned cut = 0;
            if (type.fundamental_type() == FundamentalType::Float)
                cut = 29;
            uint64_t kept = (*payload << cut) & ((uint64_t{1} << 51) - 1);
            if (!(kept >> cut))
                kept = uint64_t{1} << 50;
            return Optional<Expression>(new (context) LiteralExpression(
                place, type, ConstantValue::of(0x7ff0000000000000 | kept),
                LiteralCategory::Floating));
        }
        return Optional<Expression>(new (context) LiteralExpression(
            place, type, wide_special(type.representation(), *payload, true),
            LiteralCategory::Floating));
    }
    case BuiltinId::ClassifyType: {
        if (arguments[0].kind() == ExpressionKind::OverloadSet)
            return OverloadedAddress(context).unresolved(arguments[0]);
        auto of = type_class(
            context.adjusted_parameter(arguments[0].type()).unqualified());
        if (!of || arguments[0].is_type_dependent())
            return context.not_yet(place, "expr.call",
                                   "__builtin_classify_type of this type");
        return Optional<Expression>(new (context) LiteralExpression(
            place, Type::fundamental(FundamentalType::Int),
            static_cast<uint64_t>(static_cast<int32_t>(*of)),
            LiteralCategory::Integer));
    }
    default:
        return none;
    }
    /* (a value of two words is binary128's) */
    if (has_two_words(type.representation()))
        return Optional<Expression>(new (context) LiteralExpression(
            place, type, wide_special(type.representation(), nan, false),
            LiteralCategory::Floating));
    return Optional<Expression>(new (context) LiteralExpression(
        place, type, value, LiteralCategory::Floating));
}

/* `argument`, which shall be a constant integer */
Analysed<ConstantValue>
ExpressionRules::constant_integer(const BuiltinDescriptor &builtin,
                                  Location place, Expression &argument)
{
    if (!argument.is_prvalue())
        argument = new (context) LvalueToRvalue{argument};
    ConstantExpressionRules rules(context);
    auto value =
        rules.evaluate(argument, ConstantExpressionRules::Report::Refusals);
    if (!value)
        return value.failure();
    if (!*value)
        return context.ill_formed(place, "expr.const",
                                  "argument to '{}' must be a constant integer",
                                  builtin.spelling);
    return **value;
}

Checked ExpressionRules::constant_argument(const BuiltinDescriptor &builtin,
                                           Location place, Expression argument,
                                           uint64_t most)
{
    if (argument.is_value_dependent())
        return done;
    auto value = constant_integer(builtin, place, argument);
    if (!value)
        return value.failure();
    if (value->bits() > most)
        return context.ill_formed(
            place, "expr.call",
            "argument value {} is outside the valid "
            "range [0, {}]",
            context.shown_integer(*value, argument.type().representation()),
            most);
    return done;
}

/* [impl.clang] what the builtin asks of its argument `at`, converted
   (frontend/builtin-arguments.h) */
Checked ExpressionRules::constant_operand(const BuiltinDescriptor &builtin,
                                          Location place, uint32_t at,
                                          Expression argument, bool written)
{
    const auto *asked = frontend::constant_argument(builtin.spelling, at);
    if (!asked || argument.is_value_dependent() ||
        written != (asked->kind == frontend::ConstantArgumentKind::Alignment))
        return done;
    if (asked->kind == frontend::ConstantArgumentKind::Range)
        return constant_argument(builtin, place, argument, asked->limit);
    if (asked->kind == frontend::ConstantArgumentKind::Alignment) {
        auto value = constant_integer(builtin, place, argument);
        if (!value)
            return value.failure();
        if (const char *fault = frontend::alignment_fault(
                *asked, static_cast<common::UInt128>(value->bits())))
            return context.ill_formed(place, "expr.call", fault);
        return done;
    }
    auto value = ConstantExpressionRules(context).evaluate(
        argument, ConstantExpressionRules::Report::Refusals);
    if (!value)
        return value.failure();
    if (!*value)
        return context.ill_formed(place, "expr.const",
                                  frontend::probability_not_constant);
    auto probability =
        std::bit_cast<double>(static_cast<uint64_t>((*value)->bits()));
    if (!(probability >= 0 && probability <= 1))
        return context.ill_formed(place, "expr.call",
                                  frontend::probability_out_of_range);
    return done;
}

Checked ExpressionRules::constant_operands(Location place, Expression call)
{
    auto builtin = call.called().builtin_descriptor();
    if (!builtin)
        return done;
    for (uint32_t i = 0; i < call.argument_count(); i++)
        for (bool written : {true, false})
            if (Checked constant = constant_operand(*builtin, place, i,
                                                    call.argument(i), written);
                !constant)
                return constant.failure();
    return done;
}

/* [impl.clang]: `string`, a const char *, points to a constant string
   without a $: what __builtin_strchr says of it in a constant expression */
Checked ExpressionRules::trap_string(Location place, Expression string)
{
    if (string.is_value_dependent())
        return done;
    /* [impl.clang]: a const pointer not declared constexpr is read too, its
       initializer a constant */
    if (string.kind() == ExpressionKind::LvalueToRvalue &&
        string.operand().kind() == ExpressionKind::Name)
        if (auto variable = string.operand().named().as_variable();
            variable && variable->type().is_const() &&
            !variable->type().is_volatile())
            if (auto initializer = variable->initializer())
                string = *initializer;
    Optional<const BuiltinDescriptor &> search =
        spelled_builtin(context, context.name_of("__builtin_strchr"));
    Type character = Type::fundamental(FundamentalType::Int);
    std::array<Type, 2> types{string.type(), character};
    Function function = context.builtin_function(
        *search, place, context.name_of("__builtin_strchr"), string.type(),
        CheckedSpan<const Type>(types.data(), types.size()));
    ScratchFrame<Expression> operands(context.scratch);
    operands.append(string);
    operands.append(new (context) LiteralExpression(
        place, character, uint64_t{'$'}, LiteralCategory::Integer));
    EvaluationResult found =
        Evaluator(context, EvaluationPurpose::StaticObject)
            .evaluate(new (context) CallExpression(place, function, operands));
    if (found.status == EvaluationStatus::Unsupported)
        return context.not_yet(found.unsupported_at.value_or(place),
                               found.subclause, found.what);
    if (found.status != EvaluationStatus::Value)
        return context.ill_formed(string.where(), "ext:builtins",
                                  "argument to __builtin_verbose_trap must be "
                                  "a pointer to a constant string");
    if (!(found.value == ConstantValue{}))
        return context.ill_formed(string.where(), "ext:builtins",
                                  "argument to __builtin_verbose_trap must not "
                                  "contain $");
    return done;
}

/* [impl.clang]: clang's words, at the closing parenthesis or the first
   argument too many */
Failed ExpressionRules::wrong_argument_count(
    const BuiltinDescriptor &builtin, uint32_t given,
    const ScratchFrame<SyntaxElement> &written, Location closing)
{
    ModelInteger have{.value = given, .is_signed = false};
    /* (clang counts a __sync_ operation's object before its operands) */
    uint32_t required = builtin.least;
    if (given == 0 && strncmp(builtin.spelling, "__sync_", 7) == 0)
        required = 1;
    ModelInteger least{.value = required, .is_signed = false};
    ModelInteger most{.value = builtin.most, .is_signed = false};
    bool fixed = builtin.least == builtin.most && required == builtin.least;
    if (given < builtin.least) {
        const char *pattern = "too few arguments to function call, expected "
                              "at least {}, have {}";
        if (fixed)
            pattern = "too few arguments to function call, expected {}, have "
                      "{}";
        return context.ill_formed(closing, "expr.call", pattern, least, have);
    }
    Location extra = closing;
    if (written.size() > builtin.most)
        extra = context.location(written[builtin.most]);
    const char *pattern = "too many arguments to function call, expected at "
                          "most {}, have {}";
    if (fixed)
        pattern = "too many arguments to function call, expected {}, have {}";
    return context.ill_formed(extra, "expr.call", pattern, most, have);
}

/* whether the fields of a system register written with colons are
   o0:op1:CRn:CRm:op2, numbers no greater than the encoding holds */
static bool encodes_register(std::string_view name)
{
    constexpr std::array<uint32_t, 5> most = {3, 7, 15, 15, 7};
    uint32_t field = 0, value = 0, digits = 0;
    for (size_t i = 0; i <= name.size(); i++) {
        if (i < name.size() && name[i] != ':') {
            if (name[i] < '0' || name[i] > '9' || value > 99)
                return false;
            value = 10 * value + static_cast<uint32_t>(name[i] - '0');
            digits++;
            continue;
        }
        if (!digits || field >= most.size() || value > most[field])
            return false;
        field++;
        value = digits = 0;
    }
    return field == most.size();
}

/* [impl.clang]: the string literal `text` a builtin takes as a name: an
   unknown CPU of __builtin_cpu_is and a malformed register are errors, an
   unknown feature is a warning (and the builtin answers 0) */
Checked ExpressionRules::builtin_name(BuiltinId id, Location at,
                                      Expression text)
{
    StringUnits units = text.string_units();
    /* (longer than any name; one with a null character in it names none) */
    std::array<char, 64> written{};
    bool fits = units.count < written.size();
    for (uint32_t i = 0; fits && i < units.count; i++)
        written[i] = static_cast<char>(context.code_unit(units, i));
    std::string_view name;
    if (fits)
        name = {written.data(), units.count};

    if (id == BuiltinId::ArmRsr64) {
        if (name.contains(':') && !encodes_register(name))
            return context.ill_formed(at, "expr.call",
                                      "invalid special register for builtin");
        return done;
    }
    if (!context.is_x86_64() || cc::x86_cpu_query(name, id == BuiltinId::CpuIs))
        return done;
    if (id == BuiltinId::CpuIs)
        return context.ill_formed(at, "expr.call",
                                  "invalid cpu name for builtin");
    context.warning(at, "", "invalid cpu feature string for builtin");
    return done;
}

/* The call of a _Float16's function (__builtin_sinf16) is the float's
   `wider`, whose result is rounded, as clang's */
Analysed<Optional<Expression>>
ExpressionRules::float16_call(SyntaxElement callee, Location place, Name wider,
                              const ScratchFrame<Expression> &arguments,
                              const ScratchFrame<SyntaxElement> &written,
                              Location closing)
{
    const BuiltinDescriptor &builtin = *spelled_builtin(context, wider);
    Type half = Type::fundamental(FundamentalType::Float16);
    InitializationRules initialization(context);
    ScratchFrame<Expression> widened(context.scratch);
    for (uint32_t i = 0; i < arguments.size(); i++) {
        Expression argument = arguments[i];
        if (i < builtin.least && builtin.parameters[i].pointers == 0 &&
            builtin.parameters[i].base == BuiltinBase::Float) {
            auto value = initialization.copy_initialize(half, argument);
            if (!value)
                return value.failure();
            argument = *value;
        }
        widened.append(argument);
    }
    auto called = builtin_call(callee, place, wider, widened, written, closing);
    if (!called || !*called)
        return called;
    auto rounded = initialization.copy_initialize(half, **called);
    if (!rounded)
        return rounded.failure();
    return Optional<Expression>(*rounded);
}

/* [ext:clang_builtin_functions]: __builtin_function_start(f), the address of
   the function that f, &f or &C::f names: of a virtual one too, and never of a
   thunk or a jump table's entry */
Analysed<Expression> ExpressionRules::function_start(Location place,
                                                     Expression named)
{
    if (named.kind() == ExpressionKind::OverloadSet) {
        auto alone = OverloadedAddress(context).without_target(named);
        if (!alone)
            return alone.failure();
        named = *alone;
    }
    while (named.kind() == ExpressionKind::Conversion ||
           named.kind() == ExpressionKind::AddressOf ||
           named.kind() == ExpressionKind::Indirection)
        named = named.operand();
    Optional<Function> function;
    if (named.kind() == ExpressionKind::Name)
        function = named.named().as_function();
    else if (named.kind() == ExpressionKind::MemberAddress)
        function = named.declaration()->as_function();
    if (!function)
        return context.ill_formed(place, "ext:clang_builtin_functions",
                                  "argument must be a function");
    Expression address = new (context)
        AddressOf(place, new (context) FunctionName(named.where(), *function));
    return new (context) ConversionExpression(
        address, context.pointer_to(Type::fundamental(FundamentalType::Void)),
        ConversionKind::PointerToVoid);
}

Analysed<Optional<Expression>>
ExpressionRules::builtin_call(SyntaxElement callee, Location place, Name name,
                              const ScratchFrame<Expression> &arguments,
                              const ScratchFrame<SyntaxElement> &written,
                              Location closing)
{
    Optional<const BuiltinDescriptor &> builtin =
        spelled_builtin(context, name);
    if (!builtin && !context.matrix_enabled() &&
        !matrix_builtin_name(context, name).empty())
        return no_matrix_builtin(context, place, name, arguments);
    if (!builtin) {
        if (auto wider = float16_builtin(context, name))
            return float16_call(callee, place, *wider, arguments, written,
                                closing);
        return Optional<Expression>(none_value);
    }
    if (!builtin->takes(arguments.size()))
        return wrong_argument_count(*builtin, arguments.size(), written,
                                    closing);
    if (builtin->id == BuiltinId::MakeComplex ||
        builtin->id == BuiltinId::ComplexReal ||
        builtin->id == BuiltinId::ComplexImag ||
        builtin->id == BuiltinId::ComplexConjugate) {
        auto made = complex_builtin(*builtin, place, arguments);
        if (!made)
            return made.failure();
        return Optional<Expression>(*made);
    }
    ScratchFrame<Type> types(context.scratch);
    Type returns = Type::fundamental(FundamentalType::Void);
    if (auto op = builtin_vector_operator(builtin->id)) {
        auto made = lane_builtin(place, *op, arguments);
        if (!made)
            return made.failure();
        return Optional<Expression>(*made);
    }
    switch (builtin->id) {
    case BuiltinId::ShuffleVector: {
        auto made = shuffle_builtin(place, arguments);
        if (!made)
            return made.failure();
        return Optional<Expression>(*made);
    }
    case BuiltinId::NontemporalLoad:
    case BuiltinId::NontemporalStore: {
        auto made = nontemporal_builtin(
            place, builtin->id == BuiltinId::NontemporalStore, arguments);
        if (!made)
            return made.failure();
        return Optional<Expression>(*made);
    }
    /* ("a valid but unspecified value" of the operand's type: its own) */
    case BuiltinId::NondeterministicValue: {
        auto made = InitializationRules(context).pointer_value(arguments[0]);
        if (!made)
            return made.failure();
        return Optional<Expression>(*made);
    }
    case BuiltinId::AddressOf: {
        /* (the built-in &, whatever the operand's class overloads) */
        auto address =
            built_in_address_or_indirection(place, false, arguments[0]);
        if (!address)
            return address.failure();
        return Optional<Expression>(*address);
    }
    case BuiltinId::FunctionStart: {
        auto address = function_start(place, arguments[0]);
        if (!address)
            return address.failure();
        return Optional<Expression>(*address);
    }
    case BuiltinId::ConstantP: {
        auto probed = constant_probe(place, arguments[0]);
        if (!probed)
            return probed.failure();
        return Optional<Expression>(*probed);
    }
    /* [meta.const.eval] */
    /* [impl.gnu]: the number of the register the exception handling data
       of an index is in: the index, on x86-64 and arm64 */
    case BuiltinId::Invoke: {
        auto made = invoke({.callee = callee,
                            .at = place,
                            .parenthesis = place,
                            .closing = closing},
                           arguments, written);
        if (!made)
            return made.failure();
        return Optional<Expression>(*made);
    }
    case BuiltinId::OsLogFormat:
    case BuiltinId::OsLogFormatBufferSize: {
        auto made = os_log_builtin(*builtin, place, name, arguments);
        if (!made)
            return made.failure();
        return Optional<Expression>(*made);
    }
    case BuiltinId::DumpStruct: {
        auto made = StructDump(context, place, arguments).made();
        if (!made)
            return made.failure();
        return Optional<Expression>(*made);
    }
    case BuiltinId::OperatorNew:
    case BuiltinId::OperatorDelete: {
        auto made = replaceable_allocation(*builtin, callee, place, name,
                                           arguments, written);
        if (!made)
            return made.failure();
        return Optional<Expression>(*made);
    }
    /* [impl.clang]: a CPU's or a system register's name */
    case BuiltinId::CpuInit:
        if (!context.is_x86_64())
            return context.ill_formed(place, "expr.call",
                                      "builtin is not supported on this "
                                      "target");
        break;
    case BuiltinId::CpuIs:
        if (!context.is_x86_64())
            return context.ill_formed(place, "expr.call",
                                      "builtin is not supported on this "
                                      "target");
        [[fallthrough]];
    case BuiltinId::CpuSupports:
    case BuiltinId::ArmRsr64: {
        Expression text = arguments[0].without_conversions();
        if (arguments[0].is_value_dependent())
            break;
        if (text.kind() != ExpressionKind::StringLiteral)
            return context.ill_formed(place, "expr.call",
                                      "expression is not a string literal");
        if (Checked named = builtin_name(builtin->id, place, text); !named)
            return named.failure();
        break;
    }
    /* [impl.gnu]: the number of the register the exception handling data
       of an index is in: on x86-64 and arm64 the index's for 0 and 1, else
       -1 */
    case BuiltinId::EhReturnDataRegno: {
        Expression index = arguments[0];
        auto value = constant_integer(*builtin, place, index);
        if (!value)
            return value.failure();
        auto number = static_cast<uint64_t>(value->bits());
        if (number > 1)
            number = ~uint64_t{0};
        return Optional<Expression>(new (context) LiteralExpression(
            place, Type::fundamental(FundamentalType::Int), number,
            LiteralCategory::Integer));
    }
    /* [ext:clang_builtin_functions] a barrier's option is a constant of 4
       bits, a trap's immediate of 16 */
    case BuiltinId::ArmHint:
    case BuiltinId::ArmTrap: {
        if (arguments.empty())
            break;
        uint32_t most = 15;
        if (builtin->id == BuiltinId::ArmTrap)
            most = 0xffff;
        auto option = constant_argument(*builtin, place, arguments[0], most);
        if (!option)
            return option.failure();
        break;
    }
    /* [impl.clang]: an svpattern is a constant of 5 bits, the only int of
       these */
    case BuiltinId::ArmSve: {
        if (builtin->parameters[0].base != BuiltinBase::Int)
            break;
        auto pattern = constant_argument(*builtin, place, arguments[0], 31);
        if (!pattern)
            return pattern.failure();
        break;
    }
    case BuiltinId::IsConstantEvaluated:
        return Optional<Expression>(new (context) TypeTraitExpression(
            place, Type::fundamental(FundamentalType::Bool), 0,
            TypeTraitKind::IsConstantEvaluated, {}));
    /* the alignment and the direction are part of the operation */
    case BuiltinId::CoroutinePromise:
        for (uint32_t i : {1U, 2U})
            if (Checked constant = constant_argument(*builtin, place,
                                                     arguments[i], UINT64_MAX);
                !constant)
                return constant.failure();
        break;
    case BuiltinId::Infinity:
    case BuiltinId::QuietNan:
    case BuiltinId::SignalingNan:
    case BuiltinId::ClassifyType: {
        auto value = constant_builtin(*builtin, place, arguments);
        if (!value || *value)
            return value;
        break;
    }
    default:
        break;
    }
    if (builtin->custom_checked) {
        auto result =
            BuiltinSignatures(context, *builtin, place, arguments, types)
                .signature();
        if (!result)
            return result.failure();
        returns = *result;
    } else if (*builtin->signature) {
        returns = x86_builtin_signature(*builtin, types);
    } else {
        for (uint32_t i = 0; i < builtin->least; i++)
            types.append(builtin_type(context, builtin->parameter(i), place));
        returns = builtin_type(context, builtin->returns, place);
    }
    Function function =
        context.builtin_function(*builtin, place, name, returns, types.span());
    /* (va_start's last parameter and what follows a __sync_ builtin's
       operands are no arguments of the function) */
    ScratchFrame<Expression> given(context.scratch);
    for (Expression argument : arguments)
        if (!builtin->custom_checked || given.size() < types.size())
            given.append(argument);
    for (uint32_t i = 0; i < given.size(); i++)
        if (Checked constant =
                constant_operand(*builtin, place, i, given[i], true);
            !constant)
            return constant.failure();
    OverloadResolution resolution(context, place, name, given);
    resolution.consider(function);
    OverloadResolution::Attempt attempt(resolution);
    auto best = resolution.best_viable_function(attempt);
    if (!best)
        return best.failure();
    ScratchFrame<Type> parameters(context.scratch);
    for (Parameter parameter : best->parameters())
        parameters.append(parameter.type);
    ScratchFrame<Expression> converted(context.scratch);
    auto passed = pass_arguments(callee, place, parameters, given, written,
                                 attempt.sequences, 0, &converted);
    if (!passed)
        return passed.failure();
    for (uint32_t i = 0; i < converted.size(); i++)
        if (Checked constant =
                constant_operand(*builtin, place, i, converted[i], false);
            !constant)
            return constant.failure();
    /* (the one trap with arguments, __builtin_verbose_trap: clang's debug
       information names its strings, each a constant one without a $) */
    if (builtin->id == BuiltinId::Trap) {
        Failures failed;
        for (Expression string : converted)
            if (Checked plain = trap_string(place, string); !plain)
                failed.add(plain.failure());
        if (failed)
            return failed.failed();
    }
    Expression call = new (context) CallExpression(place, *best, converted);
    /* [impl.clang]: the one consteval builtin */
    if (builtin->id == BuiltinId::IsWithinLifetime) {
        auto invoked =
            ConstantExpressionRules(context).immediate(place, call, *best);
        if (!invoked)
            return invoked.failure();
        call = *invoked;
    }
    return Optional<Expression>(call);
}

/* [ext:gnu_library_builtins]: __builtin_complex (x, y), of two values of
   one real floating-point type, is the complex value of those parts;
   __builtin_creal, __builtin_cimag and __builtin_conj of their complex
   argument are __real__, __imag__ and ~ */
Analysed<Expression>
ExpressionRules::complex_builtin(const BuiltinDescriptor &builtin,
                                 Location place,
                                 const ScratchFrame<Expression> &arguments)
{
    InitializationRules initialization(context);
    if (builtin.id != BuiltinId::MakeComplex) {
        Type parameter = builtin_type(context, builtin.parameters[0], place);
        auto value = initialization.copy_initialize(parameter, arguments[0]);
        if (!value)
            return value.failure();
        if (builtin.id == BuiltinId::ComplexConjugate)
            return unary_values(place, UnaryOperator::Complement, *value);
        if (builtin.id == BuiltinId::ComplexImag)
            return complex_part(place, UnaryOperator::Imag, *value);
        return complex_part(place, UnaryOperator::Real, *value);
    }
    ScratchFrame<Expression> parts(context.scratch);
    for (Expression argument : arguments) {
        if (argument.is_type_dependent())
            return context.not_yet(place, "ext:builtins",
                                   "__builtin_complex of a dependent operand");
        auto value = initialization.pointer_value(argument);
        if (!value)
            return value.failure();
        parts.append(*value);
    }
    Type part = parts[0].type().unqualified();
    for (Expression each : parts) {
        if (!each.type().is_floating_point())
            return context.ill_formed(
                each.where(), "ext:builtins",
                "argument type '{}' is not a real floating point type",
                each.type());
        if (each.type().unqualified() != part)
            return context.ill_formed(
                place, "ext:builtins",
                "arguments to '{}' must have the same type", builtin.spelling);
    }
    return Expression(new (context) ComplexInitialization(
        place, context.complex_of(part), parts));
}

/* [ext:clang_builtin_functions]: a call of a replaceable global allocation
   or deallocation function ([basic.stc.dynamic]/1), chosen by overload
   resolution among the global ones */
Analysed<Expression> ExpressionRules::replaceable_allocation(
    const BuiltinDescriptor &builtin, SyntaxElement callee, Location place,
    Name name, const ScratchFrame<Expression> &arguments,
    const ScratchFrame<SyntaxElement> &written)
{
    bool releases = builtin.id == BuiltinId::OperatorDelete;
    auto found = AllocationRules(context).lookup(
        Name::allocation(releases, false), none_value, place);
    if (!found)
        return found.failure();
    OverloadResolution resolution(context, place, name, arguments);
    CandidateFunctions candidates(context, arguments, none_value, place);
    for (Declaration declared : found->functions)
        resolution.foresee(declared);
    for (Declaration declared : found->functions)
        if (Checked considered = candidates.consider(resolution, declared);
            !considered)
            return considered.failure();
    OverloadResolution::Attempt attempt(resolution);
    auto best = resolution.best_viable_function(attempt);
    if (!best)
        return best.failure();
    if (!best->is_replaceable_allocation())
        return context.ill_formed(place, "expr.call",
                                  "call to '{}' selects non-replaceable "
                                  "global allocation function",
                                  builtin.spelling);
    if (best->is_deleted())
        return context.not_yet(place, "expr.call",
                               "a builtin allocation by a deleted function");
    ScratchFrame<Type> parameters(context.scratch);
    for (Parameter parameter : best->parameters())
        parameters.append(parameter.type);
    ScratchFrame<Expression> converted(context.scratch);
    auto passed = pass_arguments(callee, place, parameters, arguments, written,
                                 attempt.sequences, 0, &converted);
    if (!passed)
        return passed.failure();
    auto *call = new (context) CallExpression(place, *best, converted);
    call->set_omissible_allocation();
    return Expression(call);
}

/* [func.require]/1: "1.1 (t1.*f)(t2, ..., tN) when f is a pointer to a
   member function of a class T and is_same_v<T, remove_cvref_t<decltype(t1)>>
   || is_base_of_v<T, remove_cvref_t<decltype(t1)>> is true"; 1.2 of a
   std::reference_wrapper t1.get() (here by its conversion to T&); 1.3
   (*t1) otherwise; 1.4-1.6 the same of a pointer to data member; 1.7
   "f(t1, t2, ..., tN) in all other cases" */
Analysed<Expression>
ExpressionRules::invoke(const CallPlace &place,
                        const ScratchFrame<Expression> &arguments,
                        const ScratchFrame<SyntaxElement> &written)
{
    Expression target = arguments[0];
    uint32_t first = 1;
    if (auto member = target.type().as_member_pointer()) {
        bool data = !member->to_function();
        if (arguments.size() < 2 || (data && arguments.size() != 2))
            return context.ill_formed(place.closing, "func.require",
                                      "wrong number of arguments for a "
                                      "pointer to member");
        Expression object = arguments[1];
        first = 2;
        auto of = member->class_type().as_class();
        auto c = object.type().as_class();
        if (c)
            if (Checked made = TemplateRules(context).complete(object.type());
                !made)
                return made.failure();
        bool direct =
            c && of &&
            (Declaration(*c) == Declaration(*of) || c->derives_from(*of));
        if (!direct && c && is_reference_wrapper(*c)) {
            MemberLookupRules members(context);
            Name get = context.name_of("get");
            auto found = members.lookup(*c, get, place.at);
            if (!found)
                return found.failure();
            if (found->found.empty())
                return context.ill_formed(place.at, "func.require",
                                          "a reference_wrapper without a "
                                          "member get");
            ScratchFrame<Expression> none(context.scratch);
            ScratchFrame<SyntaxElement> unwritten(context.scratch);
            auto referred =
                member_function_call(SyntaxElement(), place.at, get, object,
                                     found->found, none, unwritten, place.at);
            if (!referred)
                return referred.failure();
            object = *referred;
        } else if (!direct) {
            auto pointed = address_or_indirection(place.at, true, object);
            if (!pointed)
                return pointed.failure();
            object = *pointed;
        }
        auto bound = member_pointer_values(place.at, false, object, target);
        if (!bound || data)
            return bound;
        target = *bound;
    }
    /* (one scratch frame filled, then the next) */
    ScratchFrame<Expression> passed(context.scratch);
    for (uint32_t i = first; i < arguments.size(); i++)
        passed.append(arguments[i]);
    ScratchFrame<SyntaxElement> spelled(context.scratch);
    for (uint32_t i = first; i < written.size(); i++)
        spelled.append(written[i]);
    return called_value(place, target, passed, spelled);
}

void declare_builtin(Context &context, Name name, Location at)
{
    auto builtin = spelled_builtin(context, name);
    if (!builtin || builtin->custom_checked || *builtin->signature)
        return;
    ScratchFrame<Type> types(context.scratch);
    for (uint32_t i = 0; i < builtin->least; i++)
        types.append(builtin_type(context, builtin->parameter(i), at));
    Function made = context.builtin_function(
        *builtin, at, name, builtin_type(context, builtin->returns, at),
        types.span());
    if (made.is_hidden())
        context.reveal(made);
}

bool is_builtin_function(const Context &context, Name name)
{
    return spelled_builtin(context, name).has_value();
}

bool is_library_function(const Context &context, Name name)
{
    static constexpr std::string_view prefix = "__builtin_";
    std::array<char, 64> with_prefix{};
    size_t length = 0;
    const char *spelled = context.spelling(name, &length);
    if (prefix.size() + length > with_prefix.size())
        return false;
    memcpy(with_prefix.data(), prefix.data(), prefix.size());
    memcpy(with_prefix.data() + prefix.size(), spelled, length);
    return spelled_builtin({builtin_table.data(), builtin_table.size()},
                           with_prefix.data(), prefix.size() + length)
        .has_value();
}

} // namespace cplusplus::sema

} // extern "C++"
