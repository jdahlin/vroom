/*
 * microsoft-types.cpp: types in Microsoft's decorated names
 * ([msvc.fundamental], [msvc.named], [msvc.cv], microsoft-mangling.h).
 */
module;

#include <array>
#include <stddef.h>
#include <stdint.h>
#include <string_view>

module cplusplus;

import :internal;
import :lower;

extern "C++" {

namespace cplusplus::sema
{

/* [msvc.cv]: A to D by const and volatile, of what a pointer to member
   designates Q to T */
void MicrosoftMangler::qualifiers(CvQualifiers cv, bool member)
{
    std::string_view letters = "ABCD";
    if (member)
        letters = "QRST";
    letters.remove_prefix(size_t{cv.const_} | size_t{cv.volatile_} << 1);
    text({letters.data(), 1});
}

/* [msvc.cv]: a pointer's letter, by its own const and volatile */
void MicrosoftMangler::pointer_letter(CvQualifiers cv)
{
    std::string_view letters = "PQRS";
    letters.remove_prefix(size_t{cv.const_} | size_t{cv.volatile_} << 1);
    text({letters.data(), 1});
}

/* E of a 64-bit pointer (none before a function or of a __ptr32 one), I of a restrict one, F
   where __unaligned is */
void MicrosoftMangler::pointer_extension(CvQualifiers cv,
                                         Optional<Type> pointee)
{
    if (!pointee ||
        (!pointee->as_function_type() &&
         pointee->element_type().qualifiers().space != CvQualifiers::narrow))
        text("E");
    if (cv.restrict_)
        text("I");
    if (cv.unaligned_ || (pointee && pointee->qualifiers().unaligned_))
        text("F");
}

/* in an address space of [ext:clang_address_space], not __ptr32's */
static bool is_apart(CvQualifiers cv)
{
    return cv.space && cv.space != CvQualifiers::narrow;
}

/* [impl.clang]: what a pointer into an address space points to is a template
   of clang's own, of the space's number and the type */
void MicrosoftMangler::address_space_type(Type pointee)
{
    OwnedBuffer made;
    {
        Restore<common::Buffer *> apart(out, made.get());
        Restore<References> own(references, References{});
        text("?$");
        source_name("_AS");
        text("$0");
        number(pointee.element_type().qualifiers().space - 1U);
        type(pointee, Qualified::Escape);
    }
    text("A");
    artificial_type("U", {made.data(), made.size()}, true);
}

void MicrosoftMangler::number(common::UInt128 magnitude, bool negative)
{
    if (negative)
        text("?");
    if (magnitude == 0) {
        text("A@");
        return;
    }
    if (magnitude <= 10) {
        print(out, static_cast<char>('0' + static_cast<int>(magnitude) - 1));
        return;
    }
    std::array<char, 32> digits{};
    size_t count = 0;
    for (; magnitude != 0; magnitude >>= 4)
        digits[digits.size() - ++count] =
            static_cast<char>('A' + static_cast<int>(magnitude & 15));
    print(out,
          Text{.data = digits.data() + digits.size() - count, .length = count},
          '@');
}

void MicrosoftMangler::type(Type written, Qualified qualified)
{
    CvQualifiers cv = written.qualifiers();
    if (auto array = written.as_array()) {
        if (qualified == Qualified::Keep)
            text("A");
        else if (qualified != Qualified::Drop)
            text("$$B");
        array_type(*array);
        return;
    }
    auto function = written.as_function_type();
    if (function && qualified == Qualified::Keep) {
        text("6");
        function_type(*function);
        return;
    }
    bool pointer = written.as_pointer() || written.as_reference() ||
                   written.as_member_pointer() || written.as_block_pointer();
    bool qualified_value = !pointer && (cv.const_ || cv.volatile_);
    /* [ext:clang_address_space], [impl.clang] */
    bool escaped = qualified_value || (!pointer && is_apart(cv));
    bool named =
        written.as_class() || written.is_enumeration() || written.as_vector();
    if (qualified == Qualified::Keep) {
        qualifiers(cv, false);
    } else if (qualified == Qualified::Escape && escaped) {
        text("$$C");
        qualifiers(cv, false);
    } else if (qualified == Qualified::Result && (qualified_value || named)) {
        text("?");
        qualifiers(cv, false);
    }
    if (auto c = written.as_class())
        class_type(*c);
    else if (auto enumeration = written.as_enumeration())
        class_type(*enumeration);
    else if (written.fundamental_type() != FundamentalType::None)
        fundamental_type(written.fundamental_type());
    else
        compound_type(written);
}

/* [msvc.named] */
void MicrosoftMangler::class_type(Declaration named)
{
    if (named.as_enumeration()) {
        text("W4");
    } else {
        /* (one nothing instantiated: its template's) */
        Class of = *named.as_class();
        if (auto made = of.specialization();
            made && !Type::of_class(of).is_complete())
            if (auto pattern = made->of().pattern())
                if (auto written = pattern->as_class())
                    of = *written;
        switch (of.key()) {
        case ClassKey::Union:
            text("T");
            break;
        case ClassKey::Struct:
            text("U");
            break;
        case ClassKey::Class:
            text("V");
            break;
        }
    }
    name(named);
}

void MicrosoftMangler::artificial_type(std::string_view letter,
                                       std::string_view name, bool in_clang)
{
    text(letter);
    source_name(name);
    if (in_clang)
        source_name("__clang");
    text("@");
}

/* [msvc.fundamental] */
void MicrosoftMangler::fundamental_type(FundamentalType of)
{
    if (is_bit_int(of)) {
        OwnedBuffer made;
        {
            Restore<common::Buffer *> apart(out, made.get());
            Restore<References> own(references, References{});
            if (context.is_signed(of))
                text("?$_BitInt@$0");
            else
                text("?$_UBitInt@$0");
            number(bit_int_width(of));
        }
        artificial_type("U", {made.data(), made.size()}, true);
        return;
    }
    std::string_view code;
    switch (of) {
    case FundamentalType::Void:
        code = "X";
        break;
    case FundamentalType::SignedChar:
        code = "C";
        break;
    case FundamentalType::Char:
        code = "D";
        break;
    case FundamentalType::UnsignedChar:
        code = "E";
        break;
    case FundamentalType::ShortInt:
        code = "F";
        break;
    case FundamentalType::UnsignedShortInt:
        code = "G";
        break;
    case FundamentalType::Int:
        code = "H";
        break;
    case FundamentalType::UnsignedInt:
        code = "I";
        break;
    case FundamentalType::LongInt:
        code = "J";
        break;
    case FundamentalType::UnsignedLongInt:
        code = "K";
        break;
    case FundamentalType::Float:
        code = "M";
        break;
    case FundamentalType::Double:
        code = "N";
        break;
    case FundamentalType::LongDouble:
        code = "O";
        break;
    case FundamentalType::LongLongInt:
        code = "_J";
        break;
    case FundamentalType::UnsignedLongLongInt:
        code = "_K";
        break;
    case FundamentalType::Int128:
        code = "_L";
        break;
    case FundamentalType::UnsignedInt128:
        code = "_M";
        break;
    case FundamentalType::Bool:
        code = "_N";
        break;
    case FundamentalType::Char8T:
        code = "_Q";
        break;
    case FundamentalType::Char16T:
        code = "_S";
        break;
    case FundamentalType::Char32T:
        code = "_U";
        break;
    case FundamentalType::WcharT:
        code = "_W";
        break;
    case FundamentalType::StdNullptrT:
        code = "$$T";
        break;
    case FundamentalType::Float16:
        artificial_type("U", "_Float16", true);
        return;
    case FundamentalType::Fp16:
        artificial_type("U", "_Half", true);
        return;
    case FundamentalType::Bfloat16:
        artificial_type("U", "__bf16", true);
        return;
    /* (Windows' va_list is a char *) */
    case FundamentalType::BuiltinVaList:
        code = "PEAD";
        break;
    case FundamentalType::None:
    case FundamentalType::BitPreciseInt:
    case FundamentalType::UnsignedBitPreciseInt:
    case FundamentalType::Float128:
    case FundamentalType::BuiltinVaListTag:
    case FundamentalType::Externref:
    case FundamentalType::SveInt8:
    case FundamentalType::SveInt16:
    case FundamentalType::SveInt32:
    case FundamentalType::SveInt64:
    case FundamentalType::SveUint8:
    case FundamentalType::SveUint16:
    case FundamentalType::SveUint32:
    case FundamentalType::SveUint64:
    case FundamentalType::SveFloat16:
    case FundamentalType::SveFloat32:
    case FundamentalType::SveFloat64:
    case FundamentalType::SveBfloat16:
    case FundamentalType::SveMfloat8:
    case FundamentalType::SveBool:
    case FundamentalType::SveCount:
    case FundamentalType::SveUint8x2:
    case FundamentalType::Count:
        break;
    }
    if (code.empty())
        refuse("msvc.fundamental", "this fundamental type in a Microsoft name");
    text(code);
}

void MicrosoftMangler::compound_type(Type written)
{
    CvQualifiers cv = written.qualifiers();
    if (auto pointer = written.as_pointer()) {
        Type pointee = pointer->pointee();
        pointer_letter(cv);
        pointer_extension(cv, pointee);
        if (!pointee.as_function_type() &&
            is_apart(pointee.element_type().qualifiers()))
            address_space_type(pointee);
        else
            type(pointee, Qualified::Keep);
        return;
    }
    if (auto reference = written.as_reference()) {
        if (reference->is_lvalue())
            text("A");
        else
            text("$$Q");
        pointer_extension(cv, reference->referred());
        type(reference->referred(), Qualified::Keep);
        return;
    }
    if (auto member = written.as_member_pointer()) {
        Type designated = member->member_type();
        pointer_letter(cv);
        pointer_extension(cv, designated);
        if (auto function = designated.as_function_type()) {
            text("8");
            name(*member->class_type().as_class());
            function_type(*function, true);
            return;
        }
        qualifiers(designated.qualifiers(), true);
        name(*member->class_type().as_class());
        type(designated, Qualified::Drop);
        return;
    }
    if (auto block = written.as_block_pointer()) {
        pointer_letter(cv);
        text("_E");
        function_type(*block->as_function_type());
        return;
    }
    if (auto function = written.as_function_type()) {
        bool member = function->qualifiers().of_object();
        if (member)
            text("$$A8@@");
        else
            text("$$A6");
        function_type(*function, member);
        return;
    }
    if (auto vector = written.as_vector()) {
        vector_type(*vector);
        return;
    }
    /* [ext:gnu_complex], [ext:clang_atomic]: templates of clang's own */
    Optional<Type> element;
    std::string_view of = "_Complex";
    if (auto complex = written.as_complex())
        element = complex->part();
    if (auto atomic = written.as_atomic()) {
        element = atomic->value();
        of = "_Atomic";
    }
    if (!element) {
        refuse("msvc.named", "this type in a Microsoft name");
        return;
    }
    OwnedBuffer made;
    {
        Restore<common::Buffer *> apart(out, made.get());
        Restore<References> own(references, References{});
        text("?$");
        source_name(of);
        type(*element, Qualified::Escape);
    }
    artificial_type("U", {made.data(), made.size()}, true);
}

/* [msvc.cv]: Y, the number of dimensions, each, and the element */
void MicrosoftMangler::array_type(ArrayType array)
{
    uint32_t dimensions = 0;
    Type element = array.type();
    for (auto of = element.as_array(); of; of = element.as_array()) {
        if (of->is_variable() || of->has_dependent_bound()) {
            refuse("msvc.cv", "an array of variable bound in a Microsoft name");
            return;
        }
        dimensions++;
        element = of->element();
    }
    text("Y");
    number(dimensions);
    Type inner = array.type();
    for (auto of = inner.as_array(); of; of = inner.as_array()) {
        if (of->has_bound())
            number(of->bound());
        else
            number(0);
        inner = of->element();
    }
    type(element, Qualified::Escape);
}

/* [msvc.named]: the types of Intel's vectors by their names, another a
   template of clang's */
void MicrosoftMangler::vector_type(VectorType vector)
{
    Type element = vector.element().unqualified();
    FundamentalType of = element.fundamental_type();
    uint64_t bits = context.layout(vector.type())->size * 8;
    OwnedBuffer made;
    if (!vector.is_extended() && (bits == 64 || bits >= 128)) {
        if (bits == 64 && of == FundamentalType::LongLongInt) {
            artificial_type("T", "__m64", false);
            return;
        }
        print(made.get(), "__m", bits);
        std::string_view letter = "T";
        bool intel = bits >= 128;
        if (of == FundamentalType::LongLongInt) {
            print(made.get(), 'i');
        } else if (of == FundamentalType::Double) {
            print(made.get(), 'd');
            letter = "U";
        } else if (of != FundamentalType::Float) {
            intel = false;
        }
        if (intel) {
            artificial_type(letter, {made.data(), made.size()}, false);
            return;
        }
        made.get()->n = 0;
    }
    {
        Restore<common::Buffer *> apart(out, made.get());
        Restore<References> own(references, References{});
        text("?$");
        source_name("__vector");
        type(element, Qualified::Escape);
        text("$0");
        number(vector.lanes());
    }
    artificial_type("T", {made.data(), made.size()}, true);
}

/* [msvc.function]: a function type, `member` with the qualifiers of the
   object it is called on */
void MicrosoftMangler::function_type(FunctionType function, bool member,
                                     Optional<Type> declared)
{
    FunctionQualifiers of = function.qualifiers();
    if (context.written_apart(function))
        refuse("msvc.function",
               "a function type whose parameter is written as an array or a "
               "cv-qualified pointer in a Microsoft name");
    if (member)
        this_qualifiers(of);
    convention(of.convention);
    Type returned = function.return_type();
    if (returned.is_void())
        returned = returned.unqualified();
    if (declared && declared->has_placeholder())
        placeholder_return(*declared, returned, Qualified::Result);
    else
        type(returned, Qualified::Result);
    if (function.parameter_types().empty() && !of.variadic) {
        text("X");
    } else {
        for (Type p : function.parameter_types())
            parameter(p, ParameterAdjustment::None);
        if (of.variadic)
            text("Z");
        else
            text("@");
    }
    if (function.is_noexcept())
        text("_E");
    else
        text("Z");
}

} // namespace cplusplus::sema

} // extern "C++"
