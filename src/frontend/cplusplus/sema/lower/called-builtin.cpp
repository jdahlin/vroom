/*
 * called-builtin.cpp: called-builtin.h.
 */
module;

#include <optional>
#include <stdint.h>

module cplusplus;

import :internal;
import :lower;

extern "C++" {

namespace cplusplus::sema
{

static uint32_t argument_count(Expression call)
{
    uint32_t count = 0;
    for ([[maybe_unused]] Expression argument : call.arguments())
        count++;
    return count;
}

CalledBuiltin::CalledBuiltin(Lowering &lowering,
                             codegen::gen::FunctionBuilder &b, Expression call,
                             Optional<Value> into)
    : BuiltinCall(argument_count(call)), lowering(lowering), b(b), e(call),
      into(into)
{
}

Expression CalledBuiltin::argument(uint32_t i) const
{
    auto at = e.arguments().begin();
    while (i--)
        ++at;
    return *at;
}

CalledBuiltin::Shape CalledBuiltin::shape_of(Type type) const
{
    type = lowering.context.unqualified(type);
    auto layout = lowering.context.layout(type);
    if (type.is_void() || !layout)
        return {};
    Shape made{.size = layout->size, .align = layout->alignment};
    if (type.as_vector()) {
        made.kind = Shape::Kind::Vector;
    } else if (codegen::gen::is_half(lowering.wide_kind(type))) {
        made.kind = Shape::Kind::Half;
    } else if (auto scalar = lowering.scalar_of(type)) {
        made.kind = Shape::Kind::Scalar;
        made.scalar = *scalar;
    }
    return made;
}

CalledBuiltin::Shape CalledBuiltin::shape(uint32_t i) const
{
    return shape_of(argument(i).type());
}

CalledBuiltin::Shape CalledBuiltin::result() const
{
    return shape_of(e.type());
}

std::optional<int64_t> CalledBuiltin::constant(uint32_t i)
{
    if (auto known = lowering.constant(argument(i)))
        return *known;
    return std::nullopt;
}

CalledBuiltin::Value CalledBuiltin::value(uint32_t i)
{
    return lowering.expression(argument(i), b);
}

void CalledBuiltin::discard(uint32_t i)
{
    lowering.discarded(argument(i), b);
}

CalledBuiltin::Value CalledBuiltin::destination()
{
    if (!into)
        into = lowering.temporary(e.type(), b);
    return *into;
}

} // namespace cplusplus::sema

} // extern "C++"
