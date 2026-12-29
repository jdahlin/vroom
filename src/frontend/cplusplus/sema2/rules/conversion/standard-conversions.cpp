/*
 * standard-conversions.cpp: [conv] Standard conversions: [conv.rank],
 * [conv.prom], [conv.integral], [conv.bool].
 */
module;

#include <array>

module cplusplus;

import :internal;
import :rules_overload;
import :rules_template;
import :rules_conversion;
import :context;

extern "C++" {

namespace cplusplus::sema2
{

/* the rank of the standard type of `width` bits (LP64's) */
static unsigned standard_rank(unsigned width)
{
    switch (width) {
    case 8:
        return 1;
    case 16:
        return 2;
    case 32:
        return 3;
    case 64:
        return 4;
    default:
        return 6;
    }
}

static unsigned keyword_rank(FundamentalType type)
{
    switch (type) {
    case FundamentalType::Bool:
        return 0;
    case FundamentalType::Char:
    case FundamentalType::SignedChar:
    case FundamentalType::UnsignedChar:
    case FundamentalType::Char8T:
        return 1;
    case FundamentalType::ShortInt:
    case FundamentalType::UnsignedShortInt:
        return 2;
    case FundamentalType::Int:
    case FundamentalType::UnsignedInt:
        return 3;
    case FundamentalType::LongInt:
    case FundamentalType::UnsignedLongInt:
        return 4;
    case FundamentalType::LongLongInt:
    case FundamentalType::UnsignedLongLongInt:
        return 5;
    case FundamentalType::Int128:
    case FundamentalType::UnsignedInt128:
        return 6;
    default:
        return 3;
    }
}

/* [conv.rank]/1: "Every integer type has an integer conversion rank":
   /1.3 "The rank of long long int shall be greater than the rank of long
   int, which shall be greater than the rank of int, which shall be
   greater than the rank of short int, which shall be greater than the
   rank of signed char"; /1.4 an unsigned type's rank is its signed
   type's; /1.6 char, signed char and unsigned char (and char8_t, whose
   underlying type is unsigned char, /1.8) share one; /1.9 bool's is the
   lowest.  /1.7 an extended type's rank relative to a standard one of
   the same width is implementation-defined, and wider is greater (/1.1):
   __int128 above long long ([impl.clang]).  char16_t, char32_t and
   wchar_t have their underlying types' (/1.8): their promotions are
   decided by width, /2, so their rank is asked only against int's */
unsigned integer_rank(FundamentalType type)
{
    /* [ext:clang_bit_int] (C23 6.3.1.1): by width: below the standard type
       of its width, above the narrower ones */
    if (is_bit_int(type)) {
        unsigned width = bit_int_width(type);
        unsigned above = 128;
        for (unsigned limit : {8u, 16u, 32u, 64u}) {
            if (width <= limit) {
                above = limit;
                break;
            }
        }
        return standard_rank(above) * 1000 - 500 + width;
    }
    return 1000 * keyword_rank(type);
}

FundamentalType ConversionRules::promoted(Expression prvalue) const
{
    FundamentalType type = prvalue.type().fundamental_type();
    /* [ext:clang_bit_int]: a _BitInt is promoted to no other type */
    if (is_bit_int(type))
        return type;
    /* [conv.prom]/5: "A prvalue for an integral bit-field can be converted
       to a prvalue of type int if int can represent all the values of the
       bit-field; otherwise, it can be converted to unsigned int if
       unsigned int can represent all the values of the bit-field" (bool's
       is /6's).
       [impl.clang]: not of a conditional of bit-fields, which clang does not
       take for one here */
    if (prvalue.kind() == ExpressionKind::LvalueToRvalue &&
        prvalue.type().is_integral() && type != FundamentalType::Bool)
        if (auto field = designated_bit_field(prvalue.operand())) {
            unsigned width = field->bit_width();
            unsigned int_width = context.width(FundamentalType::Int);
            if (width < int_width ||
                (width == int_width && context.is_signed(type)))
                return FundamentalType::Int;
            if (width == int_width)
                return FundamentalType::UnsignedInt;
        }
    return promoted(type);
}

FundamentalType ConversionRules::promoted(FundamentalType type) const
{
    switch (type) {
    /* [conv.prom]/6: "A prvalue of type bool can be converted to a
       prvalue of type int, with false becoming zero and true becoming
       one" */
    case FundamentalType::Bool:
        return FundamentalType::Int;
    /* [conv.prom]/2: "A prvalue of type char16_t, char32_t, or wchar_t
       ([basic.fundamental]) can be converted to a prvalue of the first of
       the following types that can represent all the values of its
       underlying type: int, unsigned int, long int, unsigned long int,
       long long int, or unsigned long long int" */
    case FundamentalType::Char16T:
    case FundamentalType::Char32T:
    case FundamentalType::WcharT: {
        static constexpr std::array order = {
            FundamentalType::Int,         FundamentalType::UnsignedInt,
            FundamentalType::LongInt,     FundamentalType::UnsignedLongInt,
            FundamentalType::LongLongInt, FundamentalType::UnsignedLongLongInt,
        };
        unsigned width = context.width(type);
        bool is_signed = context.is_signed(type);
        for (FundamentalType candidate : order) {
            unsigned w = context.width(candidate);
            bool s = context.is_signed(candidate);
            /* (a signed type holds a type of its width and signedness, an
               unsigned one only of fewer bits; an unsigned type holds an
               unsigned one of its width, never a signed one) */
            if ((s && is_signed && w >= width) ||
                (s && !is_signed && w > width) ||
                (!s && !is_signed && w >= width))
                return candidate;
        }
        return type;
    }
    default:
        break;
    }
    /* [conv.prom]/1: "A prvalue of an integer type other than bool,
       char16_t, char32_t, or wchar_t whose integer conversion rank
       ([conv.rank]) is less than the rank of int can be converted to a prvalue of type int if
       int can represent all the values of the source type; otherwise, the
       source prvalue can be converted to a prvalue of type unsigned int"
       (a bit-field's, /5, and an enumeration's, /3-/4: neither is in the
       model yet) */
    if (is_bit_int(type) ||
        integer_rank(type) >= integer_rank(FundamentalType::Int))
        return type;
    unsigned width = context.width(type);
    unsigned int_width = context.width(FundamentalType::Int);
    if (width < int_width || (context.is_signed(type) && width == int_width))
        return FundamentalType::Int;
    return FundamentalType::UnsignedInt;
}

/* [conv.qual]/3: a prvalue of the pointer (or pointer to member) type
   `from` converts to `to` when their cv-combined type is `to`: at each
   level below the top cv-qualifiers are added only, and where one is
   added, or the bound of an array level is dropped, every level between it
   and the top is const; the types below are the same */
Optional<bool> qualification_convertible(Type from, Type to)
{
    bool const_above = true;
    for (;;) {
        auto from_pointer = from.as_pointer();
        auto to_pointer = to.as_pointer();
        auto from_member = from.as_member_pointer();
        auto to_member = to.as_member_pointer();
        if (from_pointer && to_pointer) {
            from = from_pointer->pointee();
            to = to_pointer->pointee();
        } else if (from_member && to_member &&
                   from_member->class_type() == to_member->class_type()) {
            from = from_member->member_type();
            to = to_member->member_type();
        } else {
            break;
        }
        /* (an array's cv-qualifiers are its elements', compared below) */
        for (;;) {
            auto a = from.as_array();
            auto b = to.as_array();
            if (!a || !b)
                break;
            if (from == to)
                return true;
            /* [ext:clang_vla]: run-time bounds are the same ones written
               once */
            if (a->is_variable() || b->is_variable()) {
                if (!a->is_variable() || !b->is_variable() ||
                    !(a->variable_bound() == b->variable_bound()))
                    return false;
                from = a->element();
                to = b->element();
                continue;
            }
            if (a->has_dependent_bound() || b->has_dependent_bound())
                return none_value;
            if (b->has_bound() && (!a->has_bound() || a->bound() != b->bound()))
                return false;
            if (a->has_bound() != b->has_bound() && !const_above)
                return false;
            from = a->element();
            to = b->element();
        }
        if (from.as_array() || to.as_array())
            return false;
        CvQualifiers cv1 = from.qualifiers();
        CvQualifiers cv2 = to.qualifiers();
        /* [ext:gnu_restrict]: __restrict converts as the others do */
        if (!cv1.within(cv2) || (cv1.restrict_ && !cv2.restrict_))
            return false;
        bool added = cv1.const_ != cv2.const_ ||
                     cv1.volatile_ != cv2.volatile_ ||
                     cv1.restrict_ != cv2.restrict_;
        if (added && !const_above)
            return false;
        const_above = const_above && cv2.const_;
    }
    /* (a pointer against the array a reference parameter is bound to) */
    if (from.as_array() || to.as_array())
        return from == to;
    return from.unqualified() == to.unqualified();
}

/* the standard conversions of a prvalue of enumeration type, or to one:
   [conv.prom]/3, /4 "A prvalue of an unscoped enumeration type whose
   underlying type is not fixed can be converted to a prvalue of the first
   of the following types that can represent all the values of the
   enumeration"; "A prvalue of an unscoped enumeration type whose
   underlying type is fixed ([dcl.enum]) can be converted to a prvalue of
   its underlying type.  Moreover, if integral promotion can be applied to
   its underlying type, a prvalue of an unscoped enumeration type whose
   underlying type is fixed can also be converted to a prvalue of the
   promoted underlying type."  (the type it promotes to is the
   enumeration's, found when it was declared or completed);
   [conv.integral]/1: "A prvalue of an integer type can be converted to a
   prvalue of another integer type.  A prvalue of an unscoped enumeration
   type can be converted to a prvalue of an integer type."; [conv.bool]/1,
   [conv.fpint]/2 of an unscoped enumeration likewise.  No standard
   conversion makes an enumeration of another type, nor converts a scoped
   enumeration ([dcl.enum]/10) */
static Optional<ConversionKind> enumeration_kind(Type source, Type destination)
{
    if (source == destination)
        return ConversionKind::Identity;
    auto from = source.as_enumeration();
    if (!from || from->is_scoped() || destination.is_enumeration())
        return none_value;
    FundamentalType to = destination.fundamental_type();
    /* [conv.prom]/4 first: to a fixed underlying type, bool too, is a
       promotion, not [conv.bool]'s conversion */
    if (from->has_fixed_underlying_type() && to == from->underlying_type())
        return ConversionKind::IntegralPromotion;
    if (to == FundamentalType::Bool)
        return ConversionKind::Boolean;
    if (destination.is_floating_point())
        return ConversionKind::FloatingIntegral;
    if (!destination.is_integral())
        return none_value;
    /* [conv.prom]/4: to the underlying type of a fixed one, or to the type
       it promotes to */
    if (to == from->promotion_type() ||
        (from->has_fixed_underlying_type() && to == from->underlying_type()))
        return ConversionKind::IntegralPromotion;
    return ConversionKind::Integral;
}

Expression ConversionRules::promote_enumeration(Expression prvalue)
{
    auto enumeration = prvalue.type().unqualified().as_enumeration();
    if (!enumeration || enumeration->is_scoped())
        return prvalue;
    return new (context) ConversionExpression(
        prvalue, Type::fundamental(enumeration->promotion_type()),
        ConversionKind::IntegralPromotion);
}

Optional<ConversionKind> ConversionRules::complex_kind(Type source,
                                                       Type destination) const
{
    auto from = source.as_complex();
    auto to = destination.as_complex();
    if (from && destination.fundamental_type() == FundamentalType::Bool)
        return ConversionKind::Boolean;
    Type part = source;
    if (from)
        part = from->part();
    else if (!source.is_arithmetic() && !source.is_unscoped_enumeration())
        return none_value;
    if (!to) {
        if (!destination.is_arithmetic())
            return none_value;
        return ConversionKind::ComplexToReal;
    }
    if (!from)
        return ConversionKind::RealToComplex;
    Type other = to->part();
    if (part == other)
        return ConversionKind::Identity;
    /* [impl.clang]: a promotion of the elements is one of the complex */
    if ((part.fundamental_type() == FundamentalType::Float &&
         other.fundamental_type() == FundamentalType::Double) ||
        (part.is_integral() && other.is_integral() &&
         promoted(part.fundamental_type()) == other.fundamental_type()))
        return ConversionKind::ComplexPromotion;
    return ConversionKind::ComplexConversion;
}

Analysed<Expression> ConversionRules::to_complex(Expression prvalue, Type to)
{
    to = to.unqualified();
    Type source = prvalue.type().unqualified();
    Optional<ConversionKind> kind = complex_kind(source, to);
    if (source == to)
        return prvalue;
    /* (a real value is converted to the parts' type first) */
    if (*kind == ConversionKind::RealToComplex) {
        auto part = arithmetic(prvalue, to.as_complex()->part());
        if (!part)
            return part.failure();
        prvalue = **part;
    }
    return Expression(new (context) ConversionExpression(prvalue, to, *kind));
}

Analysed<Optional<ConversionKind>>
ConversionRules::arithmetic_kind(Expression value, Type destination)
{
    Type source = value.type().unqualified();
    destination = destination.unqualified();
    /* [impl.clang]: a prvalue of an _Atomic type converts to nothing */
    if (source.as_atomic())
        return Optional<ConversionKind>();
    if (source.as_complex() || destination.as_complex()) {
        if (source == destination)
            return Optional<ConversionKind>(ConversionKind::Identity);
        return complex_kind(source, destination);
    }
    if (source.is_enumeration() || destination.is_enumeration())
        return enumeration_kind(source, destination);
    FundamentalType to = destination.fundamental_type();
    /* [conv.bool]/1: "A prvalue of arithmetic, unscoped enumeration,
       pointer, or pointer-to-member type can be converted to a prvalue of
       type bool.  A zero value, null pointer value, or null member pointer
       value is converted to false; any other value is converted to true"
       (std::nullptr_t's only by direct-initialization, which is not
       analysed yet) */
    FundamentalType from = source.fundamental_type();
    /* [ext:clang_float16]: no conversion between a __bf16 and a _Float16 or
       __fp16 (the usual arithmetic conversions make one) */
    if (source.is_floating_point() && destination.is_floating_point() &&
        is_half_format(from) && is_half_format(to) && from != to &&
        (from == FundamentalType::Bfloat16 || to == FundamentalType::Bfloat16))
        return Optional<ConversionKind>();
    if (to == FundamentalType::Bool &&
        (source.is_integral() || source.is_floating_point() ||
         source.as_pointer() || source.as_member_pointer() ||
         source.as_block_pointer()) &&
        !(source == destination))
        return Optional<ConversionKind>(ConversionKind::Boolean);
    if (source.is_floating_point() &&
        (destination.is_floating_point() || destination.is_integral())) {
        if (from == to)
            return Optional<ConversionKind>(ConversionKind::Identity);
        /* [conv.fpprom]/1: "A prvalue of type float can be converted to a
           prvalue of type double.  The value is unchanged."; [ext:clang_float16]
           of __fp16 to float */
        if ((from == FundamentalType::Float && to == FundamentalType::Double) ||
            (from == FundamentalType::Fp16 && to == FundamentalType::Float))
            return Optional<ConversionKind>(ConversionKind::FloatingPromotion);
        /* [conv.double]/1: "A prvalue of floating-point type can be
           converted to a prvalue of another floating-point type." */
        if (destination.is_floating_point())
            return Optional<ConversionKind>(ConversionKind::FloatingConversion);
        /* [conv.fpint]/1: "A prvalue of a floating-point type can be
           converted to a prvalue of an integer type." */
        return Optional<ConversionKind>(ConversionKind::FloatingIntegral);
    }
    /* [conv.fpint]/2: "A prvalue of an integer type or of an unscoped
       enumeration type can be converted to a prvalue of a floating-point
       type." */
    if (destination.is_floating_point() && source.is_integral())
        return Optional<ConversionKind>(ConversionKind::FloatingIntegral);
    if (!source.is_integral() || !destination.is_integral())
        return Optional<ConversionKind>();
    if (from == to)
        return Optional<ConversionKind>(ConversionKind::Identity);
    /* [conv.prom]: the conversion to the type the source promotes to is
       a promotion ([over.ics.scs]/3 ranks it apart); [conv.integral]/1:
       "A prvalue of an integer type can be converted to a prvalue of
       another integer type"; /2: "The conversions allowed as integral
       promotions are excluded from the set of integral conversions" */
    if (promoted(from) == to)
        return Optional<ConversionKind>(ConversionKind::IntegralPromotion);
    return Optional<ConversionKind>(ConversionKind::Integral);
}

Analysed<Optional<StandardConversion>>
ConversionRules::classify(Expression value, Type destination)
{
    auto kind = arithmetic_kind(value, destination);
    if (!kind)
        return kind.failure();
    if (!*kind)
        return Optional<StandardConversion>();
    StandardConversion classified{.operation = **kind,
                                  .rank = conversion_rank(**kind)};
    auto enumeration = value.type().unqualified().as_enumeration();
    classified.to_fixed_underlying =
        enumeration && classified.rank == ConversionRank::Promotion &&
        enumeration->has_fixed_underlying_type() &&
        destination.unqualified().fundamental_type() ==
            enumeration->underlying_type();
    return Optional<StandardConversion>(classified);
}

/* [conv.ptr]/1: a null pointer constant, or a glvalue of std::nullptr_t,
   whose value read ([conv.lval]/3.1) is one */
static bool reads_null(Expression value)
{
    return value.is_null_pointer_constant() ||
           (!value.type().as_array() &&
            value.type().loaded_type() ==
                Type::fundamental(FundamentalType::StdNullptrT));
}

Analysed<Optional<StandardConversion>>
ConversionRules::classify_pointer(Expression value, Type source,
                                  Type destination)
{
    destination = destination.unqualified();
    StandardConversion classified;
    /* [conv.ptr]/1: "A null pointer constant can be converted to a pointer
       type; the result is the null pointer value of that type" */
    if (reads_null(value)) {
        classified.operation = ConversionKind::NullPointer;
        classified.rank = conversion_rank(classified.operation);
        return Optional<StandardConversion>(classified);
    }
    auto from = source.as_pointer();
    auto to = destination.as_pointer();
    if (from && to && source.changes_width(destination))
        return context.not_yet(value.where(),
                               "ext:microsoft_calling_convention",
                               "a conversion of a __ptr32 pointer");
    /* [ext:clang_blocks]: a block pointer to a pointer to void */
    if (to && source.as_block_pointer() && to->pointee().is_void()) {
        classified.operation = ConversionKind::PointerToVoid;
        classified.rank = conversion_rank(classified.operation);
        return Optional<StandardConversion>(classified);
    }
    if (!from || !to)
        return Optional<StandardConversion>();
    if (source.unqualified() == destination)
        return Optional<StandardConversion>(classified);
    /* [conv.qual]/3: a qualification conversion: Qualification
       Adjustment, of Exact Match rank */
    Optional<bool> qualified = qualification_convertible(source, destination);
    if (!qualified)
        return context.not_yet(value.where(), "conv.qual",
                               "a qualification conversion through an array");
    ConversionKind kind = ConversionKind::Identity;
    Type from_pointee = from->pointee();
    Type to_pointee = to->pointee();
    auto function = from_pointee.as_function_type();
    if (*qualified) {
        kind = ConversionKind::Qualification;
    } else if (function && function->is_noexcept() &&
               context.pointer_to_throwing(*function) == destination) {
        /* [conv.fctptr]/1: "A prvalue of type "pointer to noexcept
           function" can be converted to a prvalue of type "pointer to
           function".  The result is a pointer to the function." */
        kind = ConversionKind::FunctionPointer;
    } else if (to_pointee.is_void() && !function) {
        /* [conv.ptr]/2: "A prvalue of type "pointer to cv T", where T is
           an object type, can be converted to a prvalue of type "pointer
           to cv void"", then [conv.qual] may add cv-qualifiers */
        CvQualifiers cv1 = from_pointee.qualifiers();
        CvQualifiers cv2 = to_pointee.qualifiers();
        if (!cv1.within(cv2))
            return Optional<StandardConversion>();
        kind = ConversionKind::PointerToVoid;
        classified.qualification_after = !(cv1 == cv2);
    } else if (from_pointee.as_class() && to_pointee.as_class()) {
        /* [conv.ptr]/3: "A prvalue of type "pointer to cv D", where D is a
           complete class type, can be converted to a prvalue of type
           "pointer to cv B", where B is a base class of D.  If B is an
           inaccessible or ambiguous base class of D, a program that
           necessitates this conversion is ill-formed.": a conversion for
           ranking; InitializationRules::base_conversion judges the one
           a program necessitates */
        Class derived = *from_pointee.as_class();
        Class base = *to_pointee.as_class();
        CvQualifiers cv1 = from_pointee.qualifiers();
        CvQualifiers cv2 = to_pointee.qualifiers();
        if (!cv1.within(cv2) || !derived.derives_from(base))
            return Optional<StandardConversion>();
        kind = ConversionKind::DerivedToBase;
        classified.qualification_after = !(cv1 == cv2);
    } else {
        return Optional<StandardConversion>();
    }
    classified.operation = kind;
    classified.rank = conversion_rank(kind);
    return Optional<StandardConversion>(classified);
}

/* [conv.mem]/1: "A null pointer constant can be converted to a pointer to
   member type; the result is the null member pointer value of that type";
   /2: "A prvalue of type "pointer to member of B of type cv T", where B is
   a class type, can be converted to a prvalue of type "pointer to member
   of D of type cv T", where D is a complete class derived from B" (an
   inaccessible, ambiguous or virtual base makes the program ill-formed
   that needs it: InitializationRules::member_base_conversion) */
Analysed<Optional<StandardConversion>>
ConversionRules::classify_member_pointer(Expression value, Type source,
                                         Type destination)
{
    destination = destination.unqualified();
    source = source.unqualified();
    StandardConversion classified;
    if (reads_null(value)) {
        classified.operation = ConversionKind::NullPointer;
        classified.rank = conversion_rank(classified.operation);
        return Optional<StandardConversion>(classified);
    }
    auto from = source.as_member_pointer();
    auto to = destination.as_member_pointer();
    if (!from || !to)
        return Optional<StandardConversion>();
    if (source == destination)
        return Optional<StandardConversion>(classified);
    /* (the class changed first, then what [conv.qual] and [conv.fctptr]
       may adjust) */
    ConversionKind kind = ConversionKind::Identity;
    if (!(from->class_type() == to->class_type())) {
        auto base = from->class_type().as_class();
        auto derived = to->class_type().as_class();
        if (base && derived)
            if (Checked made =
                    TemplateRules(context).complete(to->class_type());
                !made)
                return made.failure();
        if (!base || !derived || !derived->derives_from(*base))
            return Optional<StandardConversion>();
        kind = ConversionKind::MemberOfBase;
        source =
            context.member_pointer_to(to->class_type(), from->member_type());
    }
    bool adjusted = !(source == destination);
    if (adjusted) {
        Optional<bool> qualified =
            qualification_convertible(source, destination);
        if (!qualified)
            return context.not_yet(value.where(), "conv.qual",
                                   "a qualification conversion through an "
                                   "array");
        ConversionKind adjustment = ConversionKind::Qualification;
        if (!*qualified) {
            /* [conv.fctptr]/1: "A prvalue of type "pointer to member of
               type noexcept function" can be converted to a prvalue of
               type "pointer to member of type function"." */
            auto function = from->member_type().as_function_type();
            if (!function || !function->is_noexcept() ||
                !(context.pointer_to_throwing(*function) ==
                  context.pointer_to(to->member_type())))
                return Optional<StandardConversion>();
            adjustment = ConversionKind::FunctionPointer;
        }
        if (kind == ConversionKind::Identity)
            kind = adjustment;
    }
    classified.operation = kind;
    classified.rank = conversion_rank(kind);
    classified.qualification_after =
        adjusted && kind == ConversionKind::MemberOfBase;
    return Optional<StandardConversion>(classified);
}

Analysed<Optional<Expression>> ConversionRules::arithmetic(Expression value,
                                                           Type destination)
{
    bool to_atomic = destination.as_atomic() && !value.type().as_atomic();
    if (to_atomic)
        destination = destination.atomic_value();
    auto kind = arithmetic_kind(value, destination);
    if (!kind)
        return kind.failure();
    if (!*kind)
        return Optional<Expression>();
    auto converted =
        apply(value, destination, {.operation = **kind, .to_atomic = false});
    if (!converted)
        return converted.failure();
    if (to_atomic)
        return Optional<Expression>(new (context) ConversionExpression(
            *converted, context.atomic_of(destination),
            ConversionKind::ToAtomic));
    return Optional<Expression>(*converted);
}

Analysed<Expression> ConversionRules::apply(Expression prvalue,
                                            Type destination,
                                            StandardConversion classified)
{
    if (classified.to_atomic) {
        classified.to_atomic = false;
        auto converted = apply(prvalue, destination.atomic_value(), classified);
        if (!converted)
            return converted;
        return Expression(new (context) ConversionExpression(
            *converted, destination.unqualified(), ConversionKind::ToAtomic));
    }
    if (classified.operation == ConversionKind::Identity)
        return prvalue;
    if (classified.operation == ConversionKind::RealToComplex)
        return to_complex(prvalue, destination);
    if (classified.operation == ConversionKind::ComplexToReal) {
        /* [impl.clang]: ranked as a conversion, and no implicit one is
           permitted; where only its validity is asked it is one */
        if (!context.is_trapping())
            return context.ill_formed(
                prvalue.where(), "ext:gnu_complex",
                "implicit conversion from '{}' to '{}' is not permitted in "
                "C++",
                prvalue.type(), destination);
        prvalue = new (context) ConversionExpression(
            prvalue, prvalue.type().as_complex()->part().unqualified(),
            ConversionKind::ComplexToReal);
        auto real = arithmetic(prvalue, destination);
        if (!real)
            return real.failure();
        return **real;
    }
    /* (the scalar is converted to the lanes' type first) */
    if (classified.operation == ConversionKind::VectorSplat) {
        auto lane = arithmetic(prvalue, destination.as_vector()->element());
        if (!lane)
            return lane.failure();
        if (!*lane)
            return context.not_yet(prvalue.where(), "ext:clang_ext_vector_type",
                                   "a vector of this scalar");
        prvalue = **lane;
    }
    return new (context) ConversionExpression(
        prvalue, destination.unqualified(), classified.operation);
}

/* [over.ics.scs]/3: "If that sequence contains a Conversion, the sequence
   has Conversion rank; otherwise, if it contains a Promotion, the
   sequence has Promotion rank; otherwise, the sequence has Exact Match
   rank."  (Of the model's types a sequence makes one conversion of the
   second or third group: its rank is that conversion's.) */
Analysed<Optional<StandardConversion>>
ConversionRules::sequence(Expression value, Type destination)
{
    destination = destination.unqualified();
    /* the Lvalue Transformations ([conv.array], [conv.func]); [conv.lval]
       drops the cv-qualifiers of a non-class type */
    Type from = value.type();
    if (auto array = from.as_array())
        from = context.pointer_to(array->element());
    else if (value.is_prvalue())
        from = from.unqualified();
    else
        from = from.loaded_type();
    if (from.as_function_type())
        from = context.pointer_to(value.type());
    if (from == destination)
        return Optional<StandardConversion>(StandardConversion{});
    if (writable_string(value, destination))
        return Optional<StandardConversion>(
            StandardConversion{.operation = ConversionKind::Qualification,
                               .rank = ConversionRank::Conversion,
                               .writable_string = true});
    /* [impl.clang]: a prvalue of an _Atomic type converts to nothing; to
       one the value converts as to T, ranked as that, a promotion as a
       conversion */
    if (from.as_atomic())
        return Optional<StandardConversion>();
    if (auto atomic = destination.as_atomic()) {
        auto inner = sequence(value, atomic->value());
        if (!inner || !*inner)
            return inner;
        StandardConversion classified = **inner;
        if (classified.rank == ConversionRank::Promotion)
            classified.rank = ConversionRank::Conversion;
        classified.to_atomic = true;
        return Optional<StandardConversion>(classified);
    }
    if (from.as_vector() || destination.as_vector())
        return vector_sequence(from, destination);
    if (from.as_complex() || destination.as_complex())
        return classify(value, destination);
    if ((from.is_arithmetic() || from.is_enumeration()) &&
        (destination.is_arithmetic() || destination.is_enumeration()))
        return classify(value, destination);
    if (destination == Type::fundamental(FundamentalType::Bool)) {
        /* [conv.bool]/1: "A prvalue of arithmetic, unscoped enumeration,
           pointer, or pointer-to-member type can be converted to a prvalue
           of type bool."  std::nullptr_t converts to bool only in a
           direct-initialization ([dcl.init]/17.8) */
        if (!from.as_pointer() && !from.as_member_pointer() &&
            !from.as_block_pointer())
            return Optional<StandardConversion>();
        return Optional<StandardConversion>(
            StandardConversion{.operation = ConversionKind::Boolean,
                               .rank = conversion_rank(ConversionKind::Boolean),
                               .pointer_to_bool = true});
    }
    if (destination == Type::fundamental(FundamentalType::StdNullptrT)) {
        /* [conv.ptr]/1: "A null pointer constant of integral type can be
           converted to a prvalue of type std::nullptr_t." */
        if (!value.is_null_pointer_constant())
            return Optional<StandardConversion>();
        return Optional<StandardConversion>(StandardConversion{
            .operation = ConversionKind::NullPointer,
            .rank = conversion_rank(ConversionKind::NullPointer)});
    }
    if (destination.as_pointer())
        return classify_pointer(value, from, destination);
    if (destination.as_member_pointer())
        return classify_member_pointer(value, from, destination);
    /* [ext:clang_blocks]: a null pointer constant, or a block pointer of
       its type */
    if (destination.as_block_pointer()) {
        ConversionKind kind = ConversionKind::Identity;
        if (reads_null(value))
            kind = ConversionKind::NullPointer;
        else if (!(from.unqualified() == destination.unqualified()))
            return Optional<StandardConversion>();
        return Optional<StandardConversion>(StandardConversion{
            .operation = kind, .rank = conversion_rank(kind)});
    }
    return Optional<StandardConversion>();
}

/* [impl.clang]: a vector converts to another of its size, its bytes
   (Context::vector_bits_convert), a scalar to an extended vector, in every
   lane; nothing else converts to a vector, nor a vector to anything else */
Optional<StandardConversion> ConversionRules::vector_sequence(Type from,
                                                              Type destination)
{
    auto x = from.as_vector();
    auto y = destination.as_vector();
    StandardConversion classified;
    if (x && y) {
        if (!context.vector_bits_convert(from, destination))
            return none_value;
        classified.operation = ConversionKind::VectorBits;
        classified.compatible_vectors = x->is_extended() != y->is_extended() &&
                                        x->element() == y->element() &&
                                        x->lanes() == y->lanes();
    } else if (y && y->is_extended() &&
               (from.is_arithmetic() || from.is_unscoped_enumeration())) {
        classified.operation = ConversionKind::VectorSplat;
    } else {
        return none_value;
    }
    classified.rank = conversion_rank(classified.operation);
    return classified;
}

Expression ConversionRules::promote_half(Expression prvalue)
{
    if (prvalue.type().fundamental_type() != FundamentalType::Fp16)
        return prvalue;
    return new (context)
        ConversionExpression(prvalue, Type::fundamental(FundamentalType::Float),
                             ConversionKind::FloatingPromotion);
}

Analysed<Expression> ConversionRules::promote(Expression prvalue)
{
    prvalue = promote_enumeration(prvalue);
    Type source = prvalue.type().unqualified();
    /* [expr.call]/12: "If the argument has ... a floating-point type that
       is subject to the floating-point promotion ([conv.fpprom]), the
       value of the argument is converted to the promoted type before the
       call" (float alone is: another floating-point type is passed as it
       is; [ext:clang_float16]: an __fp16 as a double) */
    if (source.fundamental_type() == FundamentalType::Float ||
        source.fundamental_type() == FundamentalType::Fp16)
        return new (context) ConversionExpression(
            prvalue, Type::fundamental(FundamentalType::Double),
            ConversionKind::FloatingPromotion);
    if (!source.is_integral())
        return prvalue;
    FundamentalType to = promoted(prvalue);
    if (to == source.fundamental_type())
        return prvalue;
    return new (context) ConversionExpression(
        prvalue, Type::fundamental(to), ConversionKind::IntegralPromotion);
}

} // namespace cplusplus::sema2

} // extern "C++"
