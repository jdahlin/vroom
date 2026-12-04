/*
 * cast-expression.cpp: [expr.cast] Explicit type conversion (cast notation).
 *
 *     cast-expression:
 *         unary-expression
 *         ( type-id ) cast-expression
 */
#include "../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"
#include "frontend/cplusplus/sema/enum.h"

namespace cplusplus
{

/*
 * [expr.cast]/1: "The result of the expression (T) cast-expression is of
 * type T."  Whether a '(' begins the second alternative or a
 * unary-expression (a parenthesized expression, [expr.prim.paren]) is
 * [dcl.ambig.res]/2's rule, ambiguity-resolution.cpp.  The first alternative
 * passes its unary-expression on.
 */
node_index parser::cast_expression()
{
    /* as for assignment-expression: here for the casts and unary
       operators, which nest without one */
    nesting_level level(*this);
    if (!nesting_within_limit("an expression nested no deeper than this "
                              "implementation's limit"))
        return 0;
    if (!at(preprocessing_op_or_punc::LEFT_PARENTHESIS))
        return unary_expression();
    size_t mark = begin_node();
    token_index first = position;
    if (!parenthesized_type_id(true)) {
        if (failed())
            return 0;
        return unary_expression();
    }
    /* (parenthesized_type_id leaves a '{' only for
       [ext:gnu_compound_literals]) */
    if (at(preprocessing_op_or_punc::LEFT_BRACE))
        return gnu_compound_literal(mark, first);
    cast_expression();
    if (failed())
        return 0;
    return finish_node(syntax_kind::cast_expression, mark, first);
}

/* ---- semantic analysis ---------------------------------------------- */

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
static const char cast_rule[] =
    "the cast notation performs the conversions of a const_cast, a "
    "static_cast, or a reinterpret_cast, and those followed by a "
    "const_cast";

/* the rule a conversion none of the casts in kinds performs breaks: a
   named cast's "No other conversion" sentence ([expr.static.cast]/5,
   [expr.const.cast]/1, [expr.reinterpret.cast]/1) */
static const char *cast_rule_of(CastKinds kinds, const char *&label)
{
    if (kinds == CastKind::static_) {
        label = "expr.static.cast";
        return "no other conversion shall be performed explicitly using a "
               "static_cast";
    }
    if (kinds == CastKind::const_) {
        label = "expr.const.cast";
        return "no other conversion shall be performed explicitly using "
               "const_cast";
    }
    if (kinds == CastKind::reinterpret) {
        label = "expr.reinterpret.cast";
        return "no other conversion can be performed explicitly using "
               "reinterpret_cast";
    }
    label = "expr.cast";
    return cast_rule;
}

analysis_result semantic_analysis::no_cast(SyntaxRef at, CastKinds kinds)
{
    const char *label = nullptr;
    const char *rule = cast_rule_of(kinds, label);
    /* [impl.clang] Microsoft's mode has casts of its own (a static_cast
       between pointers to functions and to objects) */
    if (tokens.files.behavior.microsoft_extensions)
        return not_supported_because(
            at, label, "an invalid cast under Microsoft extensions");
    return ill_formed(at, rule, label);
}

analysis_result semantic_analysis::explicit_conversion(SyntaxRef at,
                                                       qualified_type to,
                                                       expression_meaning &m,
                                                       CastKinds kinds)
{
    const struct type target = type_table[to.unqualified()];
    bool by_static = kinds.has(CastKind::static_);
    if (!(target.kind == type_kind::fundamental &&
          target.fundamental == fundamental_type::void_) &&
        binary128_conversion(m.type, to))
        return not_supported_because(at, "ext.gnu",
                                     "a cast involving __float128");
    if (target.kind == type_kind::lvalue_reference ||
        target.kind == type_kind::rvalue_reference)
        return reference_cast(at, to, m, kinds);
    if (kinds.any(CastKind::static_ | CastKind::reinterpret) &&
        (is_vector_kind(target.kind) ||
         is_vector_kind(type_table[m.type.unqualified()].kind))) {
        /* [ext:gnu_vector_size] a vector to a vector or to a scalar of the
           same size, or a scalar to a vector: the same bits (clang: "invalid
           conversion between vector type and ... of different size") */
        if (is_vector_kind(target.kind) &&
            type_table[m.type.unqualified()].kind == type_kind::class_type) {
            /* [expr.static.cast]/4: as direct-initialization, by a
               conversion function */
            VTRY(conversion,
                 conversion_function_call(at, m, to, true).result());
        }
        VTRY(r, operand_value(at, m));
        const struct type &from_type = type_table[m.type.unqualified()];
        bool scalar_from = is_arithmetic(m.type);
        bool scalar_to = is_arithmetic(to);
        if (is_vector_kind(target.kind) && !is_vector_kind(from_type.kind) &&
            !scalar_from)
            return not_supported_because(at, "ext.gnu",
                                         "a cast to a vector from an operand "
                                         "that is not vector or scalar");
        if (is_vector_kind(from_type.kind) && !is_vector_kind(target.kind) &&
            !scalar_to)
            return not_supported_because(
                at, "ext.gnu",
                "a cast from a vector to a type that is not vector or scalar");
        if (target.kind == type_kind::ext_vector && scalar_from) {
            /* [ext:clang_ext_vector_type] the scalar in every element, not
               its bits */
            if (!kinds.has(CastKind::static_) ||
                fundamental_of(m.type) == fundamental_type::bool_)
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
        m.evaluation = constness::unknown;
        m.beyond_integral_constant = true;
        m.zero_literal = false;
        m.category = value_category::prvalue;
        m.type = qualified_type::make(to.unqualified(), cv_none);
        converted(m, conversion_kind::vector_cast);
        return analysis_result::well_formed;
    }
    if (m.type.unqualified() == to.unqualified() && binary128_or_complex(to)) {
        /* [ext:gnu_float128] a cast to the value's own type yields the
           value */
        VTRY(r, operand_value(at, m));
        m.type = qualified_type::make(to.unqualified(), cv_none);
        return analysis_result::well_formed;
    }
    if (target.kind == type_kind::fundamental &&
        target.fundamental == fundamental_type::void_) {
        if (!by_static)
            return no_cast(at, kinds);
        /* [expr.static.cast]/6: "Any expression can be explicitly converted
           to type cv void, in which case it becomes a discarded-value
           expression." */
        constness evaluation = m.evaluation;
        bool beyond = m.beyond_integral_constant;
        uint32_t operand = m.node;
        m = expression_meaning();
        m.type = qualified_type::make(to.unqualified(), cv_none);
        m.evaluation = evaluation;
        m.beyond_integral_constant = beyond;
        m.node = operand;
        converted(m, conversion_kind::to_void);
        return analysis_result::well_formed;
    }
    if (target.kind == type_kind::class_type) {
        if (!by_static)
            return no_cast(at, kinds);
        /* [expr.static.cast]/4: "if overload resolution for a
           direct-initialization of an object or reference of type T from
           E would find at least one viable function, T t(E); for some
           invented temporary variable t and then using the temporary
           variable as the result of the conversion" */
        owned_array<expression_meaning> arguments;
        arguments.append(m);
        return class_direct_initialization(at, target.entity, arguments, m);
    }
    if (type_table[m.type.unqualified()].kind == type_kind::class_type) {
        if (!by_static)
            return no_cast(at, kinds);
        if (target.kind != type_kind::fundamental &&
            target.kind != type_kind::pointer && !enumeration_of(to))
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
    if (kinds == CastKind::reinterpret &&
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
        analysis_result r = operand_value(at, m);
        if (r == analysis_result::well_formed)
            m.type = qualified_type::make(to.unqualified(), cv_none);
        return r;
    }
    if (target.kind == type_kind::enumeration) {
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
        if (!enumeration)
            return not_supported_because(
                at, "dcl.enum",
                "a cast to an enumeration type that is not known");
        VTRY(r, operand_value(at, m));
        if (m.type.unqualified() == to.unqualified())
            return analysis_result::well_formed;
        if (type_table[m.type.unqualified()].kind == type_kind::enumeration &&
            !enumeration_as_underlying(m))
            return not_supported_because(
                at, "dcl.enum",
                "a cast from an enumeration with no known underlying type");
        if (!is_arithmetic(m.type)) {
            if (fundamental_of(m.type) == fundamental_type::none &&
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
        if (enumeration->underlying() == fundamental_type::bool_ &&
            is_floating(m.type)) {
            convert_arithmetic(m, fundamental_type::long_long_int);
            if (m.evaluation == constness::constant && m.value > 1)
                m.evaluation = constness::not_constant;
            convert_arithmetic(m, fundamental_type::bool_);
            /* in the tree as [conv.integral]'s, not [conv.bool]'s: the
               evaluator gives a value other than 0 or 1 none */
            if (m.node)
                semantics[m.node].op =
                    static_cast<uint8_t>(conversion_kind::integral);
        }
        /* [expr.static.cast]/10: a value outside the range of the
           enumeration's values ([dcl.enum]/8) is undefined behavior, so
           no core constant expression ([expr.const]/5); the evaluator's
           conversion has the same rule for an operand known only there */
        fundamental_type from = fundamental_of(m.type);
        if (m.evaluation == constness::constant &&
            fundamental_type_is_integral(from)) {
            __int128 n = integer_value(tokens.files.behavior, from, m.value);
            if (!enumeration->holds(n))
                m.evaluation = constness::not_constant;
        }
        convert_arithmetic(m, enumeration->underlying());
        m.type = qualified_type::make(to.unqualified(), cv_none);
        converted(m, conversion_kind::integral);
        return analysis_result::well_formed;
    }
    if (target.kind == type_kind::pointer_to_member)
        return member_pointer_cast(at, to, m, kinds);
    if (target.kind == type_kind::bit_int) {
        if (!by_static)
            return no_cast(at, kinds);
        VTRY(r, operand_value(at, m));
        if (!is_integral(m.type))
            return not_supported_because(
                at, "expr.cast", "a cast to _BitInt from a non-integer");
        m.type = qualified_type::make(to.unqualified(), cv_none);
        m.category = value_category::prvalue;
        m.evaluation = constness::not_constant;
        converted(m, conversion_kind::integral);
        return analysis_result::well_formed;
    }
    if (target.kind != type_kind::fundamental &&
        target.kind != type_kind::pointer)
        return not_supported_because(at, "expr.cast",
                                     "a cast to a type that has no rules");
    VTRY(r, operand_value(at, m));
    if (is_member_pointer(m.type)) {
        /* [conv.bool]/1: "A prvalue of ... pointer-to-member type can be
           converted to a prvalue of type bool" (a static_cast,
           [expr.static.cast]/4); [expr.reinterpret.cast]/10's casts are
           not analysed */
        if (target.kind == type_kind::fundamental &&
            target.fundamental == fundamental_type::bool_ && by_static)
            return implicit_conversion(at, m, to, true);
        return not_supported_because(at, "expr.cast",
                                     "a cast of a member pointer to this type");
    }
    /* [expr.static.cast]/9: "A value of a scoped enumeration type can be
       explicitly converted to an integral type"; and to a floating-point
       type; an unscoped one converts so implicitly */
    if (target.kind == type_kind::fundamental &&
        type_table[m.type.unqualified()].kind == type_kind::enumeration) {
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
        return analysis_result::well_formed;
    }
    fundamental_type from = fundamental_of(m.type);
    qualified_type result = qualified_type::make(to.unqualified(), cv_none);
    if (target.kind == type_kind::pointer) {
        if (m.zero_literal && by_static)
            return implicit_conversion(at, m, to, true);
        if (from == fundamental_type::std_nullptr_t) {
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
            type_table[m.type.unqualified()].kind == type_kind::enumeration) {
            if (!kinds.has(CastKind::reinterpret))
                return no_cast(at, kinds);
            /* [expr.const]/5: "a reinterpret_cast" is not a core constant
               expression */
            m.type = result;
            m.evaluation = constness::not_constant;
            converted(m, conversion_kind::integral_to_pointer);
            return analysis_result::well_formed;
        }
        if (from == fundamental_type::none)
            return not_supported_because(
                at, "expr.cast",
                "a cast to pointer from an operand of an unhandled type");
        return no_cast(at, kinds);
    }
    if (from == fundamental_type::std_nullptr_t &&
        target.fundamental == fundamental_type::bool_ && by_static)
        /* [conv.bool]/1: "For direct-initialization, a prvalue of type
           std::nullptr_t can be converted to a prvalue of type bool; the
           resulting value is false." */
        return implicit_conversion(at, m, to, true);
    if (from == fundamental_type::std_nullptr_t &&
        fundamental_type_is_integral(target.fundamental) &&
        kinds.has(CastKind::reinterpret)) {
        /* [expr.reinterpret.cast]/4: "A value of type std::nullptr_t can be
           converted to an integral type; the conversion has the same
           meaning and validity as a conversion of (void*)0 to the integral
           type." */
        qualified_type void_pointer = qualified_type::make(
            type_table.pointer_to(qualified_type::make(
                type_table.fundamental(fundamental_type::void_), cv_none)),
            cv_none);
        VTRY_SET(r, implicit_conversion(at, m, void_pointer, true));
    }
    if (is_pointer(m.type)) {
        fundamental_type t = target.fundamental;
        if (t == fundamental_type::bool_ && by_static)
            return implicit_conversion(at, m, to, true);
        if (!fundamental_type_is_integral(t) ||
            !kinds.has(CastKind::reinterpret))
            return no_cast(at, kinds);
        /* (the targets' pointers have 64 bits) */
        if (fundamental_type_width(tokens.files.behavior, t) < 64)
            return ill_formed(at,
                              "a pointer can be explicitly converted to any "
                              "integral type large enough to hold all values "
                              "of its type",
                              "expr.reinterpret.cast");
        m.type = result;
        m.evaluation = constness::not_constant;
        converted(m, conversion_kind::pointer_to_integral);
        return analysis_result::well_formed;
    }
    /* std::nullptr_t, the operands of other types: the implicit
       conversions, the rest not analysed yet */
    if (from == fundamental_type::none)
        return not_supported_because(
            at, "expr.cast", "a cast from an operand of an unhandled type");
    if (target.fundamental == fundamental_type::std_nullptr_t && by_static)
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
analysis_result semantic_analysis::member_pointer_cast(SyntaxRef at,
                                                       qualified_type to,
                                                       expression_meaning &m,
                                                       CastKinds kinds)
{
    VTRY(r, operand_value(at, m));
    if (!kinds.has(CastKind::static_))
        return not_supported_because(
            at, "expr.cast",
            "a member pointer cast without static_cast semantics");
    const struct type source = type_table[m.type.unqualified()];
    const struct type target = type_table[to.unqualified()];
    if (source.kind != type_kind::pointer_to_member ||
        m.type.unqualified() == to.unqualified() ||
        qualification_convertible(m.type, to))
        return implicit_conversion(at, m, to, true);
    entity_index d = source.entity, b = target.entity;
    if (source.operand.unqualified() != target.operand.unqualified() ||
        source.operand.cv().without(target.operand.cv()) || d == b ||
        entity_table[d].kind != entity_kind::class_type ||
        entity_table[b].kind != entity_kind::class_type)
        return not_supported_because(
            at, "expr.static.cast",
            "a member pointer cast that also changes the member type or cv");
    require_complete(b);
    require_complete(d);
    if (entity_table[d].details().size && base_subobjects(d, b) == 0 &&
        entity_table[b].details().size && base_subobjects(b, d)) {
        /* [conv.mem]/2; [expr.cast]/4: "a pointer to member of an
           unambiguous non-virtual base class type may be explicitly
           converted to ... a pointer to member of a derived class type"
           even if the base class is inaccessible */
        if (kinds == CastKind::static_)
            return implicit_conversion(at, m, to, true);
        if (base_subobjects(b, d) != 1 || !nonvirtual_subobjects(b, d))
            return ill_formed(at,
                              "if B is an ambiguous or virtual base class of "
                              "D, or a base class of a virtual base class of "
                              "D, a program that necessitates this "
                              "conversion is ill-formed",
                              "conv.mem");
        r = member_pointer_along_path(
            at.first_token(), b, d,
            qualified_type::make(
                type_table.pointer_to_member(b, source.operand), cv_none),
            false, false, m);
        if (r == analysis_result::well_formed)
            member_pointer_qualification(m, to);
        return r;
    }
    if (!entity_table[d].details().size || !base_subobjects(d, b))
        return not_supported_because(at, "expr.static.cast",
                                     "a member pointer cast between classes "
                                     "not related as derived and base");
    if (base_subobjects(d, b) != 1 || !nonvirtual_subobjects(d, b))
        return ill_formed(at,
                          "if no valid standard conversion from \"pointer to "
                          "member of B of type T\" to \"pointer to member of "
                          "D of type T\" exists, the program is ill-formed",
                          "expr.static.cast");
    /* [expr.cast]/4: "in performing a static_cast in the following
       situations the conversion is valid even if the base class is
       inaccessible" */
    return member_pointer_along_path(at.first_token(), d, b, to, true,
                                     kinds == CastKind::static_, m);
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
bool semantic_analysis::casts_away_constness(qualified_type from,
                                             qualified_type to,
                                             bool *unknown) const
{
    *unknown = false;
    bool const_above = true;
    bool first = true;
    for (;;) {
        qualified_type a = type_table[from.unqualified()].operand;
        qualified_type b = type_table[to.unqualified()].operand;
        Qualifiers cva = a.cv();
        Qualifiers cvb = b.cv();
        /* [basic.type.qualifier]/3: "An array type whose elements are
           cv-qualified is also considered to have the same
           cv-qualifications as its elements." */
        while (type_table[a.unqualified()].kind == type_kind::array) {
            a = type_table[a.unqualified()].operand;
            cva |= a.cv();
            *unknown = *unknown || !first;
        }
        while (type_table[b.unqualified()].kind == type_kind::array) {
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
        const struct type ta = type_table[a.unqualified()];
        const struct type tb = type_table[b.unqualified()];
        auto level = [](const struct type &t) {
            return t.kind == type_kind::pointer ||
                   t.kind == type_kind::pointer_to_member;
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
analysis_result semantic_analysis::pointer_conversion(SyntaxRef at,
                                                      qualified_type to,
                                                      expression_meaning &m,
                                                      CastKinds kinds)
{
    qualified_type result = qualified_type::make(to.unqualified(), cv_none);
    qualified_type pointee = type_table[m.type.unqualified()].operand;
    qualified_type target_pointee = type_table[to.unqualified()].operand;
    const struct type fp = type_table[pointee.unqualified()];
    const struct type tp = type_table[target_pointee.unqualified()];
    bool by_static = kinds.has(CastKind::static_);
    bool by_const = kinds.has(CastKind::const_);
    bool to_void = tp.kind == type_kind::fundamental &&
                   tp.fundamental == fundamental_type::void_;
    bool from_void = fp.kind == type_kind::fundamental &&
                     fp.fundamental == fundamental_type::void_;
    /* [basic.type.qualifier]/3: "An array type whose elements are
       cv-qualified is also considered to have the same cv-qualifications
       as its elements." */
    auto qualifiers = [&](qualified_type t) {
        Qualifiers cv = t.cv();
        while (type_table[t.unqualified()].kind == type_kind::array) {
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
    if (by_const && tp.kind != type_kind::function && similar(m.type, to)) {
        if (m.type.unqualified() == to.unqualified())
            return analysis_result::well_formed;
        m.type = result;
        converted(m, conversion_kind::qualification_cast);
        return analysis_result::well_formed;
    }
    bool handled = false;
    analysis_result r = class_pointer_cast(at, to, m, kinds, handled);
    if (handled || r != analysis_result::well_formed)
        return r;
    if (by_static && by_const && to_void && is_object_pointer(m.type)) {
        /* [expr.cast]/4: "a static_cast followed by a const_cast": to
           "pointer to cv void" with the pointee's cv-qualifiers
           ([conv.ptr]/2), then the qualification cast */
        qualified_type via = qualified_type::make(
            type_table.pointer_to(qualified_type::make(
                target_pointee.unqualified(), pointee.cv())),
            cv_none);
        VTRY_SET(r, implicit_conversion(at, m, via, true));
        m.type = result;
        converted(m, conversion_kind::qualification_cast);
        return analysis_result::well_formed;
    }
    bool to_object = tp.kind != type_kind::function && !to_void;
    bool by_reinterpret = kinds.has(CastKind::reinterpret);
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
        if (m.evaluation == constness::constant)
            m.evaluation = constness::unknown;
    } else {
        m.evaluation = constness::not_constant;
    }
    converted(m, conversion_kind::pointer_cast);
    return analysis_result::well_formed;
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
analysis_result semantic_analysis::class_pointer_cast(SyntaxRef at,
                                                      qualified_type to,
                                                      expression_meaning &m,
                                                      CastKinds kinds,
                                                      bool &handled)
{
    handled = false;
    qualified_type pointee = type_table[m.type.unqualified()].operand;
    qualified_type target_pointee = type_table[to.unqualified()].operand;
    const struct type fp = type_table[pointee.unqualified()];
    const struct type tp = type_table[target_pointee.unqualified()];
    if (fp.kind != type_kind::class_type || tp.kind != type_kind::class_type ||
        fp.entity == tp.entity || !kinds.has(CastKind::static_))
        return analysis_result::well_formed;
    /* [expr.cast]/5: "If both the operand and destination types are class
       types and one or both are incomplete, it is unspecified whether the
       static_cast or the reinterpret_cast interpretation is used"
       ([impl.clang]: the reinterpret_cast's); a static_cast alone needs
       complete classes ([expr.static.cast]/11, [conv.ptr]/3) */
    require_complete(fp.entity);
    require_complete(tp.entity);
    /* a class whose definition was not analysed may derive from the
       other: no cast is ruled out */
    const entity_index both[] = {fp.entity, tp.entity};
    for (entity_index c : both)
        if (entity_table[c].kind != entity_kind::class_type) {
            handled = true;
            return not_supported_because(
                at, "expr.static.cast",
                "a cast of a class whose definition was not analysed");
        }
    if (!entity_table[fp.entity].details().size ||
        !entity_table[tp.entity].details().size)
        return analysis_result::well_formed;
    bool ambiguous = false;
    bool upward = base_step(fp.entity, tp.entity, ambiguous) != 0;
    bool to_derived =
        !upward && base_step(tp.entity, fp.entity, ambiguous) != 0;
    if (!upward && !to_derived)
        return analysis_result::well_formed;
    handled = true;
    entity_index derived = fp.entity;
    entity_index base = tp.entity;
    if (to_derived) {
        derived = tp.entity;
        base = fp.entity;
    }
    /* [expr.cast]/4.2: a pointer to a virtual base is the static_cast's
       too, converted as [conv.ptr]/3's (one that is a public virtual base:
       pointer_to_base checks access) */
    bool to_virtual = false;
    if (upward && kinds != CastKind::static_ &&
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
    bool other_path = kinds != CastKind::static_ && !to_virtual &&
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
    if (lesser && !kinds.has(CastKind::const_))
        return ill_formed(at,
                          "the static_cast operator shall not cast away "
                          "constness",
                          "expr.static.cast");
    /* the static_cast keeps the operand's cv-qualifiers where the target
       has fewer, the const_cast then drops them */
    qualified_type via = qualified_type::make(
        type_table.pointer_to(qualified_type::make(
            target_pointee.unqualified(), target_pointee.cv() | pointee.cv())),
        cv_none);
    token_index t = at.first_token();
    analysis_result r = analysis_result::well_formed;
    if (kinds != CastKind::static_ && !to_virtual)
        /* [expr.cast]/4: "in performing a static_cast in the following
           situations the conversion is valid even if the base class is
           inaccessible" */
        r = pointer_along_path(t, derived, base, via, to_derived, false, m);
    else if (upward)
        r = pointer_to_base(t, fp.entity, tp.entity, via, m);
    else
        r = pointer_to_derived(t, fp.entity, tp.entity, via, m);
    if (r != analysis_result::well_formed || !lesser)
        return r;
    m.type = qualified_type::make(to.unqualified(), cv_none);
    converted(m, conversion_kind::qualification_cast);
    return analysis_result::well_formed;
}

/*
 * [expr.static.cast]/4: "T t(E);" for a reference T and an E of a class
 * type that is not reference-related to the referenced type: a
 * direct-initialization, so [over.match.ref]/1 has the explicit conversion
 * functions that yield the type (or one a qualification conversion away)
 * among its candidates.  converted: m is the function's result, still to be
 * bound ([dcl.init.ref]/5); otherwise m is unchanged.
 */
analysis_result semantic_analysis::reference_by_conversion_function(
    SyntaxRef at, qualified_type to, expression_meaning &m, bool &converted)
{
    converted = false;
    const struct type target = type_table[to.unqualified()];
    qualified_type referenced = target.operand;
    const struct type from = type_table[m.type.unqualified()];
    const struct type into = type_table[referenced.unqualified()];
    if (from.kind != type_kind::class_type ||
        referenced.unqualified() == m.type.unqualified())
        return analysis_result::well_formed;
    entity_index source = from.entity;
    require_complete(source);
    if (!has_conversion_functions(source))
        return analysis_result::well_formed;
    if (into.kind == type_kind::class_type) {
        entity_index destination = into.entity;
        require_complete(destination);
        bool ambiguous = false;
        if (base_step(source, destination, ambiguous) ||
            base_step(destination, source, ambiguous))
            return analysis_result::well_formed;
    }
    bool const_lvalue = target.kind == type_kind::lvalue_reference &&
                        referenced.cv() == cv_const;
    if (!const_lvalue) {
        entity_index f = own_conversion_functions(source);
        if (f && entity_table[f].details().next_overload)
            return not_supported_because(
                at, "over.match.ref",
                "a non-const reference with several conversion functions");
    }
    return conversion_function_call(
               at, m, qualified_type::make(referenced.unqualified(), cv_none),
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
analysis_result semantic_analysis::reference_cast(SyntaxRef at,
                                                  qualified_type to,
                                                  expression_meaning &m,
                                                  CastKinds kinds)
{
    const struct type target = type_table[to.unqualified()];
    qualified_type referenced = target.operand;
    bool lvalue_reference = target.kind == type_kind::lvalue_reference;
    value_category category = value_category::xvalue;
    if (lvalue_reference)
        category = value_category::lvalue;
    /* [expr.static.cast]/1: a function lvalue cast to a reference to its
       own type (std::forward<void (&)(int)>(f)): the function, an lvalue
       whatever the reference's kind ([expr.static.cast]/1) */
    if (type_table[referenced.unqualified()].kind == type_kind::function &&
        referenced.unqualified() == m.type.unqualified() &&
        m.category == value_category::lvalue) {
        m.category = value_category::lvalue;
        return analysis_result::well_formed;
    }
    /* [expr.reinterpret.cast]/11, /8 (conditionally-supported, clang's):
       a glvalue object cast to a reference to function type is the
       function lvalue of that type, as *reinterpret_cast<T2 *>(&x)
       (libc++'s __direct_invoke_result_t, decltype's operand only) */
    if (kinds == CastKind::reinterpret &&
        type_table[referenced.unqualified()].kind == type_kind::function &&
        type_table[m.type.unqualified()].kind != type_kind::function &&
        !m.bit_field_width &&
        (m.category == value_category::lvalue ||
         m.category == value_category::xvalue)) {
        m.type = referenced;
        m.category = value_category::lvalue;
        return analysis_result::well_formed;
    }
    if (type_table[referenced.unqualified()].kind == type_kind::function ||
        m.bit_field_width)
        return not_supported_because(
            at, "expr.cast",
            "a cast of a function or bit-field to a reference");
    if (m.node && semantics[m.node].kind == semantic_kind::subscript &&
        is_vector_kind(
            type_table[semantics[semantics[m.node].a].type.unqualified()].kind))
        /* [ext:gnu_vector_size] clang: a lane is no object to refer to */
        return ill_formed(at, "a reference cast of a vector element",
                          "ext.gnu");
    bool same = referenced.unqualified() == m.type.unqualified();
    bool scalars =
        type_table[referenced.unqualified()].kind != type_kind::class_type &&
        type_table[m.type.unqualified()].kind != type_kind::class_type;
    /* (an array's cv-qualifiers are its elements',
       [basic.type.qualifier]/3) */
    bool to_const = cv_of(type_table, referenced) == cv_const;
    bool may_bind_temporary = !lvalue_reference || to_const;
    /* [expr.static.cast]/4: "T t(E); for some invented temporary variable
       t and then using the temporary variable as the result of the
       conversion": a reference to const or an rvalue reference, neither to
       a class, bound by [dcl.init.ref]/5 (reference_binding) to a prvalue
       or to a glvalue of another type, the temporary its prvalue
       materializes ([conv.rval]) */
    bool temporary = kinds.has(CastKind::static_) && scalars &&
                     may_bind_temporary &&
                     (m.category == value_category::prvalue || !same);
    bool by_function = false;
    if (!temporary && kinds.has(CastKind::static_) &&
        (kinds == CastKind::static_ || may_bind_temporary)) {
        VTRY(c, reference_by_conversion_function(at, to, m, by_function));
        temporary = by_function;
    }
    if (temporary) {
        VTRY(r, reference_binding(at, m, to));
    } else {
        if (m.category == value_category::prvalue)
            return not_supported_because(
                at, "expr.cast",
                "a prvalue cast to a reference without a temporary");
        /* [expr.reinterpret.cast]/11: "A glvalue of type T1 can be cast to
           the type 'reference to T2'", an xvalue too, whether the
           reference is an lvalue reference or not */
        bool xvalue_ok =
            m.category == value_category::xvalue &&
            (!lvalue_reference || (to_const && kinds.has(CastKind::static_)) ||
             kinds == CastKind::reinterpret);
        if (lvalue_reference && m.category != value_category::lvalue &&
            !xvalue_ok) {
            if (kinds == CastKind::static_)
                return ill_formed(at,
                                  "static_cast to an lvalue reference from a "
                                  "non-lvalue",
                                  "expr.static.cast");
            if (kinds == CastKind::const_)
                return ill_formed(at,
                                  "const_cast to an lvalue reference from a "
                                  "non-lvalue",
                                  "expr.const.cast");
            return not_supported_because(at, "expr.cast",
                                         "a cast to an lvalue reference from a "
                                         "value that is not an lvalue");
        }
        if (same && m.type.cv() == referenced.cv() && m.category == category &&
            kinds.any(CastKind::static_ | CastKind::const_))
            /* the glvalue itself */
            return analysis_result::well_formed;
        if (m.category != value_category::lvalue && !xvalue_ok)
            return not_supported_because(
                at, "expr.cast",
                "a reference cast of a value of this category");
        const struct type from = type_table[m.type.unqualified()];
        const struct type into = type_table[referenced.unqualified()];
        bool related = false;
        if (from.kind == type_kind::class_type &&
            into.kind == type_kind::class_type && !same) {
            bool ambiguous = false;
            /* (copies: completing a specialization adds types) */
            entity_index source = from.entity, destination = into.entity;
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
            into.kind == type_kind::array && from.kind == type_kind::array &&
            into.operand.unqualified() == from.operand.unqualified() &&
            into.bound_known == from.bound_known && into.bound == from.bound &&
            !from.operand.cv().without(into.operand.cv());
        bool converted_temporary = false;
        if (!related && !same && kinds.has(CastKind::static_) &&
            may_bind_temporary && !adds_qualifiers &&
            implicit_conversion_sequence(
                m, qualified_type::make(referenced.unqualified(), cv_none),
                true)
                    .kind != conversion_sequence::form::bad) {
            VTRY(bound, reference_binding(at, m, to));
            converted_temporary = true;
        }
        if (!converted_temporary && !related && !same &&
            kinds == CastKind::static_ && into.kind == type_kind::array &&
            from.kind == type_kind::class_type)
            /* (no array is initialized from an object of class type) */
            return ill_formed(at, "a static_cast of a class to an array",
                              "expr.static.cast");
        if (!converted_temporary && !related && !same &&
            kinds == CastKind::static_ && into.kind == type_kind::array &&
            from.kind == type_kind::array &&
            into.operand.unqualified() == from.operand.unqualified() &&
            (from.operand.cv().without(into.operand.cv())))
            return ill_formed(at, "a static_cast that casts away constness",
                              "expr.static.cast");
        if (!converted_temporary && !adds_qualifiers && !related && !same &&
            kinds == CastKind::static_)
            /* (an explicit conversion for the temporary: not handled; a
               C-style cast with none is a reinterpret_cast,
               [expr.cast]/4) */
            return not_supported_because(
                at, "expr.static.cast",
                "a static_cast to a reference of an unrelated type");
    }
    token_index t = at.first_token();
    expression_meaning address;
    address.type = qualified_type::make(type_table.pointer_to(m.type), cv_none);
    address.category = value_category::prvalue;
    address.evaluation = constness::unknown;
    if (m.evaluation == constness::not_constant)
        address.evaluation = constness::not_constant;
    qualified_type pointer =
        qualified_type::make(type_table.pointer_to(referenced), cv_none);
    if (temporary)
        address.type = pointer;
    address.node = expression_node(semantic_kind::address, address, t, m.node);
    if (!temporary) {
        VTRY(r, pointer_conversion(at, pointer, address, kinds));
    }
    m = expression_meaning();
    m.type = referenced;
    m.category = category;
    m.evaluation = address.evaluation;
    m.node = expression_node(semantic_kind::indirection, m, t, address.node);
    return analysis_result::well_formed;
}

/*
 * [expr.cast]/1: "The result of the expression (T) cast-expression is of
 * type T.  The result is an lvalue if T is an lvalue reference type or an
 * rvalue reference to function type and an xvalue if T is an rvalue
 * reference to object type; otherwise the result is a prvalue."
 */
analysis_result semantic_analysis::cast(SyntaxRef n, expression_meaning &m)
{
    if (n.size() != 4 || !n[1].is(syntax_kind::type_id))
        return not_supported_because(
            n, "expr.cast",
            "a cast expression not of the form (type-id) expression");
    VTRY_VALUE(to, type_id(n[1]));
    /* [over.over]/1: "an explicit type conversion"; [ext:gnu_float128] the
       operand's value is only passed on */
    binary128_value_passes = true;
    analysis_result r = target_expression(n[3], to, m);
    binary128_value_passes = false;
    if (r != analysis_result::well_formed)
        return r;
    /* C++03 [expr.const]/1: "Floating literals can appear only if they are
       cast to integral or enumeration types." */
    bool floating_literal_to_integral =
        n[3].is_token() &&
        tokens[n[3].token()].literal == literal_kind::floating_point_literal &&
        is_integral(to);
    r = explicit_conversion(n, to, m);
    if (r == analysis_result::well_formed && floating_literal_to_integral)
        m.beyond_integral_constant = false;
    return r;
}

} // namespace cplusplus
