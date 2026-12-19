/*
 * cast-expression.cpp: [expr.cast] Explicit type conversion (cast notation).
 *
 *     cast-expression:
 *         unary-expression
 *         ( type-id ) cast-expression
 */
#include "common/int128.h"
#include <array>
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"
#include "frontend/cplusplus/sema/class.h"
#include "frontend/cplusplus/sema/enum.h"

namespace cplusplus
{

/*
 * [expr.cast]/4: "The conversions performed by
 *
 *   - a const_cast ([expr.const.cast]),
 *   - a static_cast ([expr.static.cast]),
 *   - a static_cast followed by a const_cast,
 *   - a reinterpret_cast ([expr.reinterpret.cast]), or
 *   - a reinterpret_cast followed by a const_cast,
 *
 * can be performed using the cast notation of explicit type conversion."
 * "If a conversion can be interpreted in more than one of the ways listed
 * above, the interpretation that appears first in the list is used".  One
 * function has the rules of all of them, kinds (cast_kinds) the casts it
 * may use: the cast notation's, or one named cast's.  Analysis has:
 *
 *   - to cv void, [expr.static.cast]/6;
 *   - to a class, [expr.static.cast]/4: "T t(E);", a direct-initialization
 *     (class_direct_initialization, as T(E));
 *   - from a class to another type, [expr.static.cast]/4 by a conversion
 *     function ([dcl.init]/17.7, conversion_function_call);
 *   - between arithmetic types, [expr.static.cast]/4 (an implicit
 *     conversion) and /10;
 *   - the other implicit conversions ([expr.static.cast]/4: "An expression
 *     E can be explicitly converted to a type T if there is an implicit
 *     conversion sequence from E to T"): a null pointer constant to a
 *     pointer, a pointer to bool, a pointer to a pointer by [conv.ptr]/2,
 *     [conv.qual] or [conv.fctptr] (a pointer to a noexcept function to
 *     a pointer to function);
 *   - between pointers otherwise, pointer_conversion;
 *   - to a reference, reference_cast;
 *   - a pointer to an integral type, [expr.reinterpret.cast]/4: "A pointer
 *     can be explicitly converted to any integral type large enough to
 *     hold all values of its type";
 *   - an integral type to a pointer, [expr.reinterpret.cast]/5: "A value
 *     of integral type or enumeration type can be explicitly converted to
 *     a pointer."
 *
 * No cast converts between a pointer and a floating type: ill-formed.
 * The address is the same in each of them, the integers' mapping being
 * the implementation's ([expr.reinterpret.cast]/4 "The mapping function is
 * implementation-defined"): the target's pointer's bits.
 */
static constexpr char cast_rule[] =
    "the cast notation performs the conversions of a const_cast, a "
    "static_cast, or a reinterpret_cast, and those followed by a "
    "const_cast";

/* the rule a conversion none of the casts in kinds performs breaks: a
   named cast's "No other conversion" sentence ([expr.static.cast]/5,
   [expr.const.cast]/1, [expr.reinterpret.cast]/1) */
static const char *cast_rule_of(SemanticAnalysis::CastKinds kinds,
                                const char *&label)
{
    if (kinds == SemanticAnalysis::CastKind::Static) {
        label = "expr.static.cast";
        return "no other conversion shall be performed explicitly using a "
               "static_cast";
    }
    if (kinds == SemanticAnalysis::CastKind::Const) {
        label = "expr.const.cast";
        return "no other conversion shall be performed explicitly using "
               "const_cast";
    }
    if (kinds == SemanticAnalysis::CastKind::Reinterpret) {
        label = "expr.reinterpret.cast";
        return "no other conversion can be performed explicitly using "
               "reinterpret_cast";
    }
    label = "expr.cast";
    return cast_rule;
}

AnalysisResult SemanticAnalysis::no_cast(SyntaxRef at, CastKinds kinds)
{
    const char *label = "";
    const char *rule = cast_rule_of(kinds, label);
    /* [impl.clang] Microsoft's mode has casts of its own (a static_cast
       between pointers to functions and to objects) */
    if (tokens.files.behavior.microsoft_extensions)
        return not_supported_because(
            at, label, "an invalid cast under Microsoft extensions");
    return ill_formed(at, rule, label);
}

AnalysisResult SemanticAnalysis::explicit_conversion(SyntaxRef at,
                                                     QualifiedType to,
                                                     ExpressionMeaning &m,
                                                     CastKinds kinds)
{
    const struct Type target = type_table[to.unqualified()];
    bool by_static = kinds.has(CastKind::Static);
    /* [impl.vcc] a pointer to a closure that captures by
       reference as a pointer to void or to characters */
    if (target.kind == Type::Kind::Pointer &&
        type_table[m.type.unqualified()].kind == Type::Kind::Pointer) {
        const struct Type &to_object = type_table[target.operand.unqualified()];
        const struct Type &from_object =
            type_table[type_table[m.type.unqualified()].operand.unqualified()];
        bool raw = to_object.kind == Type::Kind::Fundamental &&
                   (to_object.fundamental == FundamentalType::Void ||
                    to_object.fundamental == FundamentalType::Char ||
                    to_object.fundamental == FundamentalType::SignedChar ||
                    to_object.fundamental == FundamentalType::UnsignedChar ||
                    to_object.fundamental == FundamentalType::Char8T);
        if (raw && from_object.kind == Type::Kind::ClassType &&
            keeps_reference_closure(class_of(from_object.entity)))
            lambda_escapes(at.first_token(), "cast");
    }
    if (!(target.kind == Type::Kind::Fundamental &&
          target.fundamental == FundamentalType::Void) &&
        binary128_conversion(m.type, to))
        return not_supported_because(at, "ext.gnu",
                                     "a cast involving __float128");
    if (target.kind == Type::Kind::LvalueReference ||
        target.kind == Type::Kind::RvalueReference)
        return reference_cast(at, to, m, kinds);
    /* ([expr.static.cast]/6: to cv void, any operand, a vector's too:
       the rules below are not for it) */
    bool to_void = target.kind == Type::Kind::Fundamental &&
                   target.fundamental == FundamentalType::Void;
    if (kinds.any(CastKind::Static | CastKind::Reinterpret) && !to_void &&
        (is_vector_kind(target.kind) ||
         is_vector_kind(type_table[m.type.unqualified()].kind))) {
        /* [ext:gnu_vector_size] a vector to a vector or to a scalar of the
           same size, or a scalar to a vector: the same bits (clang: "invalid
           conversion between vector type and ... of different size") */
        if (is_vector_kind(target.kind) &&
            type_table[m.type.unqualified()].kind == Type::Kind::ClassType) {
            /* [expr.static.cast]/4: as direct-initialization, by a
               conversion function */
            VTRY(conversion,
                 conversion_function_call(at, m, to, true).result());
        }
        VTRY(r, operand_value(at, m));
        const struct Type &from_type = type_table[m.type.unqualified()];
        bool scalar_from = is_arithmetic(m.type);
        bool scalar_to = is_arithmetic(to);
        if (is_vector_kind(target.kind) && !is_vector_kind(from_type.kind) &&
            !scalar_from)
            return not_supported_because(at, "ext.gnu",
                                         "a cast to a vector from an operand "
                                         "that is not vector or scalar");
        /* [ext:clang_ext_vector_type] a static_cast between ext vectors
           of different types is not allowed (a C-style or
           reinterpret_cast reinterprets the bits) */
        if (target.kind == Type::Kind::ExtVector &&
            from_type.kind == Type::Kind::ExtVector &&
            !kinds.has(CastKind::Reinterpret) &&
            to.unqualified() != m.type.unqualified())
            return ill_formed(at,
                              "a static_cast between ext vector types of "
                              "different types is not allowed",
                              "ext.clang");
        if (is_vector_kind(from_type.kind) && !is_vector_kind(target.kind) &&
            !scalar_to)
            return not_supported_because(
                at, "ext.gnu",
                "a cast from a vector to a type that is not vector or scalar");
        if (target.kind == Type::Kind::ExtVector && scalar_from) {
            /* [ext:clang_ext_vector_type] the scalar in every element, not
               its bits */
            if (!kinds.has(CastKind::Static) ||
                fundamental_of(m.type) == FundamentalType::Bool)
                return not_supported_because(
                    at, "ext.clang",
                    "a cast of a scalar to an ext_vector_type");
            return vector_splat(at, m, to);
        }
        if (size_of_type(m.type) != size_of_type(to))
            return ill_formed(at,
                              "invalid conversion between vector type and a "
                              "type of different size",
                              "ext.gnu");
        m.evaluation = Constness::Unknown;
        m.beyond_integral_constant = true;
        m.zero_literal = false;
        m.category = ValueCategory::Prvalue;
        m.type = QualifiedType::make(to.unqualified(), cv_none);
        converted(m, ConversionKind::VectorCast);
        return AnalysisResult::WellFormed;
    }
    if (m.type.unqualified() == to.unqualified() && binary128_or_complex(to)) {
        /* [ext:gnu_float128] a cast to the value's own type yields the
           value */
        VTRY(r, operand_value(at, m));
        m.type = QualifiedType::make(to.unqualified(), cv_none);
        return AnalysisResult::WellFormed;
    }
    if (target.kind == Type::Kind::Fundamental &&
        target.fundamental == FundamentalType::Void) {
        if (!by_static)
            return no_cast(at, kinds);
        /* [expr.static.cast]/6: "Any expression can be explicitly converted
           to type cv void, in which case it becomes a discarded-value
           expression." */
        Constness evaluation = m.evaluation;
        /* (an operand without a constant value, a class prvalue's, may
           still be evaluated: the evaluator decides) */
        if (evaluation == Constness::NotConstant && m.node)
            evaluation = Constness::Unknown;
        bool beyond = m.beyond_integral_constant;
        SemanticIndex operand = m.node;
        m = ExpressionMeaning();
        m.type = QualifiedType::make(to.unqualified(), cv_none);
        m.evaluation = evaluation;
        m.beyond_integral_constant = beyond;
        m.node = operand;
        converted(m, ConversionKind::ToVoid);
        return AnalysisResult::WellFormed;
    }
    if (target.kind == Type::Kind::ClassType) {
        if (!by_static)
            return no_cast(at, kinds);
        /* [expr.static.cast]/4: "if overload resolution for a
           direct-initialization of an object or reference of type T from
           E would find at least one viable function, T t(E); for some
           invented temporary variable t and then using the temporary
           variable as the result of the conversion" */
        OwnedArray<ExpressionMeaning> arguments;
        arguments.append(m);
        return class_direct_initialization(at, class_of(target.entity),
                                           arguments, m);
    }
    if (type_table[m.type.unqualified()].kind == Type::Kind::ClassType) {
        if (!by_static)
            return no_cast(at, kinds);
        if (target.kind != Type::Kind::Fundamental &&
            target.kind != Type::Kind::Pointer && !enumeration_of(to))
            return not_supported_because(
                at, "expr.static.cast",
                "a static_cast of a class operand to an unhandled type");
        /* [expr.static.cast]/4 with [dcl.init]/17.7: "the source type is a
           (possibly cv-qualified) class type, conversion functions are
           considered", then the second standard conversion sequence */
        VTRY_VALUE(converted, conversion_function_call(at, m, to, true));
        if (!converted)
            return no_cast(at, kinds);
        VTRY(r, operand_value(at, m));
        return implicit_conversion(at, m, to, true);
    }
    if (kinds == CastKind::Reinterpret &&
        m.type.unqualified() == to.unqualified() &&
        (is_integral(to) || enumeration_of(to) || is_pointer(to))) {
        /* [expr.reinterpret.cast]/2: "An expression of integral,
           enumeration, pointer, or pointer-to-member type can be explicitly
           converted to its own type; such a cast yields the value of its
           operand."  (A bit-field's value of its own type is not
           analysed.) */
        if (m.bit_field_width)
            return not_supported_because(
                at, "expr.reinterpret.cast",
                "a cast of a bit-field to its own type");
        AnalysisResult r = operand_value(at, m);
        if (r == AnalysisResult::WellFormed)
            m.type = QualifiedType::make(to.unqualified(), cv_none);
        return r;
    }
    if (target.kind == Type::Kind::Enumeration) {
        /* [expr.static.cast]/10: "A value of integral or enumeration type
           can be explicitly converted to a complete enumeration type. ...
           If the enumeration type does not have a fixed underlying type,
           the value is unchanged if the original value is within the
           range of the enumeration values ([dcl.enum]), and otherwise,
           the behavior is undefined.  A value of floating-point type can
           also be explicitly converted to an enumeration type.  The
           resulting value is the same as converting the original value to
           the underlying type of the enumeration ([conv.fpint]), and
           subsequently to the enumeration type." */
        auto enumeration = enumeration_of(to);
        auto declared = as_enumeration(to);
        if (!enumeration && declared && declared->known_incomplete())
            return ill_formed(at,
                              "a value can be explicitly converted only to a "
                              "complete enumeration type",
                              "expr.static.cast");
        if (!enumeration)
            return not_supported_because(
                at, "dcl.enum",
                "a cast to an enumeration type that is not known");
        VTRY(r, operand_value(at, m));
        if (m.type.unqualified() == to.unqualified())
            return AnalysisResult::WellFormed;
        if (type_table[m.type.unqualified()].kind == Type::Kind::Enumeration &&
            !enumeration_as_underlying(m))
            return not_supported_because(
                at, "dcl.enum",
                "a cast from an enumeration with no known underlying type");
        if (!is_arithmetic(m.type)) {
            if (fundamental_of(m.type) == FundamentalType::None &&
                !is_pointer(m.type))
                return not_supported_because(at, "expr.cast",
                                             "a cast to an enumeration from an "
                                             "operand of an unhandled type");
            return no_cast(at, kinds);
        }
        if (!by_static)
            return no_cast(at, kinds);
        /* [conv.fpint]/1: "The conversion truncates; that is, the
           fractional part is discarded.  The behavior is undefined if the
           truncated value cannot be represented in the destination type."
           bool is an integer type here, not [conv.bool]'s: 0.5 is false,
           2.5 has no value (clang 23; CWG1094 changes it later) */
        if (enumeration->underlying() == FundamentalType::Bool &&
            is_floating(m.type)) {
            convert_arithmetic(m, FundamentalType::LongLongInt);
            if (m.evaluation == Constness::Constant && m.value > 1)
                m.evaluation = Constness::NotConstant;
            convert_arithmetic(m, FundamentalType::Bool);
            /* in the tree as [conv.integral]'s, not [conv.bool]'s: the
               evaluator gives a value other than 0 or 1 none */
            if (m.node)
                m.node = semantics.with(m.node, [&](SemanticNode &changed) {
                    changed.op = static_cast<uint8_t>(ConversionKind::Integral);
                });
        }
        /* [expr.static.cast]/10: a value outside the range of the
           enumeration's values ([dcl.enum]/8) is undefined behavior, so
           no core constant expression ([expr.const]/5); the evaluator's
           conversion has the same rule for an operand known only there */
        FundamentalType from = fundamental_of(m.type);
        if (m.evaluation == Constness::Constant &&
            fundamental_type_is_integral(from)) {
            common::Int128 n =
                integer_value(tokens.files.behavior, from, m.value);
            if (!enumeration->holds(n))
                m.evaluation = Constness::NotConstant;
        }
        convert_arithmetic(m, enumeration->underlying());
        m.type = QualifiedType::make(to.unqualified(), cv_none);
        converted(m, ConversionKind::Integral);
        return AnalysisResult::WellFormed;
    }
    if (target.kind == Type::Kind::PointerToMember)
        return member_pointer_cast(at, to, m, kinds);
    if (target.kind == Type::Kind::BitInt) {
        if (!by_static)
            return no_cast(at, kinds);
        VTRY(r, operand_value(at, m));
        if (!is_integral(m.type))
            return not_supported_because(
                at, "expr.cast", "a cast to _BitInt from a non-integer");
        m.type = QualifiedType::make(to.unqualified(), cv_none);
        m.category = ValueCategory::Prvalue;
        m.evaluation = Constness::NotConstant;
        converted(m, ConversionKind::Integral);
        return AnalysisResult::WellFormed;
    }
    /* [ext:clang_matrix_type] a matrix is cast to a matrix of the same
       dimensions (the elements converted), and to nothing else; no other
       type is cast to one */
    bool from_matrix =
        type_table[m.type.unqualified()].kind == Type::Kind::Matrix;
    if (target.kind == Type::Kind::Matrix ||
        (from_matrix && (target.kind == Type::Kind::Fundamental ||
                         target.kind == Type::Kind::Pointer))) {
        VTRY(r, operand_value(at, m));
        const struct Type source = type_table[m.type.unqualified()];
        if (type_table[m.type.unqualified()].kind == Type::Kind::ClassType ||
            depends_on_template_parameter(m.type) ||
            depends_on_template_parameter(to))
            return not_supported_because(
                at, "ext.clang",
                "a cast with a dependent or class matrix operand");
        if (source.kind != Type::Kind::Matrix ||
            target.kind != Type::Kind::Matrix || source.bound != target.bound)
            return ill_formed(at,
                              "invalid conversion between a matrix type and "
                              "another type",
                              "ext.clang");
        m.evaluation = Constness::NotConstant;
        m.beyond_integral_constant = true;
        m.zero_literal = false;
        m.category = ValueCategory::Prvalue;
        m.type = QualifiedType::make(to.unqualified(), cv_none);
        converted(m, ConversionKind::VectorCast);
        return AnalysisResult::WellFormed;
    }
    if (target.kind != Type::Kind::Fundamental &&
        target.kind != Type::Kind::Pointer)
        return not_supported_because(at, "expr.cast",
                                     "a cast to a type that has no rules");
    VTRY(r, operand_value(at, m));
    if (is_member_pointer(m.type)) {
        /* [conv.bool]/1: "A prvalue of ... pointer-to-member type can be
           converted to a prvalue of type bool" (a static_cast,
           [expr.static.cast]/4); [expr.reinterpret.cast]/10's casts are
           not analysed */
        if (target.kind == Type::Kind::Fundamental &&
            target.fundamental == FundamentalType::Bool && by_static)
            return implicit_conversion(at, m, to, true);
        return not_supported_because(at, "expr.cast",
                                     "a cast of a member pointer to this type");
    }
    /* [expr.static.cast]/9: "A value of a scoped enumeration type can be
       explicitly converted to an integral type"; and to a floating-point
       type; an unscoped one converts so implicitly */
    if (target.kind == Type::Kind::Fundamental &&
        type_table[m.type.unqualified()].kind == Type::Kind::Enumeration) {
        if (!by_static)
            return no_cast(at, kinds);
        if (!enumeration_as_underlying(m))
            return not_supported_because(
                at, "dcl.enum",
                "a cast from an enumeration with no known underlying type");
    }
    if (is_arithmetic(to) && is_arithmetic(m.type)) {
        if (!by_static)
            return no_cast(at, kinds);
        convert_arithmetic(m, target.fundamental);
        return AnalysisResult::WellFormed;
    }
    FundamentalType from = fundamental_of(m.type);
    QualifiedType result = QualifiedType::make(to.unqualified(), cv_none);
    if (target.kind == Type::Kind::Pointer) {
        if (m.zero_literal && by_static)
            return implicit_conversion(at, m, to, true);
        if (from == FundamentalType::StdNullptrT) {
            /* [expr.reinterpret.cast]/9: "A null pointer constant of type
               std::nullptr_t cannot be converted to a pointer type" */
            if (!by_static)
                return no_cast(at, kinds);
            return implicit_conversion(at, m, to, true);
        }
        if (is_pointer(m.type))
            return pointer_conversion(at, to, m, kinds);
        /* [expr.reinterpret.cast]/5: "A value of integral type or enumeration
           type can be explicitly converted to a pointer." */
        if (is_integral(m.type) ||
            type_table[m.type.unqualified()].kind == Type::Kind::Enumeration) {
            if (!kinds.has(CastKind::Reinterpret))
                return no_cast(at, kinds);
            /* [expr.const]/5: "a reinterpret_cast" is not a core constant
               expression */
            m.type = result;
            m.evaluation = Constness::NotConstant;
            converted(m, ConversionKind::IntegralToPointer);
            return AnalysisResult::WellFormed;
        }
        if (from == FundamentalType::None)
            return not_supported_because(
                at, "expr.cast",
                "a cast to pointer from an operand of an unhandled type");
        return no_cast(at, kinds);
    }
    if (from == FundamentalType::StdNullptrT &&
        target.fundamental == FundamentalType::Bool && by_static)
        /* [conv.bool]/1: "For direct-initialization, a prvalue of type
           std::nullptr_t can be converted to a prvalue of type bool; the
           resulting value is false." */
        return implicit_conversion(at, m, to, true);
    const bool from_nullptr = from == FundamentalType::StdNullptrT;
    if (from == FundamentalType::StdNullptrT &&
        fundamental_type_is_integral(target.fundamental) &&
        kinds.has(CastKind::Reinterpret)) {
        /* [expr.reinterpret.cast]/4: "A value of type std::nullptr_t can be
           converted to an integral type; the conversion has the same
           meaning and validity as a conversion of (void*)0 to the integral
           type." */
        QualifiedType void_pointer = QualifiedType::make(
            type_table.pointer_to(QualifiedType::make(
                type_table.fundamental(FundamentalType::Void), cv_none)),
            cv_none);
        VTRY_SET(r, implicit_conversion(at, m, void_pointer, true));
    }
    if (is_pointer(m.type)) {
        FundamentalType t = target.fundamental;
        if (t == FundamentalType::Bool && by_static)
            return implicit_conversion(at, m, to, true);
        if (!fundamental_type_is_integral(t) ||
            !kinds.has(CastKind::Reinterpret))
            return no_cast(at, kinds);
        /* (the targets' pointers have 64 bits) */
        /* [impl.clang] on the Microsoft ABI's targets (x86_64-pc-windows-msvc)
           clang only warns, -Wpointer-to-int-cast "cast to smaller integer
           type"; elsewhere it is an error */
        /* [impl.clang] (clang keeps the width check for std::nullptr_t) */
        if (fundamental_type_width(tokens.files.behavior, t) < 64 &&
            (from_nullptr || !tokens.files.behavior.microsoft_abi))
            return ill_formed(at,
                              "a pointer can be explicitly converted to any "
                              "integral type large enough to hold all values "
                              "of its type",
                              "expr.reinterpret.cast");
        m.type = result;
        m.evaluation = Constness::NotConstant;
        converted(m, ConversionKind::PointerToIntegral);
        return AnalysisResult::WellFormed;
    }
    /* std::nullptr_t, the operands of other types: the implicit
       conversions, the rest not analysed yet */
    if (from == FundamentalType::None)
        return not_supported_because(
            at, "expr.cast", "a cast from an operand of an unhandled type");
    if (target.fundamental == FundamentalType::StdNullptrT && by_static)
        return implicit_conversion(at, m, to, true);
    return not_supported_because(
        at, "expr.cast", "a cast to a fundamental type that has no rules");
}

/*
 * To a pointer to member: the implicit conversions ([conv.mem], a static_cast
 * by [expr.static.cast]/4), and [expr.static.cast]/12: "A prvalue of type
 * "pointer to member of D of type cv1 T" can be converted to a prvalue of
 * type "pointer to member of B of type cv2 T", where D is a complete class
 * type and B is a base class ([class.derived]) of D, if cv2 is the same
 * cv-qualification as, or greater cv-qualification than, cv1. ... If no
 * valid standard conversion from "pointer to member of B of type T" to
 * "pointer to member of D of type T" exists ([conv.mem]), the program is
 * ill-formed.  The null member pointer value ([conv.mem]) is converted to
 * the null member pointer value of the destination type."  The const_casts
 * and reinterpret_casts of pointers to members are not analysed.
 */
AnalysisResult SemanticAnalysis::member_pointer_cast(SyntaxRef at,
                                                     QualifiedType to,
                                                     ExpressionMeaning &m,
                                                     CastKinds kinds)
{
    VTRY(r, operand_value(at, m));
    /* [expr.const.cast]/3: between similar types whose P_i are the same,
       the cv-qualifiers at any level changed: the value is kept */
    bool to_function =
        type_table[type_table[to.unqualified()].operand.unqualified()].kind ==
        Type::Kind::Function;
    if (kinds == CastKind::Const && to_function)
        return ill_formed(at,
                          "a const_cast converts to a reference, a pointer "
                          "to an object or a pointer to a data member",
                          "expr.const.cast");
    if (kinds.has(CastKind::Const) && !to_function &&
        type_table[m.type.unqualified()].kind == Type::Kind::PointerToMember &&
        similar(m.type, to)) {
        member_pointer_qualification(m, to);
        return AnalysisResult::WellFormed;
    }
    if (!kinds.has(CastKind::Static))
        return not_supported_because(
            at, "expr.cast",
            "a member pointer cast without static_cast semantics");
    const struct Type source = type_table[m.type.unqualified()];
    const struct Type target = type_table[to.unqualified()];
    if (source.kind != Type::Kind::PointerToMember ||
        m.type.unqualified() == to.unqualified() ||
        qualification_convertible(m.type, to))
        return implicit_conversion(at, m, to, true);
    const sema::Declared d = declared_of(source.entity),
                         b = declared_of(target.entity);
    if (source.operand.unqualified() != target.operand.unqualified() ||
        source.operand.cv().without(target.operand.cv()) || d == b ||
        entity_table[d].kind != Entity::Kind::ClassType ||
        entity_table[b].kind != Entity::Kind::ClassType)
        return not_supported_because(
            at, "expr.static.cast",
            "a member pointer cast that also changes the member type or cv");
    require_complete(b);
    require_complete(d);
    const sema::Class source_class = class_of(d), target_class = class_of(b);
    if (source_class.complete() && base_subobjects(source_class, b) == 0 &&
        target_class.complete() && base_subobjects(target_class, d)) {
        /* [conv.mem]/2; [expr.cast]/4: "a pointer to member of an
           unambiguous non-virtual base class type may be explicitly
           converted to ... a pointer to member of a derived class type"
           even if the base class is inaccessible */
        if (kinds == CastKind::Static)
            return implicit_conversion(at, m, to, true);
        if (base_subobjects(target_class, d) != 1 ||
            !nonvirtual_subobjects(target_class, source_class))
            return ill_formed(at,
                              "if B is an ambiguous or virtual base class of "
                              "D, or a base class of a virtual base class of "
                              "D, a program that necessitates this "
                              "conversion is ill-formed",
                              "conv.mem");
        r = member_pointer_along_path(
            at.first_token(), target_class, source_class,
            QualifiedType::make(type_table.pointer_to_member(b, source.operand),
                                cv_none),
            false, false, m);
        if (r == AnalysisResult::WellFormed)
            member_pointer_qualification(m, to);
        return r;
    }
    if (!source_class.complete() || !base_subobjects(source_class, b))
        return not_supported_because(at, "expr.static.cast",
                                     "a member pointer cast between classes "
                                     "not related as derived and base");
    if (base_subobjects(source_class, b) != 1 ||
        !nonvirtual_subobjects(source_class, target_class))
        return ill_formed(at,
                          "if no valid standard conversion from \"pointer to "
                          "member of B of type T\" to \"pointer to member of "
                          "D of type T\" exists, the program is ill-formed",
                          "expr.static.cast");
    /* [expr.cast]/4: "in performing a static_cast in the following
       situations the conversion is valid even if the base class is
       inaccessible" */
    return member_pointer_along_path(at.first_token(), source_class,
                                     target_class, to, true,
                                     kinds == CastKind::Static, m);
}

/*
 * Whether casting between pointer types (not similar ones) casts away
 * constness, [expr.const.cast]/7: the types are decomposed into their
 * levels (the pointee of the pointer, its pointee, ...) as far as both go;
 * the cast away constness is a level where the source has a cv-qualifier
 * the target lacks, or where they differ and a level above, below the
 * first, lacks const in the target ([conv.qual]/3).  Levels one type has
 * more of than the other are not compared ([impl.clang]: clang's rule).
 * A pointer to member against a pointer, and an array below the first
 * level, are not decomposed: *unknown is set.
 */
bool SemanticAnalysis::casts_away_constness(QualifiedType from,
                                            QualifiedType to,
                                            bool *unknown) const
{
    *unknown = false;
    bool const_above = true;
    bool first = true;
    for (;;) {
        QualifiedType a = type_table[from.unqualified()].operand;
        QualifiedType b = type_table[to.unqualified()].operand;
        Qualifiers cva = a.cv();
        Qualifiers cvb = b.cv();
        /* [basic.type.qualifier]/3: "An array type whose elements are
           cv-qualified is also considered to have the same
           cv-qualifications as its elements." */
        while (type_table[a.unqualified()].kind == Type::Kind::Array) {
            a = type_table[a.unqualified()].operand;
            cva |= a.cv();
            *unknown = *unknown || !first;
        }
        while (type_table[b.unqualified()].kind == Type::Kind::Array) {
            b = type_table[b.unqualified()].operand;
            cvb |= b.cv();
            *unknown = *unknown || !first;
        }
        if (cva.without(cvb))
            return true;
        if (cva != cvb && !const_above)
            return true;
        if (!cvb.has(cv_const))
            const_above = false;
        first = false;
        const struct Type ta = type_table[a.unqualified()];
        const struct Type tb = type_table[b.unqualified()];
        auto level = [](const struct Type &t) {
            return t.kind == Type::Kind::Pointer ||
                   t.kind == Type::Kind::PointerToMember;
        };
        if (ta.kind != tb.kind || !level(ta)) {
            /* what the other side lacks is not compared */
            if (ta.kind != tb.kind && level(ta) && level(tb))
                *unknown = true;
            return false;
        }
        from = a;
        to = b;
    }
}

/*
 * A pointer to a pointer by the casts in kinds ([expr.cast]/4's list, in
 * order):
 *
 *   - the static_casts that are implicit conversions: the same type,
 *     [conv.qual], [conv.ptr]/2's "pointer to cv void";
 *   - a const_cast, [expr.const.cast]/3: "For two similar types T1 and T2
 *     ([conv.qual]), a prvalue of type T1 may be explicitly converted to
 *     the type T2 using a const_cast";
 *   - between pointers to classes one derived from the other,
 *     class_pointer_cast;
 *   - [expr.static.cast]/13: "A prvalue of type "pointer to cv1 void" can
 *     be converted to a prvalue of type "pointer to cv2 T", where T is an
 *     object type and cv2 is the same cv-qualification as, or greater
 *     cv-qualification than, cv1", then a const_cast if cv2 is less;
 *   - a reinterpret_cast, then a const_cast: [expr.reinterpret.cast]/7
 *     "An object pointer can be explicitly converted to an object pointer
 *     of a different type", /6 "A function pointer can be explicitly
 *     converted to a function pointer of a different type", /8
 *     "Converting a function pointer to an object pointer type or vice
 *     versa is conditionally-supported" ([impl.clang]: supported, the
 *     same address).
 *
 * [expr.static.cast]/1: "The static_cast operator shall not cast away
 * constness", nor a reinterpret_cast ([expr.reinterpret.cast]/2): of a
 * pointer to a pointer, [expr.const.cast]/7, a pointee's cv-qualifier the
 * target's lacks; analysis has it for pointers to what is no pointer.
 * The last two are not core constant expressions ([expr.const]/5: "a
 * conversion from type cv void* to a pointer-to-object type", "a
 * reinterpret_cast").
 */
AnalysisResult SemanticAnalysis::pointer_conversion(SyntaxRef at,
                                                    QualifiedType to,
                                                    ExpressionMeaning &m,
                                                    CastKinds kinds)
{
    QualifiedType result = QualifiedType::make(to.unqualified(), cv_none);
    QualifiedType pointee = type_table[m.type.unqualified()].operand;
    QualifiedType target_pointee = type_table[to.unqualified()].operand;
    const struct Type fp = type_table[pointee.unqualified()];
    const struct Type tp = type_table[target_pointee.unqualified()];
    bool by_static = kinds.has(CastKind::Static);
    bool by_const = kinds.has(CastKind::Const);
    bool to_void = tp.kind == Type::Kind::Fundamental &&
                   tp.fundamental == FundamentalType::Void;
    bool from_void = fp.kind == Type::Kind::Fundamental &&
                     fp.fundamental == FundamentalType::Void;
    /* [basic.type.qualifier]/3: "An array type whose elements are
       cv-qualified is also considered to have the same cv-qualifications
       as its elements." */
    auto qualifiers = [&](QualifiedType t) {
        Qualifiers cv = t.cv();
        while (type_table[t.unqualified()].kind == Type::Kind::Array) {
            t = type_table[t.unqualified()].operand;
            cv |= t.cv();
        }
        return cv;
    };
    bool lesser =
        qualifiers(pointee).without(qualifiers(target_pointee)) != cv_none;
    if (by_static && (m.type.unqualified() == to.unqualified() ||
                      qualification_convertible(m.type, to) ||
                      function_pointer_convertible(m.type, to) ||
                      (to_void && is_object_pointer(m.type) && !lesser)))
        return implicit_conversion(at, m, to, true);
    /* [expr.const.cast]/9: "conversions between pointers to functions
       are not covered" */
    if (by_const && tp.kind != Type::Kind::Function && similar(m.type, to)) {
        if (m.type.unqualified() == to.unqualified())
            return AnalysisResult::WellFormed;
        m.type = result;
        converted(m, ConversionKind::QualificationCast);
        return AnalysisResult::WellFormed;
    }
    bool handled = false;
    AnalysisResult r = class_pointer_cast(at, to, m, kinds, handled);
    if (handled || r != AnalysisResult::WellFormed)
        return r;
    if (by_static && by_const && to_void && is_object_pointer(m.type)) {
        /* [expr.cast]/4: "a static_cast followed by a const_cast": to
           "pointer to cv void" with the pointee's cv-qualifiers
           ([conv.ptr]/2), then the qualification cast */
        QualifiedType via = QualifiedType::make(
            type_table.pointer_to(QualifiedType::make(
                target_pointee.unqualified(), pointee.cv())),
            cv_none);
        VTRY_SET(r, implicit_conversion(at, m, via, true));
        m.type = result;
        converted(m, ConversionKind::QualificationCast);
        return AnalysisResult::WellFormed;
    }
    bool to_object = tp.kind != Type::Kind::Function && !to_void;
    bool by_reinterpret = kinds.has(CastKind::Reinterpret);
    if (by_static && from_void && to_object && (!lesser || by_const))
        by_reinterpret = true;
    if (!by_reinterpret)
        return no_cast(at, kinds);
    if (lesser && !by_const)
        return ill_formed(at,
                          "the reinterpret_cast operator shall not cast away "
                          "constness",
                          "expr.reinterpret.cast");
    if (!by_const) {
        /* [expr.const.cast]/7 at the levels below the first */
        bool unknown = false;
        bool away = casts_away_constness(m.type, to, &unknown);
        if (away)
            return ill_formed(at,
                              "the reinterpret_cast operator shall not cast "
                              "away constness",
                              "expr.reinterpret.cast");
        if (unknown)
            return not_supported_because(
                at, "expr.const.cast",
                "a const_cast check of constness that could not be decided");
    }
    m.type = result;
    /* [expr.const]/5: "a reinterpret_cast", "a conversion from type cv
       void* to a pointer-to-object type" (which a later revision allows:
       not claimed) */
    if (from_void && by_static) {
        if (m.evaluation == Constness::Constant)
            m.evaluation = Constness::Unknown;
    } else {
        m.evaluation = Constness::NotConstant;
    }
    converted(m, ConversionKind::PointerCast);
    return AnalysisResult::WellFormed;
}

/*
 * Between pointers to classes, one a base of the other, the static_casts:
 * [conv.ptr]/3 (an implicit conversion, [expr.static.cast]/4) to a base,
 * [expr.static.cast]/11 to a derived class; each then a const_cast if the
 * target's pointee is less cv-qualified.  [expr.cast]/4: "in performing a
 * static_cast in the following situations the conversion is valid even if
 * the base class is inaccessible": the cast notation's here only on one
 * path of non-virtual bases.  handled is false for the other pointers.
 */
AnalysisResult SemanticAnalysis::class_pointer_cast(SyntaxRef at,
                                                    QualifiedType to,
                                                    ExpressionMeaning &m,
                                                    CastKinds kinds,
                                                    bool &handled)
{
    handled = false;
    QualifiedType pointee = type_table[m.type.unqualified()].operand;
    QualifiedType target_pointee = type_table[to.unqualified()].operand;
    const struct Type fp = type_table[pointee.unqualified()];
    const struct Type tp = type_table[target_pointee.unqualified()];
    if (fp.kind != Type::Kind::ClassType || tp.kind != Type::Kind::ClassType ||
        fp.entity == tp.entity || !kinds.has(CastKind::Static))
        return AnalysisResult::WellFormed;
    /* [expr.cast]/5: "If both the operand and destination types are class
       types and one or both are incomplete, it is unspecified whether the
       static_cast or the reinterpret_cast interpretation is used"
       ([impl.clang]: the reinterpret_cast's); a static_cast alone needs
       complete classes ([expr.static.cast]/11, [conv.ptr]/3) */
    const sema::Declared from_class = declared_of(fp.entity);
    const sema::Declared to_class = declared_of(tp.entity);
    require_complete(from_class);
    require_complete(to_class);
    /* a class whose definition was not analysed may derive from the
       other: no cast is ruled out */
    const auto both = std::to_array<sema::Declared>({from_class, to_class});
    for (sema::Declared c : both)
        if (entity_table[c].kind != Entity::Kind::ClassType) {
            handled = true;
            return not_supported_because(
                at, "expr.static.cast",
                "a cast of a class whose definition was not analysed");
        }
    if (!entity_table[from_class].details().size ||
        !entity_table[to_class].details().size)
        return AnalysisResult::WellFormed;
    bool ambiguous = false;
    const sema::Class tp_class = class_of(target_pointee);
    bool upward = static_cast<bool>(
        base_step(class_or_none(pointee), tp_class, ambiguous));
    bool to_derived =
        !upward && static_cast<bool>(base_step(class_or_none(target_pointee),
                                               class_of(pointee), ambiguous));
    if (!upward && !to_derived)
        return AnalysisResult::WellFormed;
    handled = true;
    const sema::Class fp_class = class_of(pointee);
    sema::Class derived = fp_class, base = tp_class;
    if (to_derived) {
        derived = tp_class;
        base = fp_class;
    }
    /* [expr.cast]/4.2: a pointer to a virtual base is the static_cast's
       too, converted as [conv.ptr]/3's (one that is a public virtual base:
       pointer_to_base checks access) */
    bool to_virtual = false;
    if (upward && kinds != CastKind::Static &&
        !single_nonvirtual_path(derived, base))
        to_virtual = base_subobjects(derived, base) == 1 &&
                     virtual_base_of(derived, base) &&
                     public_path_to(derived, base);
    /* [expr.cast]/4: "If a conversion can be interpreted in more than one
       of the ways listed above, the interpretation that appears first in
       the list is used, even if a cast resulting from that interpretation
       is ill-formed": base is a base class of derived, so the cast is the
       static_cast, ill-formed when base is ambiguous ([conv.ptr]/3) or,
       to the derived class, a virtual base or a base of one
       ([expr.static.cast]/11) */
    bool other_path = kinds != CastKind::Static && !to_virtual &&
                      !single_nonvirtual_path(derived, base);
    if (other_path && base_subobjects(derived, base) > 1)
        return ill_formed(at,
                          "if B is an ambiguous base class of D, a program "
                          "that necessitates this conversion is ill-formed",
                          "conv.ptr");
    if (other_path && to_derived)
        return ill_formed(at,
                          "if B is a virtual base class of D or a base class "
                          "of a virtual base class of D, the program is "
                          "ill-formed",
                          "expr.static.cast");
    if (other_path)
        return not_supported_because(at, "expr.cast",
                                     "a C-style or reinterpret cast along a "
                                     "virtual or ambiguous base path");
    bool lesser = pointee.cv().without(target_pointee.cv()) != cv_none;
    if (lesser && !kinds.has(CastKind::Const))
        return ill_formed(at,
                          "the static_cast operator shall not cast away "
                          "constness",
                          "expr.static.cast");
    /* the static_cast keeps the operand's cv-qualifiers where the target
       has fewer, the const_cast then drops them */
    QualifiedType via = QualifiedType::make(
        type_table.pointer_to(QualifiedType::make(
            target_pointee.unqualified(), target_pointee.cv() | pointee.cv())),
        cv_none);
    TokenIndex t = at.first_token();
    AnalysisResult r = AnalysisResult::WellFormed;
    if (kinds != CastKind::Static && !to_virtual)
        /* [expr.cast]/4: "in performing a static_cast in the following
           situations the conversion is valid even if the base class is
           inaccessible" */
        r = pointer_along_path(t, derived, base, via, to_derived, false, m);
    else if (upward)
        r = pointer_to_base(t, fp_class, tp_class, via, m);
    else
        r = pointer_to_derived(t, fp_class, tp_class, via, m);
    if (r != AnalysisResult::WellFormed || !lesser)
        return r;
    m.type = QualifiedType::make(to.unqualified(), cv_none);
    converted(m, ConversionKind::QualificationCast);
    return AnalysisResult::WellFormed;
}

/*
 * [expr.static.cast]/4: "T t(E);" for a reference T and an E of a class
 * type that is not reference-related to the referenced type: a
 * direct-initialization, so [over.match.ref]/1 has the explicit conversion
 * functions that yield the type (or one a qualification conversion away)
 * among its candidates.  converted: m is the function's result, still to be
 * bound ([dcl.init.ref]/5); otherwise m is unchanged.
 */
AnalysisResult SemanticAnalysis::reference_by_conversion_function(
    SyntaxRef at, QualifiedType to, ExpressionMeaning &m, bool &converted)
{
    converted = false;
    const struct Type target = type_table[to.unqualified()];
    QualifiedType referenced = target.operand;
    const struct Type from = type_table[m.type.unqualified()];
    const struct Type into = type_table[referenced.unqualified()];
    if (from.kind != Type::Kind::ClassType ||
        referenced.unqualified() == m.type.unqualified())
        return AnalysisResult::WellFormed;
    const sema::Class source = class_of(m.type);
    require_complete(source);
    if (!has_conversion_functions(source))
        return AnalysisResult::WellFormed;
    if (into.kind == Type::Kind::ClassType) {
        const sema::Class destination = class_of(referenced);
        require_complete(destination);
        bool ambiguous = false;
        if (base_step(source, destination, ambiguous) ||
            base_step(destination, source, ambiguous))
            return AnalysisResult::WellFormed;
    }
    bool const_lvalue = target.kind == Type::Kind::LvalueReference &&
                        referenced.cv() == cv_const;
    if (!const_lvalue) {
        Optional<sema::Declared> f = own_conversion_functions(source);
        if (f && entity_table[f].details().next_overload) {
            /* [over.match.ref]/1.1: "the conversion functions of S and its
               base classes are considered... those that yield type "lvalue
               reference to cv2 T2"... where "cv1 T" is reference-compatible
               with "cv2 T2"": a function returning a more qualified
               reference is no candidate (operator T &() and operator const
               T &() const of a wrapper), and the object's cv-qualifiers
               are those the function may be called with */
            uint32_t found = 0;
            Optional<sema::Function> chosen;
            for (sema::Declared o : overloads_of(f.value())) {
                Optional<sema::Function> of = as_function(o);
                if (!of)
                    return not_supported_because(
                        at, "over.match.ref",
                        "a non-const reference with several conversion "
                        "functions, one a template");
                const QualifiedType result = signature(of.value()).result();
                const struct Type yields = type_table[result.unqualified()];
                if (yields.kind != target.kind ||
                    yields.operand.unqualified() != referenced.unqualified() ||
                    yields.operand.cv().without(referenced.cv()) != cv_none)
                    continue;
                if (m.type.cv().without(
                        type_table[entity_table[o].type.unqualified()]
                            .function_cv) != cv_none)
                    continue;
                found++;
                chosen = of;
            }
            if (found != 1)
                return not_supported_because(
                    at, "over.match.ref",
                    "a non-const reference with several conversion "
                    "functions");
            VTRY(rc, call_conversion_function(at, m, chosen.value(), true));
            converted = true;
            return AnalysisResult::WellFormed;
        }
    }
    return conversion_function_call(
               at, m, QualifiedType::make(referenced.unqualified(), cv_none),
               true)
        .into(converted);
}

/*
 * A cast to a reference ([expr.cast]/1: "The result is an lvalue if T is an
 * lvalue reference type or an rvalue reference to function type and an
 * xvalue if T is an rvalue reference to object type"):
 *
 *   - [expr.static.cast]/3: "A glvalue of type cv1 T1 can be cast to type
 *     rvalue reference to cv2 T2 if cv2 T2 is reference-compatible with
 *     cv1 T1"; an lvalue to an lvalue reference to the same type
 *     likewise ([expr.static.cast]/4, a reference binding);
 *   - [expr.const.cast]/4: "an lvalue of type T1 can be explicitly
 *     converted to an lvalue of type T2 using the cast const_cast<T2&>" if
 *     "a pointer to T1 can be explicitly converted to the type "pointer to
 *     T2" using a const_cast";
 *   - [expr.static.cast]/2: "An lvalue of type "cv1 B", where B is a class
 *     type, can be cast to type "reference to cv2 D", where D is a class
 *     derived from B", and to a base class by the reference binding of
 *     /4: as the pointers;
 *   - [expr.reinterpret.cast]/11: "The result is that of
 *     *reinterpret_cast<T2 *>(p) where p is a pointer to x of type
 *     "pointer to T1"."
 *
 * Each of the last three an lvalue's address converted as a pointer, then
 * the object it points to; a temporary bound to the reference
 * ([expr.static.cast]/4) the same, the temporary's address.  A temporary
 * of a class, a prvalue operand otherwise, an xvalue of another type and
 * a function are not analysed.
 */
AnalysisResult SemanticAnalysis::reference_cast(SyntaxRef at, QualifiedType to,
                                                ExpressionMeaning &m,
                                                CastKinds kinds)
{
    const struct Type target = type_table[to.unqualified()];
    QualifiedType referenced = target.operand;
    bool lvalue_reference = target.kind == Type::Kind::LvalueReference;
    ValueCategory category = ValueCategory::Xvalue;
    if (lvalue_reference)
        category = ValueCategory::Lvalue;
    /* [expr.static.cast]/1: a function lvalue cast to a reference to its
       own type (std::forward<void (&)(int)>(f)): the function, an lvalue
       whatever the reference's kind ([expr.static.cast]/1) */
    if (type_table[referenced.unqualified()].kind == Type::Kind::Function &&
        referenced.unqualified() == m.type.unqualified() &&
        m.category == ValueCategory::Lvalue) {
        m.category = ValueCategory::Lvalue;
        return AnalysisResult::WellFormed;
    }
    /* [expr.reinterpret.cast]/11, /8 (conditionally-supported, clang's):
       a glvalue object cast to a reference to function type is the
       function lvalue of that type, as *reinterpret_cast<T2 *>(&x)
       (libc++'s __direct_invoke_result_t, decltype's operand only) */
    if (kinds == CastKind::Reinterpret &&
        type_table[referenced.unqualified()].kind == Type::Kind::Function &&
        type_table[m.type.unqualified()].kind != Type::Kind::Function &&
        !m.bit_field_width &&
        (m.category == ValueCategory::Lvalue ||
         m.category == ValueCategory::Xvalue)) {
        m.type = referenced;
        m.category = ValueCategory::Lvalue;
        return AnalysisResult::WellFormed;
    }
    /* [expr.static.cast]/3 (CWG 1295): a bit-field glvalue cast to an
       rvalue reference to its own type (static_cast<unsigned &&>(x.b)) is
       an xvalue that refers to the bit-field */
    if (m.bit_field_width && !lvalue_reference && kinds == CastKind::Static &&
        referenced.unqualified() == m.type.unqualified() &&
        !m.type.cv().without(referenced.cv()) &&
        (m.category == ValueCategory::Lvalue ||
         m.category == ValueCategory::Xvalue)) {
        m.type = referenced;
        m.category = category;
        if (m.node)
            m.node = semantics.with(m.node, [&](SemanticNode &named) {
                named.type = referenced;
                named.category = category;
            });
        return AnalysisResult::WellFormed;
    }
    /* [expr.reinterpret.cast]/11: a function lvalue to a reference to a
       function of another type is *reinterpret_cast<T *>(&f), as /6
       converts their pointers (CWG2780): an lvalue of that function type,
       the same function, never a constant expression's result; the cast
       notation's too ([expr.cast]/4: no static_cast changes a function's
       type) */
    if ((kinds == CastKind::Reinterpret || kinds == any_cast) &&
        lvalue_reference &&
        type_table[referenced.unqualified()].kind == Type::Kind::Function &&
        type_table[m.type.unqualified()].kind == Type::Kind::Function &&
        m.category == ValueCategory::Lvalue) {
        TokenIndex t = at.first_token();
        ExpressionMeaning address;
        address.type =
            QualifiedType::make(type_table.pointer_to(m.type), cv_none);
        address.category = ValueCategory::Prvalue;
        address.evaluation = Constness::Unknown;
        address.node =
            expression_node(SemanticNode::Kind::Address, address, t, m.node);
        VTRY(r,
             pointer_conversion(at,
                                QualifiedType::make(
                                    type_table.pointer_to(referenced), cv_none),
                                address, CastKind::Reinterpret));
        m = ExpressionMeaning();
        m.type = referenced;
        m.category = ValueCategory::Lvalue;
        m.evaluation = Constness::NotConstant;
        m.node = expression_node(SemanticNode::Kind::Indirection, m, t,
                                 address.node);
        return AnalysisResult::WellFormed;
    }
    if (type_table[referenced.unqualified()].kind == Type::Kind::Function ||
        m.bit_field_width)
        return not_supported_because(
            at, "expr.cast",
            "a cast of a function or bit-field to a reference");
    if (m.node && semantics[m.node].kind == SemanticNode::Kind::Subscript &&
        is_vector_kind(
            type_table[semantics[semantics[m.node]
                                     .as<SemanticNode::Kind::Subscript>()
                                     .base()]
                           .type.unqualified()]
                .kind))
        /* [ext:gnu_vector_size] clang: a lane is no object to refer to */
        return ill_formed(at, "a reference cast of a vector element",
                          "ext.gnu");
    bool same = referenced.unqualified() == m.type.unqualified();
    bool scalars =
        type_table[referenced.unqualified()].kind != Type::Kind::ClassType &&
        type_table[m.type.unqualified()].kind != Type::Kind::ClassType;
    /* (an array's cv-qualifiers are its elements',
       [basic.type.qualifier]/3) */
    bool to_const = cv_of(type_table, referenced) == cv_const;
    bool may_bind_temporary = !lvalue_reference || to_const;
    /* [expr.static.cast]/4: "T t(E); for some invented temporary variable
       t and then using the temporary variable as the result of the
       conversion": a reference to const or an rvalue reference, neither to
       a class, bound by [dcl.init.ref]/5 (reference_binding) to a prvalue
       or to a glvalue of another type, the temporary its prvalue
       materializes ([conv.rval]); a class prvalue of the referenced class
       binds to the temporary it materializes ([dcl.init.ref]/5.3.1) */
    bool temporary =
        kinds.has(CastKind::Static) && may_bind_temporary &&
        ((scalars && (m.category == ValueCategory::Prvalue || !same)) ||
         (!scalars && same && m.category == ValueCategory::Prvalue));
    bool by_function = false;
    if (!temporary && kinds.has(CastKind::Static) &&
        (kinds == CastKind::Static || may_bind_temporary)) {
        VTRY(c, reference_by_conversion_function(at, to, m, by_function));
        temporary = by_function;
    }
    /* [expr.const.cast]/3: "if T1 is a class type, a prvalue of type T1
       can be converted to an xvalue of type T2" by const_cast<T2 &&>,
       the temporary materialized; any other prvalue is no operand of a
       const_cast to a reference */
    if (!temporary && kinds == CastKind::Const &&
        m.category == ValueCategory::Prvalue) {
        if (lvalue_reference || scalars)
            return ill_formed(at,
                              "a const_cast to a reference type converts a "
                              "glvalue, or a class prvalue to an rvalue "
                              "reference",
                              "expr.const.cast");
        temporary = same;
    }
    /* [expr.static.cast]/4: static_cast<B&&>(prvalue of D), or to a
       reference to const B (Boost.Test's lazy_ostream), binds the base
       subobject of the temporary: [dcl.init.ref]/5.4.1's reference-compatible
       class binding, the same conversion as the initialization */
    if (!temporary && kinds.has(CastKind::Static) && may_bind_temporary &&
        m.category == ValueCategory::Prvalue &&
        type_table[m.type.unqualified()].kind == Type::Kind::ClassType)
        temporary = true;
    if (temporary) {
        VTRY(r, reference_binding(at, m, to));
    } else {
        if (m.category == ValueCategory::Prvalue)
            return not_supported_because(
                at, "expr.cast",
                "a prvalue cast to a reference without a temporary");
        /* [expr.reinterpret.cast]/11: "A glvalue of type T1 can be cast to
           the type 'reference to T2'", an xvalue too, whether the
           reference is an lvalue reference or not (a cast-expression's
           too, [expr.cast]/4.4) */
        bool xvalue_ok =
            m.category == ValueCategory::Xvalue &&
            (!lvalue_reference || (to_const && kinds.has(CastKind::Static)) ||
             kinds.has(CastKind::Reinterpret));
        if (lvalue_reference && m.category != ValueCategory::Lvalue &&
            !xvalue_ok) {
            if (kinds == CastKind::Static)
                return ill_formed(at,
                                  "static_cast to an lvalue reference from a "
                                  "non-lvalue",
                                  "expr.static.cast");
            if (kinds == CastKind::Const)
                return ill_formed(at,
                                  "const_cast to an lvalue reference from a "
                                  "non-lvalue",
                                  "expr.const.cast");
            return not_supported_because(at, "expr.cast",
                                         "a cast to an lvalue reference from a "
                                         "value that is not an lvalue");
        }
        if (same && m.type.cv() == referenced.cv() && m.category == category &&
            kinds.any(CastKind::Static | CastKind::Const))
            /* the glvalue itself */
            return AnalysisResult::WellFormed;
        if (m.category != ValueCategory::Lvalue && !xvalue_ok)
            return not_supported_because(
                at, "expr.cast",
                "a reference cast of a value of this category");
        const struct Type from = type_table[m.type.unqualified()];
        const struct Type into = type_table[referenced.unqualified()];
        bool related = false;
        if (from.kind == Type::Kind::ClassType &&
            into.kind == Type::Kind::ClassType && !same) {
            bool ambiguous = false;
            /* (copies: completing a specialization adds types) */
            const sema::Class source = class_of(m.type),
                              destination = class_of(referenced);
            /* [expr.static.cast]/2: either may be a specialization not yet
               instantiated, whose bases say whether they are related */
            require_complete(source);
            require_complete(destination);
            related = base_step(source, destination, ambiguous) ||
                      base_step(destination, source, ambiguous);
        }
        /* [expr.static.cast]/4: "T t(E);" binds the reference to a
           temporary of the implicitly converted value */
        /* (an array reference adding to its elements' qualifiers binds
           the array itself) */
        bool adds_qualifiers =
            into.kind == Type::Kind::Array && from.kind == Type::Kind::Array &&
            into.operand.unqualified() == from.operand.unqualified() &&
            into.bound_known == from.bound_known && into.bound == from.bound &&
            !from.operand.cv().without(into.operand.cv());
        bool converted_temporary = false;
        if (!related && !same && kinds.has(CastKind::Static) &&
            may_bind_temporary && !adds_qualifiers &&
            implicit_conversion_sequence(
                m, QualifiedType::make(referenced.unqualified(), cv_none), true)
                    .kind != ConversionSequence::Form::Bad) {
            VTRY(bound, reference_binding(at, m, to));
            converted_temporary = true;
        }
        if (!converted_temporary && !related && !same &&
            kinds == CastKind::Static && into.kind == Type::Kind::Array &&
            from.kind == Type::Kind::ClassType)
            /* (no array is initialized from an object of class type) */
            return ill_formed(at, "a static_cast of a class to an array",
                              "expr.static.cast");
        if (!converted_temporary && !related && !same &&
            kinds == CastKind::Static && into.kind == Type::Kind::Array &&
            from.kind == Type::Kind::Array &&
            into.operand.unqualified() == from.operand.unqualified() &&
            (from.operand.cv().without(into.operand.cv())))
            return ill_formed(at, "a static_cast that casts away constness",
                              "expr.static.cast");
        /* [dcl.init.ref]/5.3: a non-const lvalue reference binds no
           temporary: only a conversion function could give the object */
        if (!converted_temporary && !related && !same &&
            kinds == CastKind::Static &&
            type_table[to.unqualified()].kind == Type::Kind::LvalueReference &&
            !referenced.cv().has(cv_const) &&
            into.kind == Type::Kind::ClassType &&
            from.kind == Type::Kind::ClassType &&
            entity_table[from.entity].defined &&
            !has_conversion_functions(class_of(m.type)))
            return ill_formed(at,
                              "a static_cast to a reference of an unrelated "
                              "class",
                              "expr.static.cast");
        if (!converted_temporary && !adds_qualifiers && !related && !same &&
            kinds == CastKind::Static)
            /* (an explicit conversion for the temporary: not handled; a
               C-style cast with none is a reinterpret_cast,
               [expr.cast]/4) */
            return not_supported_because(
                at, "expr.static.cast",
                "a static_cast to a reference of an unrelated type");
    }
    TokenIndex t = at.first_token();
    ExpressionMeaning address;
    address.type = QualifiedType::make(type_table.pointer_to(m.type), cv_none);
    address.category = ValueCategory::Prvalue;
    address.evaluation = Constness::Unknown;
    /* (a temporary's binding is not constant as a value, but its object
       may be read in a constant expression: the evaluator decides,
       static_cast<A &&>(A{1}).n) */
    if (m.evaluation == Constness::NotConstant && !temporary)
        address.evaluation = Constness::NotConstant;
    QualifiedType pointer =
        QualifiedType::make(type_table.pointer_to(referenced), cv_none);
    if (temporary)
        address.type = pointer;
    address.node =
        expression_node(SemanticNode::Kind::Address, address, t, m.node);
    if (!temporary) {
        VTRY(r, pointer_conversion(at, pointer, address, kinds));
    }
    m = ExpressionMeaning();
    m.type = referenced;
    m.category = category;
    m.evaluation = address.evaluation;
    m.node =
        expression_node(SemanticNode::Kind::Indirection, m, t, address.node);
    return AnalysisResult::WellFormed;
}

/*
 * [expr.cast]/1: "The result of the expression (T) cast-expression is of
 * type T.  The result is an lvalue if T is an lvalue reference type or an
 * rvalue reference to function type and an xvalue if T is an rvalue
 * reference to object type; otherwise the result is a prvalue."
 */
AnalysisResult SemanticAnalysis::cast(SyntaxRef n, ExpressionMeaning &m)
{
    if (n.size() != 4 || !first_element(n.elements(1)).is(SyntaxKind::TypeId))
        return not_supported_because(
            n, "expr.cast",
            "a cast expression not of the form (type-id) expression");
    placeholder_forbidden = "in a cast";
    variable_type_id = true;
    VTRY_VALUE(to, type_id(first_element(n.elements(1))));
    /* [impl.clang] -Wold-style-cast (off by default): a C-style cast to any
       type but cv void */
    const struct Type &target = type_table[to.unqualified()];
    TokenIndex open = n.first_token();
    /* (clang: not in a macro of a system header, such as MAP_FAILED) */
    bool spelled_in_system_header = tokens.spelled_in_system_header(open);
    if (!(target.kind == Type::Kind::Fundamental &&
          target.fundamental == FundamentalType::Void) &&
        !spelled_in_system_header)
        (void)extension_used(DiagnosticId::SemaOldStyleCast, open);
    /* [over.over]/1: "an explicit type conversion"; [ext:gnu_float128] the
       operand's value is only passed on */
    binary128_value_passes = true;
    AnalysisResult r = target_expression(first_element(n.elements(3)), to, m);
    binary128_value_passes = false;
    if (r != AnalysisResult::WellFormed)
        return r;
    /* C++03 [expr.const]/1: "Floating literals can appear only if they are
       cast to integral or enumeration types." */
    bool floating_literal_to_integral =
        first_element(n.elements(3)).is_token() &&
        tokens[first_element(n.elements(3)).token()].literal ==
            LiteralKind::FloatingPointLiteral &&
        is_integral(to);
    r = explicit_conversion(n, to, m);
    if (r == AnalysisResult::WellFormed && floating_literal_to_integral)
        m.beyond_integral_constant = false;
    return r;
}

} // namespace cplusplus
