/*
 * microsoft-arguments.cpp: template arguments in Microsoft's decorated
 * names ([msvc.template], microsoft-mangling.h).
 */
module;

#include <array>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <string_view>

module cplusplus;

import :internal;
import :lower;

extern "C++" {

namespace cplusplus::sema2
{

void MicrosoftMangler::template_arguments(Specialization specialization)
{
    Template of = specialization.of();
    auto pattern = of.pattern();
    bool in_function = pattern && pattern->as_function();
    for (uint32_t i = 0; i < specialization.argument_count(); i++) {
        TemplateArgumentKind kind = specialization.argument(i).kind;
        bool pack = kind == TemplateArgumentKind::Pack;
        if (i && pack &&
            specialization.argument(i - 1).kind == TemplateArgumentKind::Pack)
            text("$$Z");
        TemplateParameter parameter = of.parameter(i);
        if (!pack) {
            template_argument(specialization, i, parameter, in_function);
            continue;
        }
        Specialization elements = specialization.elements(i);
        for (uint32_t e = 0; e < elements.argument_count(); e++)
            template_argument(elements, e, parameter, in_function);
        if (elements.argument_count())
            continue;
        if (parameter.kind == TemplateParameterKind::NonType)
            text("$S");
        else
            text("$$V");
    }
}

void MicrosoftMangler::template_argument(Specialization of, uint32_t i,
                                         const TemplateParameter &parameter,
                                         bool in_function)
{
    switch (of.argument(i).kind) {
    case TemplateArgumentKind::Type:
        type(of.argument_type(i), Qualified::Escape);
        return;
    case TemplateArgumentKind::Value:
        value_argument(of.argument_type(i), of.argument_value(i), parameter,
                       in_function);
        return;
    case TemplateArgumentKind::Template: {
        Template named = of.argument_template(i);
        auto pattern = named.pattern();
        if (auto c = pattern->as_class()) {
            constexpr std::string_view letters = "TUV";
            size_t letter = 2;
            if (c->key() == ClassKey::Union)
                letter = 0;
            else if (c->key() == ClassKey::Struct)
                letter = 1;
            text(letters.substr(letter, 1));
        } else {
            text("$$Y");
        }
        name(named);
        return;
    }
    case TemplateArgumentKind::Expression:
    case TemplateArgumentKind::DependentTemplate:
    case TemplateArgumentKind::Pack:
        break;
    }
    refuse("msvc.template",
           "a dependent template argument in a Microsoft name");
}

/* (as a signed number of 64 bits, a wider one of its own width: an unsigned
   type's greatest values are negative) */
void MicrosoftMangler::number_of(Type of, ConstantValue held)
{
    FundamentalType representation = of.representation();
    bool is_signed = context.is_signed(representation);
    auto value = static_cast<common::Int128>(static_cast<int64_t>(held.low));
    unsigned width = context.width(representation);
    if (has_two_words(representation))
        value = context.integer_of(held, representation);
    else if (width < 64 && !is_signed)
        value &= (common::Int128{1} << width) - 1;
    auto magnitude = static_cast<common::UInt128>(value);
    if (value < 0)
        magnitude = 0 - magnitude;
    number(magnitude, value < 0);
}

/* (the model keeps a float as the double of its value) */
void MicrosoftMangler::floating(Type of, ConstantValue held)
{
    FundamentalType which = of.unqualified().fundamental_type();
    if (which == FundamentalType::Float) {
        text("A");
        number(common::float_of_kept(held.low));
        return;
    }
    std::array<uint8_t, 16> bytes{};
    uint64_t bits = held.low;
    if (which == FundamentalType::Float16) {
        text("V");
        context.write_floating(held, which, bytes.data());
        bits = static_cast<uint64_t>(bytes[0] | bytes[1] << 8);
    } else if (which == FundamentalType::Bfloat16) {
        text("W");
        context.write_floating(held, which, bytes.data());
        bits = static_cast<uint64_t>(bytes[0] | bytes[1] << 8);
    } else {
        /* (long double is double) */
        text("B");
        if (which == FundamentalType::LongDouble) {
            context.write_floating(held, which, bytes.data());
            memcpy(&bits, bytes.data(), sizeof bits);
        }
    }
    number(bits);
}

/* [msvc.template]: $, for a parameter of a deduced type M and the type,
   and the value */
void MicrosoftMangler::value_argument(Type of, ConstantValue held,
                                      const TemplateParameter &parameter,
                                      bool in_function)
{
    Type written = context.bound_type(parameter.type);
    if (is_object_value(of)) {
        Variable object =
            *context
                 .declaration(
                     ConstantAddress::from_value(held.low).declaration())
                 .as_variable();
        text("$");
        object_value(of, *object.parameter_object(), 1, true);
        return;
    }
    auto member = of.as_member_pointer();
    text("$");
    if (member && !held.low && !in_function) {
        null_member_pointer(*member, false);
        return;
    }
    if (written.is_placeholder() || written.is_decltype_auto()) {
        text("M");
        type(of, Qualified::Drop);
    }
    if (member && !held.low) {
        null_member_pointer(*member, true);
        return;
    }
    if (of.is_floating_point()) {
        floating(of, held);
        return;
    }
    if (member) {
        member_address(*member, context.member_of_value(held.low));
        return;
    }
    bool pointer = of.as_reference() || (of.as_pointer() && held.low);
    if (pointer) {
        address(ConstantAddress::from_value(held.low), of);
        return;
    }
    text("0");
    if (of.representation() == FundamentalType::None ||
        of.fundamental_type() == FundamentalType::StdNullptrT)
        number(held.low);
    else
        number_of(of, held);
}

/* 1? and what has the address: a function or a whole variable (an array by
   its first element) */
void MicrosoftMangler::address(ConstantAddress address, Type of)
{
    Declaration named = context.declaration(address.declaration());
    bool whole =
        !address.offset() && !address.is_past_end() && !address.union_path();
    if (auto variable = named.as_variable(); variable && whole) {
        Type referred = of.without_reference();
        if (auto pointer = of.as_pointer())
            referred = pointer->pointee();
        Type object = variable->type().without_reference();
        auto array = object.as_array();
        if (array && of.as_pointer() && !referred.as_array())
            object = array->element();
        whole = context.unqualified(object) == context.unqualified(referred) ||
                referred.is_array_of_unknown_bound() ||
                object.is_array_of_unknown_bound();
    }
    if (!whole) {
        refuse("msvc.template",
               "the address of a subobject in a Microsoft name");
        return;
    }
    if (auto object = named.as_variable();
        object && object->parameter_object()) {
        text("1");
        parameter_object(*object);
        return;
    }
    /* (cl's: the object's type is the predeclared __s_GUID) */
    if (auto guid = named.symbol_attributes().guid) {
        text("1?");
        source_name(*guid);
        text("@3U");
        source_name("__s_GUID");
        text("@B");
        return;
    }
    text("1?");
    name(named);
    if (auto function = named.as_function())
        function_encoding(*function, true);
    else
        variable_encoding(*named.as_variable());
}

/* [msvc.template]: of a class of the single or multiple inheritance model;
   the wider models and a virtual function are refused */
void MicrosoftMangler::member_address(MemberPointerType of, Declaration member)
{
    Class c = *of.class_type().as_class();
    if (auto data = member.as_data_member(); data && !c.has_virtual_bases()) {
        text("0");
        number(data->offset());
        return;
    }
    auto function = member.as_function();
    if (!function || c.has_virtual_bases() || function->is_virtual()) {
        refuse("msvc.template", "this pointer to member in a Microsoft name");
        return;
    }
    bool multiple = context.multiple_inheritance_model(c);
    if (multiple)
        text("H?");
    else
        text("1?");
    name(*function);
    function_encoding(*function, true);
    if (multiple)
        number(0);
}

/* (a function template's argument is one number, whatever the class) */
void MicrosoftMangler::null_member_pointer(MemberPointerType of,
                                           bool in_function)
{
    Class c = *of.class_type().as_class();
    bool complete = Type::of_class(c).is_complete();
    bool virtual_ = complete && c.has_virtual_bases();
    bool one_number = complete && !virtual_;
    if (!of.to_function()) {
        /* (-1, but where a class has its virtual table pointer at 0, or
           other numbers tell) */
        bool zero = !one_number || c.is_polymorphic();
        if (one_number || in_function)
            text("0");
        else if (virtual_)
            text("F");
        else
            text("G");
        if (zero)
            number(0);
        else
            number(1, true);
        if (one_number || in_function)
            return;
        if (!virtual_)
            number(0);
        number(1, true);
        return;
    }
    if (in_function ||
        (one_number && !Context::multiple_inheritance_model(c))) {
        text("0A@");
        return;
    }
    if (one_number) {
        text("H");
        number(0);
    } else if (virtual_) {
        text("I");
        number(0);
        number(0);
    } else {
        text("J");
        number(0);
        number(0);
        number(1, true);
    }
}

/* [msvc.template]: a scalar in an object of class type */
void MicrosoftMangler::scalar_value(Type of, ConstantValue held, bool typed)
{
    if (typed)
        type(of, Qualified::Escape);
    if (of.is_floating_point()) {
        floating(of, held);
        return;
    }
    if (auto member = of.as_member_pointer()) {
        if (!held.low) {
            text("N");
            return;
        }
        Declaration named = context.member_of_value(held.low);
        auto function = named.as_function();
        if (function && !function->is_virtual()) {
            text("E?");
            name(named);
            function_encoding(*function, true);
            return;
        }
        if (!named.as_data_member()) {
            refuse("msvc.template",
                   "a pointer to a virtual function in a Microsoft name");
            return;
        }
        text("8");
        scopes(named);
        text("@");
        unqualified_name(named);
        text("@");
        return;
    }
    if (of.as_reference() || (of.as_pointer() && held.low)) {
        ConstantAddress address = ConstantAddress::from_value(held.low);
        if (address.offset() || address.is_past_end() || address.union_path()) {
            refuse("msvc.template",
                   "the address of a subobject in a Microsoft name");
            return;
        }
        text("E");
        decorated(context.declaration(address.declaration()));
        return;
    }
    text("0");
    if (of.representation() == FundamentalType::None ||
        of.fundamental_type() == FundamentalType::StdNullptrT)
        number(held.low);
    else
        number_of(of, held);
}

void MicrosoftMangler::element_values(Type element, Type of,
                                      Specialization values, uint32_t first)
{
    text("3");
    type(element, Qualified::Escape);
    OwnedArray<ObjectElement> elements;
    uint32_t next = first;
    ObjectElements(values, elements).walk(of, next);
    for (const ObjectElement &e : elements) {
        object_value(e.type, values, e.first, false);
        text("@");
    }
    text("@");
}

void MicrosoftMangler::object_value(Type of, Specialization values,
                                    uint32_t first, bool typed)
{
    if (auto array = of.as_array()) {
        element_values(array->element(), of, values, first);
        return;
    }
    if (!is_object_value(of)) {
        scalar_value(of, values.argument_value(first), typed);
        return;
    }
    auto c = of.as_class();
    bool union_ = c && c->key() == ClassKey::Union;
    if (union_)
        text("7");
    else
        text("2");
    type(of, Qualified::Escape);
    if (auto vector = of.as_vector()) {
        element_values(vector->element(), of, values, first);
        text("@");
        return;
    }
    OwnedArray<ObjectElement> elements;
    uint32_t next = first;
    ObjectElements(values, elements).walk(of, next);
    for (const ObjectElement &e : elements) {
        if (e.designated)
            source_name(*e.designated);
        object_value(e.type, values, e.first, c && !union_ && !e.base);
    }
    text("@");
}

void MicrosoftMangler::parameter_object(Variable object)
{
    text("??__N");
    object_value(object.type().unqualified(), *object.parameter_object(), 1,
                 true);
    text("@");
}

} // namespace cplusplus::sema2

} // extern "C++"
