/*
 * vector-type.cpp: [ext:gnu_vector_size], [ext:clang_ext_vector_type] the
 * type vector_size(BYTES) and ext_vector_type(LANES) make of the type they
 * are written on (GCC manual, "Using Vector Instructions through Built-in
 * Functions"; clang Language Extensions, "Vectors and Extended Vectors").
 */
#include "attributes.h"
#include "../expression/expressions.h"
#include "../initialization/initialization.h"

namespace cplusplus::sema2
{

bool is_lane_type(Type type, bool extended)
{
    if (type.is_unscoped_enumeration())
        return extended;
    if (!type.is_arithmetic())
        return false;
    return extended || type.fundamental_type() != FundamentalType::Bool;
}

Analysed<Type> vector_type(Context &context, AttributeEffects::VectorSize asked,
                           Type type)
{
    if (!asked.at)
        return type;
    const char *subclause = "ext:gnu_vector_size";
    if (asked.extended)
        subclause = "ext:clang_ext_vector_type";
    Type element = context.unqualified(type);
    CvQualifiers cv = type.qualifiers();
    if (type.is_placeholder() || type.is_decltype_auto())
        return context.not_yet(asked.at, subclause,
                               "a vector of a placeholder type");
    if (!type.is_dependent() && !is_lane_type(element, asked.extended))
        return context.ill_formed(asked.at, subclause,
                                  "invalid vector element type '{}'", type);
    auto written = ExpressionRules(context).expression(asked.size);
    if (!written)
        return written.failure();
    /* [temp.dep.type]/9: known at instantiation; an extended vector's lanes
       are, whatever its element */
    if (written->is_value_dependent() ||
        (type.is_dependent() && !asked.extended))
        return context.dependent_vector_of(element, *written, asked.extended)
            .qualified(cv);
    InitializationRules conversion(context,
                                   {.kind = InitializedEntity::Kind::Argument,
                                    .written = {},
                                    .place = context.location(asked.size)});
    auto value = conversion.converted_constant(
        Type::fundamental(context.size_type()), *written, "vector size");
    if (!value)
        return value.failure();
    if (!*value)
        return context.ill_formed(asked.at, subclause,
                                  "a vector attribute requires an integer "
                                  "constant");
    auto lanes = vector_lanes(context, context.location(asked.at), element,
                              (**value).low, asked.extended);
    if (!lanes)
        return lanes.failure();
    return context.vector_of(element, *lanes, asked.extended).qualified(cv);
}

Analysed<uint32_t> vector_lanes(Context &context, Location at, Type element,
                                uint64_t size, bool extended)
{
    const char *subclause = "ext:gnu_vector_size";
    if (extended)
        subclause = "ext:clang_ext_vector_type";
    if (!size)
        return context.ill_formed(at, subclause, "zero vector size");
    uint64_t lanes = size;
    if (!extended) {
        auto layout = context.layout(element);
        if (!layout)
            return context.not_yet(at, subclause, "a vector of this type");
        /* (in clang's words) */
        if (size % layout->size)
            return context.ill_formed(at, subclause,
                                      "vector size not an integral multiple "
                                      "of component size");
        lanes = size / layout->size;
    }
    if (lanes > UINT32_MAX ||
        (!element.is_dependent() &&
         !context.layout(context.vector_of(
             element, static_cast<uint32_t>(lanes), extended))))
        return context.not_yet(at, subclause, "a vector this large");
    return static_cast<uint32_t>(lanes);
}

} // namespace cplusplus::sema2
