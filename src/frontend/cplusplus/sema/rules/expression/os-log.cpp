/*
 * os-log.cpp: [ext:clang_builtin_functions] __builtin_os_log_format and
 * __builtin_os_log_format_buffer_size: a call that writes the arguments its
 * format names into a buffer, and that buffer's size (frontend/cplusplus/c/os-log.h).
 */
module;

#include <stdint.h>

module cplusplus;

import :internal;
import :rules_expression;
import :rules_initialization;
import :context;

extern "C++" {

namespace cplusplus::sema
{

/* what a string conversion prints, by clang's name; "": not one */
static const char *printed_by(unsigned descriptor)
{
    switch (descriptor >> 4) {
    case 2:
        return "char *";
    case 3:
        return "void *";
    default:
        return "";
    }
}

Analysed<Expression>
ExpressionRules::os_log_builtin(const BuiltinDescriptor &builtin,
                                Location place, Name name,
                                const ScratchFrame<Expression> &arguments)
{
    bool sizes = builtin.id == BuiltinId::OsLogFormatBufferSize;
    uint32_t first = 2;
    if (sizes)
        first = 1;
    Expression format = arguments[first - 1];
    auto layout = context.os_log_layout(format, arguments.size() - first);
    if (!layout)
        return context.ill_formed(
            format.where(), "ext:builtins",
            "os_log() format argument is not a string constant");
    if (layout->error)
        return context.ill_formed(format.where(), "ext:builtins", "{}",
                                  layout->error);
    /* an argument in an item has a value to write */
    for (uint32_t i = 0; i < layout->count; i++) {
        const cc::OsLogItem &item = layout->items[i];
        if (item.argument < 0)
            continue;
        Expression argument =
            arguments[first + static_cast<uint32_t>(item.argument)];
        if (!argument.type().loaded_type().as_class())
            continue;
        const char *wanted = printed_by(item.descriptor);
        if (!*wanted)
            return context.ill_formed(argument.where(), "ext:builtins",
                                      "an argument of type '{}' has no "
                                      "conversion in an os_log() format",
                                      argument.type());
        return context.ill_formed(argument.where(), "ext:builtins",
                                  "format specifies type '{}' but the "
                                  "argument has type '{}'",
                                  wanted, argument.type());
    }

    /* (the size's operands are not evaluated) */
    Restore<uint32_t> operand_of(context.within.unevaluated,
                                 context.within.unevaluated + sizes);
    InitializationRules initialization(context);
    ScratchFrame<Expression> values(context.scratch);
    if (!sizes) {
        auto buffer = initialization.copy_initialize(
            context.pointer_to(Type::fundamental(FundamentalType::Void)),
            arguments[0]);
        if (!buffer)
            return buffer.failure();
        values.append(*buffer);
    }
    for (uint32_t i = first - 1; i < arguments.size(); i++) {
        auto value = ellipsis_argument(place, arguments[i]);
        if (!value)
            return value.failure();
        values.append(*value);
    }
    if (!sizes) {
        ScratchFrame<Type> types(context.scratch);
        for (Expression value : values)
            types.append(value.type().unqualified());
        Function function = context.builtin_function(builtin, place, name,
                                                     types[0], types.span());
        return Expression(new (context)
                              CallExpression(place, function, values));
    }
    uint32_t bytes = 2;
    for (uint32_t i = 0; i < layout->count; i++) {
        const cc::OsLogItem &item = layout->items[i];
        bytes += 2U + item.size;
        if (item.argument >= 0)
            bytes += static_cast<uint32_t>(
                context
                    .layout(
                        values[1 + static_cast<uint32_t>(item.argument)].type())
                    ->size);
    }
    return Expression(new (context) LiteralExpression(
        place, Type::fundamental(context.size_type()), uint64_t{bytes},
        LiteralCategory::Integer));
}

} // namespace cplusplus::sema

} // extern "C++"
