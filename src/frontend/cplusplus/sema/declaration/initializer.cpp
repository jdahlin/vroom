/*
 * initializer.cpp: [dcl.init] Initializers.
 *
 *     initializer:
 *         brace-or-equal-initializer
 *         ( expression-list )
 *
 *     brace-or-equal-initializer:
 *         = initializer-clause
 *         braced-init-list
 *
 * [dcl.init]/1: "The process of initialization described in this subclause
 * applies to all initializations regardless of syntactic context,
 * including the initialization of a function parameter, the initialization
 * of a return value, or when an initializer follows a declarator."
 */
#include "common/int128.h"
#include <algorithm>
#include "common/keep-extremum.h"
#include <array>
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"
#include "frontend/cplusplus/syntax-parts.h"
#include "frontend/cplusplus/sema/enum.h"
#include "common/span.h"

namespace cplusplus
{
namespace
{

bool character_type(FundamentalType t)
{
    switch (t) {
    case FundamentalType::Char:
    case FundamentalType::SignedChar:
    case FundamentalType::UnsignedChar:
    case FundamentalType::Char8T:
    case FundamentalType::Char16T:
    case FundamentalType::Char32T:
    case FundamentalType::WcharT:
        return true;
    default:
        return false;
    }
}

/* a string-literal, not in parentheses */
bool is_unparenthesized_string_literal(TokenStream &tokens, SyntaxChild c)
{
    return c.is_token() &&
           tokens[TokenIndex{c.index()}].kind == TokenKind::Literal &&
           tokens[TokenIndex{c.index()}].literal == LiteralKind::StringLiteral;
}
} // namespace

/*
 * [dcl.init.string]/1: "An array of ordinary character type, char8_t
 * array, char16_t array, char32_t array, or wchar_t array can be
 * initialized by an ordinary string literal, UTF-8 string literal, UTF-16
 * string literal, UTF-32 string literal, or wide string literal,
 * respectively, or by an appropriately-typed string-literal enclosed in
 * braces."  /2: "There shall not be more initializers than there are array
 * elements."
 */
AnalysisResult SemanticAnalysis::string_initialization(
    SyntaxRef at, const ExpressionMeaning &string, QualifiedType &type)
{
    const struct Type array = type_table[type.unqualified()];
    FundamentalType element = fundamental_of(array.operand);
    const Token &literal = tokens[string.string_literal];
    FundamentalType of_literal = literal.type;
    bool ordinary = element == FundamentalType::Char ||
                    element == FundamentalType::SignedChar ||
                    element == FundamentalType::UnsignedChar;
    bool matches = element == of_literal ||
                   (ordinary && of_literal == FundamentalType::Char);
    if (!matches) {
        /* an array of ordinary characters and a UTF-8 string literal of
           char8_t: P2513R4 allows it, clang as a defect report */
        if (ordinary && of_literal == FundamentalType::Char8T)
            return not_supported_because(
                at, "dcl.init.string",
                "a char8_t string literal for a char array");
        return ill_formed(at,
                          "an array of ordinary character type, char8_t, "
                          "char16_t, char32_t, or wchar_t can be initialized "
                          "by an ordinary, UTF-8, UTF-16, UTF-32, or wide "
                          "string literal, respectively",
                          "dcl.init.string");
    }
    uint64_t size =
        static_cast<uint64_t>(tokens.files.value_of(literal).string_length) + 1;
    if (!array.bound_known) {
        type = QualifiedType::make(type_table.array_of(array.operand, size),
                                   type.cv());
        return AnalysisResult::WellFormed;
    }
    if (size > array.bound)
        return ill_formed(at,
                          "there shall not be more initializers than there "
                          "are array elements",
                          "dcl.init.string");
    return AnalysisResult::WellFormed;
}

/*
 * [dcl.init.list]/7: "A narrowing conversion is an implicit conversion
 *   - from a floating-point type to an integer type, or
 *   - from long double to double or float, or from double to float, except
 *     where the source is a constant expression and the actual value after
 *     conversion is within the range of values that can be represented
 *     (even if it cannot be represented exactly), or
 *   - from an integer type or unscoped enumeration type to a floating-point
 *     type, except where the source is a constant expression and the actual
 *     value after conversion will fit into the target type and will produce
 *     the original value when converted back to the original type, or
 *   - from an integer type or unscoped enumeration type to an integer type
 *     that cannot represent all the values of the original type, except
 *     where the source is a constant expression whose value after integral
 *     promotions will fit into the target type, or
 *   - from a pointer type or a pointer-to-member type to bool."
 * m is the prvalue before the conversion; unsupported where whether the
 * source is a constant expression decides and analysis cannot tell.
 */
AnalysisResult SemanticAnalysis::narrowing(SyntaxRef at,
                                           const ExpressionMeaning &source,
                                           QualifiedType to, bool &narrows,
                                           unsigned bit_field_width)
{
    ExpressionMeaning m = source;
    const ImplementationDefinedBehavior &b = tokens.files.behavior;
    narrows = false;
    FundamentalType f = fundamental_of(m.type), t = fundamental_of(to);
    /* [dcl.init.list]/7.4 with clang's _BitInt: a source whose values the
       target of this width and signedness cannot all hold narrows (a
       constant is taken not to) */
    const struct Type &bit_to = type_table[to.unqualified()];
    const struct Type &bit_from = type_table[m.type.unqualified()];
    if (bit_to.kind == Type::Kind::BitInt &&
        (bit_from.kind == Type::Kind::BitInt ||
         fundamental_type_is_integral(f)) &&
        bit_to.bound > 0 &&
        (bit_from.kind != Type::Kind::BitInt || bit_from.bound > 0)) {
        if (m.evaluation == Constness::Constant)
            return AnalysisResult::WellFormed;
        uint64_t wf = bit_from.bound;
        bool sf = bit_from.fundamental != FundamentalType::UnsignedInt;
        if (bit_from.kind != Type::Kind::BitInt) {
            wf = fundamental_type_width(b, f);
            sf = fundamental_type_is_signed(b, f);
            if (f == FundamentalType::Bool)
                wf = 1;
        }
        uint64_t wt = bit_to.bound;
        bool st = bit_to.fundamental != FundamentalType::UnsignedInt;
        bool all = false;
        if (f == FundamentalType::Bool)
            all = true;
        else if (sf == st)
            all = wt >= wf;
        else if (!sf && st)
            all = wt > wf;
        narrows = !all;
        return AnalysisResult::WellFormed;
    }
    if (is_pointer(m.type)) {
        narrows = t == FundamentalType::Bool;
        return AnalysisResult::WellFormed;
    }
    if (!fundamental_type_is_integral(t) && !fundamental_type_is_floating(t))
        return AnalysisResult::WellFormed;
    if (fundamental_type_is_floating(f) && fundamental_type_is_integral(t)) {
        narrows = true;
        return AnalysisResult::WellFormed;
    }
    bool may_narrow = false;
    if (fundamental_type_is_floating(f) && fundamental_type_is_floating(t)) {
        may_narrow =
            (f == FundamentalType::LongDouble &&
             t != FundamentalType::LongDouble) ||
            (f == FundamentalType::Double && t == FundamentalType::Float);
    } else if (fundamental_type_is_integral(f) &&
               fundamental_type_is_floating(t)) {
        may_narrow = true;
    } else if (fundamental_type_is_integral(f) &&
               fundamental_type_is_integral(t)) {
        unsigned wf = fundamental_type_width(b, f),
                 wt = fundamental_type_width(b, t);
        /* [dcl.init.list]/7.4: the values a bit-field of the width can hold
           are the source's ([impl.clang]) */
        if (bit_field_width && bit_field_width < wf)
            wf = bit_field_width;
        bool sf = fundamental_type_is_signed(b, f),
             st = fundamental_type_is_signed(b, t);
        bool all = false;
        if (f == FundamentalType::Bool)
            all = true;
        else if (t == FundamentalType::Bool)
            all = bit_field_width == 1 && !sf;
        else if (sf == st)
            all = wt >= wf;
        else if (!sf && st)
            all = wt > wf;
        may_narrow = !all;
    }
    if (!may_narrow)
        return AnalysisResult::WellFormed;
    /* a constexpr function's call is not folded as it is analysed: its
       value is [dcl.init.list]/7's constant expression's */
    if (m.evaluation == Constness::Unknown && m.node &&
        fundamental_type_is_integral(f)) {
        ConstantValue v;
        Constness k = evaluate_value(m.node, v);
        if (k == Constness::Constant &&
            v.kind == ConstantValue::Kind::Integer &&
            fundamental_type_width(b, f) <= 64) {
            m.evaluation = k;
            m.value = static_cast<uint64_t>(v.integer);
        }
    }
    if (m.evaluation == Constness::NotConstant) {
        narrows = true;
        return AnalysisResult::WellFormed;
    }
    if (m.evaluation == Constness::Constant &&
        fundamental_type_is_integral(f) && t == FundamentalType::LongDouble) {
        /* [dcl.init.list]/7.3: the integer's value is kept when the
           significant bits (from the highest set bit to the lowest) fit
           long double's significand, the fraction bits and the leading one */
        common::Int128 v = integer_value(b, f, m.value);
        auto magnitude = static_cast<common::UInt128>(v);
        if (fundamental_type_is_signed(b, f) && v < 0)
            magnitude = -magnitude;
        unsigned significant = 0;
        if (magnitude) {
            unsigned high_bit = 127, low_bit = 0;
            while (!((magnitude >> high_bit) & 1))
                high_bit--;
            while (!((magnitude >> low_bit) & 1))
                low_bit++;
            significant = high_bit - low_bit + 1;
        }
        narrows = significant > b.long_double_fraction_bits + 1u;
        return AnalysisResult::WellFormed;
    }
    /* a value analysis could not fold: taken not to narrow */
    if (m.evaluation == Constness::Unknown &&
        f != FundamentalType::LongDouble && t != FundamentalType::LongDouble) {
        narrows = false;
        return AnalysisResult::WellFormed;
    }
    if (m.evaluation == Constness::Unknown ||
        f == FundamentalType::LongDouble || t == FundamentalType::LongDouble)
        return not_supported_because(
            at, "dcl.init.list",
            "a narrowing check of an unknown or long double value");
    ExpressionMeaning converted = m;
    convert_arithmetic(converted, t);
    if (fundamental_type_is_floating(f) && fundamental_type_is_floating(t)) {
        /* within the range: the conversion did not overflow (unknown is a
           rounding a pragma may change, not an overflow) */
        narrows = converted.evaluation == Constness::NotConstant;
        return AnalysisResult::WellFormed;
    }
    if (fundamental_type_is_floating(t)) {
        ExpressionMeaning back = converted;
        convert_arithmetic(back, f);
        narrows =
            back.evaluation != Constness::Constant || back.value != m.value;
        return AnalysisResult::WellFormed;
    }
    narrows = !integer_holds(b, t, integer_value(b, f, m.value));
    return AnalysisResult::WellFormed;
}

/*
 * [dcl.init.ref]/5.3.2 and [class.temporary]/6: a prvalue of class type
 * with no destructor (a lambda's closure object, built from its captures)
 * bound to a reference of its own class: the lowering holds it in a
 * temporary of the enclosing block as C's compound literal is.  A
 * destructor ([class.temporary]/4) and a base class's reference (the
 * conversion to the base, [class.temporary]/2) stay refused.
 */
bool SemanticAnalysis::closure_prvalue_binding(const ExpressionMeaning &m) const
{
    const struct Type y = type_table[m.type.unqualified()];
    if (y.kind != Type::Kind::ClassType)
        return false;
    const Entity &c = entity_table[y.entity];
    return c.details().lambda && !c.details().destructor;
}

/*
 * [dcl.init.ref]/4: "Given types "cv1 T1" and "cv2 T2", "cv1 T1" is
 * reference-related to "cv2 T2" if T1 is similar ([conv.qual]) to T2, or T1
 * is a base class of T2."  ambiguous is set when T1 is an ambiguous base
 * (base_step).
 */
bool SemanticAnalysis::reference_related(QualifiedType t1, QualifiedType t2,
                                         bool &ambiguous) const
{
    if (similar(QualifiedType::make(t1.unqualified(), cv_none),
                QualifiedType::make(t2.unqualified(), cv_none)))
        return true;
    const struct Type &x = type_table[t1.unqualified()];
    const struct Type &y = type_table[t2.unqualified()];
    return x.kind == Type::Kind::ClassType && y.kind == Type::Kind::ClassType &&
           entity_table[x.entity].kind == Entity::Kind::ClassType &&
           entity_table[y.entity].kind == Entity::Kind::ClassType &&
           base_step(y.entity, x.entity, ambiguous) != 0;
}

/* [dcl.init.ref]/4: ""cv1 T1" is reference-compatible with "cv2 T2" if a
   prvalue of type "pointer to cv2 T2" can be converted to the type "pointer
   to cv1 T1" via a standard conversion sequence": the same pointer type, a
   qualification conversion or a function pointer conversion (the
   derived-to-base pointer conversion is the class rules') */
Qualifiers SemanticAnalysis::qualifiers_of(QualifiedType t) const
{
    while (type_table[t.unqualified()].kind == Type::Kind::Array)
        t = type_table[t.unqualified()].operand;
    return t.cv();
}

bool SemanticAnalysis::reference_compatible(QualifiedType t1, QualifiedType t2)
{
    QualifiedType p1 = QualifiedType::make(type_table.pointer_to(t1), cv_none);
    QualifiedType p2 = QualifiedType::make(type_table.pointer_to(t2), cv_none);
    return p1.unqualified() == p2.unqualified() ||
           qualification_convertible(p2, p1) ||
           function_pointer_convertible(p2, p1);
}

/*
 * [dcl.init.ref]/5: "A reference to type "cv1 T1" is initialized by an
 * expression of type "cv2 T2" as follows: ..."  [dcl.init.ref]/4: ""cv1
 * T1" is reference-related to "cv2 T2" if T1 is similar to T2, or T1 is a
 * base class of T2.  "cv1 T1" is reference-compatible with "cv2 T2" if a
 * prvalue of type "pointer to cv2 T2" can be converted to the type "pointer
 * to cv1 T1" via a standard conversion sequence".
 */
AnalysisResult SemanticAnalysis::reference_binding(SyntaxRef at,
                                                   ExpressionMeaning &m,
                                                   QualifiedType reference)
{
    const struct Type r = type_table[reference.unqualified()];
    bool rvalue_reference = r.kind == Type::Kind::RvalueReference;
    /* [dcl.init.ref]/5.3.2 (or /5.4): an aggregate's prvalue T{...} or T()
       of a class without a destructor bound to a reference to its own
       class is held in a temporary of the enclosing block (bind_reference);
       one bound to a base class's reference needs the conversion to the
       base subobject, and at namespace scope the temporary has static
       storage ([class.temporary]/6): _ZGR<name>_ (lowering) */
    /* (a temporary in an unevaluated operand, [expr.context]/1, has no
       storage to give.  A class's: not in a default argument, which is
       evaluated by its calls, and without a destructor, whose call
       potentially_throwing does not see for an aggregate's temporary) */
    const struct Type object = type_table[m.type.unqualified()];
    bool no_storage = unevaluated && object.kind != Type::Kind::ClassType;
    if (object.kind == Type::Kind::ClassType)
        no_storage = unevaluated > default_argument_unevaluated &&
                     !entity_table[object.entity].details().destructor;
    /* an array's or scalar's list temporary is a literal object (static at
       namespace scope); one whose elements have destructors is the
       lowering's array_temporary */
    /* (an empty class's holds nothing a constant could refer to: an
       argument std::monostate{} of a namespace-scope initializer) */
    /* (an array of an incomplete class: clang's error, not claimed) */
    bool no_room = false;
    if (object.kind == Type::Kind::Array) {
        QualifiedType element = m.type;
        while (type_table[element.unqualified()].kind == Type::Kind::Array)
            element = type_table[element.unqualified()].operand;
        const struct Type &last = type_table[element.unqualified()];
        if (last.kind == Type::Kind::ClassType &&
            !entity_table[last.entity].defined &&
            !entity_table[last.entity].details().size)
            no_room = true;
    }
    if (aggregate_prvalue(m) && !closure_prvalue_binding(m) && !no_storage &&
        no_room)
        return not_supported_because(
            at, "class.temporary",
            "a temporary of a call's argument at namespace scope, or an array "
            "of an incomplete class");
    /* [dcl.init.ref]/5: a non-const lvalue reference "shall not be bound
       to a bit-field"; a const lvalue or rvalue reference is bound to a
       temporary holding its value ([conv.lval]) */
    if (m.bit_field_width && m.category != ValueCategory::Prvalue) {
        if (r.kind == Type::Kind::LvalueReference &&
            (!r.operand.cv().has(cv_const) || r.operand.cv().has(cv_volatile)))
            return ill_formed(at,
                              "a non-const lvalue reference shall not be "
                              "bound to a bit-field",
                              "dcl.init.ref");
        m.category = ValueCategory::Prvalue;
        m.bit_field_width = 0;
        m.node = expression_node(SemanticNode::Kind::Conversion, m,
                                 at.first_token(), m.node);
    }
    /* [ext:gnu_vector_size] clang: "non-const reference cannot bind to
       vector element", as to a bit-field */
    if (m.category == ValueCategory::Lvalue && vector_element(m)) {
        if (r.kind == Type::Kind::LvalueReference &&
            (!r.operand.cv().has(cv_const) || r.operand.cv().has(cv_volatile)))
            return ill_formed(at,
                              "a non-const lvalue reference bound to a "
                              "vector element",
                              "ext.gnu");
        /* (a const one to a temporary holding its value) */
        m.category = ValueCategory::Prvalue;
        m.node = expression_node(SemanticNode::Kind::Conversion, m,
                                 at.first_token(), m.node);
    }
    QualifiedType t1 = r.operand, t2 = m.type;
    const struct Type x = type_table[t1.unqualified()];
    const struct Type y = type_table[t2.unqualified()];
    if (x.kind == Type::Kind::ClassType && y.kind == Type::Kind::ClassType) {
        EntityIndex c1 = x.entity, c2 = y.entity;
        bool ambiguous = false;
        /* ([dcl.init.ref]/5.1: the same class binds directly) */
        if (c1 != c2)
            require_complete(c2);
        if (entity_table[c1].kind == Entity::Kind::ClassType &&
            entity_table[c2].kind == Entity::Kind::ClassType &&
            entity_table[c2].details().size && c1 != c2 &&
            !base_step(c2, c1, ambiguous))
            return converted_temporary_binding(at, m, reference);
        return class_reference_binding(at, m, reference);
    }
    if (x.kind == Type::Kind::ClassType && y.kind != Type::Kind::ClassType &&
        y.kind != Type::Kind::None)
        return converted_temporary_binding(at, m, reference);
    if (y.kind == Type::Kind::ClassType &&
        (x.kind == Type::Kind::Fundamental || x.kind == Type::Kind::Pointer ||
         x.kind == Type::Kind::Enumeration || x.kind == Type::Kind::Function)) {
        /* [dcl.init.ref]/5.1.2, /5.3.2, /5.4.1: "has a class type (i.e., T2
           is a class type), where T1 is not reference-related to T2, and can
           be converted to an lvalue [or rvalue] of type "cv3 T3", where "cv1
           T1" is reference-compatible with "cv3 T3" (this conversion is
           selected by enumerating the applicable conversion functions
           ([over.match.ref]) and choosing the best one through overload
           resolution)": the conversion function that converts to T1 (a
           candidate set of [over.match.conv]'s), then the binding to its
           result.  [over.match.ref]/1 has other candidates than
           [over.match.conv] for a reference that is no const lvalue
           reference: analysed when the class has one conversion function,
           the candidate of both.  A function reference too: LLVM's
           Callable<int (&)(int)> converts by operator T const &() */
        bool const_lvalue = !rvalue_reference && t1.cv().has(cv_const) &&
                            !t1.cv().has(cv_volatile);
        if (!const_lvalue) {
            /* (an explicit one is a candidate of neither here) */
            uint32_t implicit_ones = 0;
            for (EntityIndex f :
                 overloads_of(own_conversion_functions(y.entity)))
                if (!entity_table[f].explicit_)
                    implicit_ones++;
            /* [over.match.ref]/1.1: for a non-const lvalue reference the
               candidates yield an lvalue of a reference-compatible type:
               one such function among several (V8's LocalCursor:
               operator const Char*&() beside operator const Char*() const)
               is the choice, and the call must make it.  /1.2: for an
               rvalue reference they yield a prvalue or xvalue of one
               (LLVM's MachineInstrBuilder: operator MachineInstr*() beside
               operator Register() for a MachineInstr *&&) */
            uint32_t chosen_ones = 0;
            for (EntityIndex f :
                 overloads_of(own_conversion_functions(y.entity))) {
                if (entity_table[f].explicit_)
                    continue;
                ExpressionMeaning result = conversion_function_result(f);
                bool lvalue_result = result.category == ValueCategory::Lvalue;
                if (lvalue_result != rvalue_reference &&
                    reference_compatible(t1, result.type))
                    chosen_ones++;
            }
            if (implicit_ones > 1 && chosen_ones != 1)
                return not_supported_because(
                    at, "over.match.ref",
                    "a non-const reference with several conversion functions");
            if (implicit_ones > 1) {
                VTRY_VALUE(made,
                           conversion_function_call(
                               at, m,
                               QualifiedType::make(t1.unqualified(), cv_none),
                               false));
                bool lvalue_made = m.category == ValueCategory::Lvalue;
                if (!made || lvalue_made == rvalue_reference ||
                    !reference_compatible(t1, m.type))
                    return not_supported_because(
                        at, "over.match.ref",
                        "a non-const reference with several conversion "
                        "functions");
                return reference_binding(at, m, reference);
            }
        }
        /* ([over.match.ref]/1.1: explicit conversion functions too in a
           direct-initialization) */
        bool direct = direct_reference_binding;
        VTRY_VALUE(
            converted,
            conversion_function_call(
                at, m, QualifiedType::make(t1.unqualified(), cv_none), direct));
        require_complete(y.entity);
        /* [over.match.ref]/1.1: a copy-initialization has only the
           non-explicit conversion functions: a class with no base whose
           own are all explicit has no candidate (clang: no viable
           conversion) */
        bool only_explicit = !converted && !direct &&
                             entity_table[y.entity].details().size &&
                             !entity_table[y.entity].details().base_count &&
                             has_conversion_functions(y.entity);
        for (EntityIndex f : overloads_of(own_conversion_functions(y.entity)))
            if (!entity_table[f].explicit_)
                only_explicit = false;
        if (only_explicit)
            return ill_formed(at,
                              "a copy-initialization of a reference does not "
                              "use an explicit conversion function",
                              "over.match.ref");
        if (!converted && entity_table[y.entity].details().size &&
            !has_conversion_functions(y.entity))
            /* [dcl.init.ref]/5.4: "Otherwise, ... the initializer expression
               is implicitly converted to a prvalue of type "cv1 T1"": a
               complete class without a conversion function has none */
            return ill_formed(at,
                              "a class without a conversion function to the "
                              "referenced type does not initialize a "
                              "reference to it",
                              "dcl.init.ref");
        if (!converted)
            return not_supported_because(
                at, "dcl.init.ref",
                "no conversion function found for the reference");
        return reference_binding(at, m, reference);
    }
    /* an enumeration has no conversion functions: its rules are a
       fundamental type's (libc++'s byte& operator|=(byte&, byte) returns
       the assignment's lvalue) */
    if (x.kind == Type::Kind::ClassType || y.kind == Type::Kind::ClassType ||
        x.kind == Type::Kind::None || y.kind == Type::Kind::None)
        return not_supported_because(
            at, "dcl.init.ref",
            "a reference binding with a class or unknown type");
    bool compatible = reference_compatible(t1, t2);
    bool ambiguous = false;
    bool related = reference_related(t1, t2, ambiguous);
    bool function_lvalue =
        y.kind == Type::Kind::Function && m.category == ValueCategory::Lvalue;
    /* "If the reference is an lvalue reference and the initializer
       expression is an lvalue (but is not a bit-field), and "cv1 T1" is
       reference-compatible with "cv2 T2"": it binds to the lvalue */
    if (!rvalue_reference && m.category == ValueCategory::Lvalue && compatible)
        return AnalysisResult::WellFormed;
    /* "Otherwise, if the reference is an lvalue reference to a type that is
       not const-qualified or is volatile-qualified, the program is
       ill-formed." */
    if (!rvalue_reference && (!qualifiers_of(t1).has(cv_const) ||
                              qualifiers_of(t1).has(cv_volatile)))
        return ill_formed(at,
                          "an lvalue reference to a type that is not "
                          "const-qualified or is volatile-qualified binds "
                          "only to a reference-compatible lvalue",
                          "dcl.init.ref");
    /* "Otherwise, if the initializer expression is an rvalue (but not a
       bit-field) or function lvalue and "cv1 T1" is reference-compatible
       with "cv2 T2"": it binds to the rvalue (a materialized temporary) or
       the function */
    if ((m.category != ValueCategory::Lvalue || function_lvalue) && compatible)
        return AnalysisResult::WellFormed;
    if (x.kind == Type::Kind::Function)
        return ill_formed(at,
                          "a reference to function binds to a function lvalue "
                          "of a reference-compatible type",
                          "dcl.init.ref");
    /* "Otherwise, the initializer expression is implicitly converted to a
       prvalue of type "cv1 T1".  The temporary materialization conversion
       is applied and the reference is bound to the result."  /5.4.4: "If T1
       is reference-related to T2: cv1 shall be the same cv-qualification
       as, or greater cv-qualification than, cv2; and if the reference is an
       rvalue reference, the initializer expression shall not be an
       lvalue." */
    if (related) {
        if (t2.cv().without(t1.cv()))
            return ill_formed(at,
                              "cv1 shall be the same cv-qualification as, or "
                              "greater cv-qualification than, cv2",
                              "dcl.init.ref");
        if (rvalue_reference && m.category == ValueCategory::Lvalue)
            return ill_formed(at,
                              "if the reference is an rvalue reference, the "
                              "initializer expression shall not be an lvalue",
                              "dcl.init.ref");
    }
    /* (no implicit conversion yields an array: an array of known bound
       from another array of known bound that is not reference-compatible,
       [conv], [over.best.ics]; clang "could not bind") */
    const struct Type &target_array = type_table[t1.unqualified()];
    const struct Type &source_array = type_table[m.type.unqualified()];
    if (target_array.kind == Type::Kind::Array && target_array.bound_known &&
        source_array.kind == Type::Kind::Array && source_array.bound_known)
        return ill_formed(at,
                          "the initializer expression cannot be implicitly "
                          "converted to a prvalue of the referenced array type",
                          "dcl.init.ref");
    VTRY(result, operand_value(at, m));
    return implicit_conversion(at, m, t1, false);
}

/*
 * [dcl.init.ref]/5.4.1 and /5.4.4: the initializer is not reference-related
 * to the class T1, so it is "implicitly converted to a prvalue of type "cv1
 * T1"" (a user-defined conversion: a converting constructor of T1
 * ([class.conv.ctor], [over.match.copy]/1.1)), "the temporary
 * materialization conversion is applied and the reference is bound to the
 * result" ([class.temporary]/6: the temporary lives as long as the reference
 * or to the end of the full-expression).  A temporary made by a constructor
 * that binds one again nests: bounded, a clean refusal at 16.
 */
AnalysisResult SemanticAnalysis::converted_temporary_binding(
    SyntaxRef at, ExpressionMeaning &m, QualifiedType reference)
{
    const struct Type r = type_table[reference.unqualified()];
    bool rvalue_reference = r.kind == Type::Kind::RvalueReference;
    QualifiedType t1 = r.operand;
    /* /5.2: an lvalue reference to a non-const (or volatile) type binds to
       nothing converted, but to the lvalue a conversion function returns
       (/5.1.2) */
    bool lvalue_only = !rvalue_reference &&
                       (!t1.cv().has(cv_const) || t1.cv().has(cv_volatile));
    if (converting_binds >= 16)
        return not_supported_because(
            at, "dcl.init.ref",
            "too deeply nested converting reference binding");
    QualifiedType made_type = QualifiedType::make(t1.unqualified(), cv_none);
    /* (of this binding only, not of the ones the conversion makes) */
    bool direct = direct_reference_binding;
    direct_reference_binding = false;
    const struct Type &source = type_table[m.type.unqualified()];
    if (source.kind == Type::Kind::ClassType &&
        has_conversion_functions(source.entity)) {
        /* /5.1.2, /5.3.2: "can be converted to an lvalue [or rvalue] of
           type "cv3 T3"" by a conversion function ([over.match.ref]/1.1:
           explicit ones too in a direct-initialization) */
        VTRY_VALUE(converted,
                   conversion_function_call(at, m, made_type, direct));
        if (converted && rvalue_reference) {
            /* /5.3.2: the conversion must yield an rvalue "cv3 T3" with "cv1
               T1" reference-compatible with it; an lvalue result, or one
               with more cv-qualification than cv1, binds no rvalue
               reference (/5.4.4: "cv1 shall be the same cv-qualification
               as, or greater cv-qualification than, cv2"); [impl.clang] no
               viable conversion */
            if (m.category == ValueCategory::Lvalue)
                return ill_formed(at,
                                  "if the reference is an rvalue reference, "
                                  "the initializer expression shall not be an "
                                  "lvalue",
                                  "dcl.init.ref");
            if (m.type.cv().without(t1.cv()))
                return ill_formed(at,
                                  "cv1 shall be the same cv-qualification "
                                  "as, or greater cv-qualification than, cv2",
                                  "dcl.init.ref");
        }
        if (converted && m.type.cv().without(t1.cv()))
            return not_supported_because(
                at, "dcl.init.ref",
                "a conversion function result more cv-qualified than the "
                "reference");
        if (converted && (!lvalue_only || m.category == ValueCategory::Lvalue))
            return AnalysisResult::WellFormed;
        if (converted)
            return not_supported_because(
                at, "dcl.init.ref",
                "a conversion function result that is no lvalue");
    }
    if (lvalue_only)
        return ill_formed(at,
                          "an lvalue reference to a type that is not "
                          "const-qualified or is volatile-qualified binds "
                          "only to a reference-compatible lvalue",
                          "dcl.init.ref");
    /* [over.best.ics]/4, [over.match.ctor]: the temporary of a binding
       in progress, from the same type, needed again to make itself (B(const
       A &) taking a const B through A(B), whose parameter is copied by
       B(const A &) again): [impl.clang] a second user-defined conversion
       is not considered, and no constructor is viable */
    for (size_t i = 0; i < converting_made.size(); i++)
        if (converting_made[i] == made_type.unqualified() &&
            converting_from[i] == m.type.unqualified())
            return ill_formed(at,
                              "the conversion that binds the reference needs "
                              "itself again: no constructor is viable for it",
                              "over.best.ics");
    converting_binds++;
    converting_made.append(made_type.unqualified());
    converting_from.append(m.type.unqualified());
    InitializedValue value;
    AnalysisResult a =
        initialize_with(at, m, made_type, InitForm::Copy).into(value);
    converting_made.resize(converting_made.size() - 1);
    converting_from.resize(converting_from.size() - 1);
    converting_binds--;
    if (a != AnalysisResult::WellFormed)
        return a;
    ExpressionMeaning made;
    made.type = made_type;
    made.category = ValueCategory::Prvalue;
    made.evaluation = Constness::NotConstant;
    made.node = value.node;
    m = made;
    return AnalysisResult::WellFormed;
}

/*
 * [dcl.init.ref]/5 for a class: "(5.1) If the reference is an lvalue
 * reference and the initializer expression (5.1.1) is an lvalue (but is
 * not a bit-field), and "cv1 T1" is reference-compatible with "cv2 T2"
 * ... then the reference binds to the initializer expression lvalue ...
 * (5.3) Otherwise, if the initializer expression (5.3.1) is an rvalue (but
 * not a bit-field) ... and "cv1 T1" is reference-compatible with "cv2
 * T2" ... the reference is bound to the result of the conversion"; /5.2
 * an lvalue reference to a non-const type binds to nothing else.  A
 * reference to a base binds to the base class subobject ([conv.ptr]/3's
 * pointer conversion makes T1 reference-compatible); the conversions by a
 * conversion function or constructor (/5.1.2, /5.3.2, /5.4.1) are not
 * analysed, nor a temporary with a destructor.
 */
AnalysisResult
SemanticAnalysis::class_reference_binding(SyntaxRef at, ExpressionMeaning &m,
                                          QualifiedType reference)
{
    const struct Type r = type_table[reference.unqualified()];
    bool rvalue_reference = r.kind == Type::Kind::RvalueReference;
    QualifiedType t1 = r.operand, t2 = m.type;
    EntityIndex c1 = type_table[t1.unqualified()].entity;
    EntityIndex c2 = type_table[t2.unqualified()].entity;
    if (entity_table[c1].kind != Entity::Kind::ClassType ||
        entity_table[c2].kind != Entity::Kind::ClassType)
        return not_supported_because(
            at, "dcl.init.ref",
            "a base reference binding of non-analysed classes");
    /* the same class binds even when incomplete (an lvalue of it); a base
       needs the complete derived class */
    if (c1 != c2)
        require_complete(c2);
    if (c1 != c2 && !entity_table[c2].details().size)
        return not_supported_because(
            at, "dcl.init.ref",
            "a reference binding of an incomplete derived class");
    bool ambiguous = false;
    bool related = reference_related(t1, t2, ambiguous);
    if (!related)
        return not_supported_because(
            at, "dcl.init.ref",
            "a reference binding between unrelated classes");
    /* ([ext:microsoft_unaligned] [impl.clang] whatever __unaligned) */
    if (t2.cv().without(t1.cv() | cv_unaligned)) {
        if (!rvalue_reference && !t1.cv().has(cv_const))
            return ill_formed(at,
                              "an lvalue reference to a type that is not "
                              "const-qualified or is volatile-qualified binds "
                              "only to a reference-compatible lvalue",
                              "dcl.init.ref");
        return ill_formed(at,
                          "cv1 shall be the same cv-qualification as, or "
                          "greater cv-qualification than, cv2",
                          "dcl.init.ref");
    }
    bool lvalue = m.category == ValueCategory::Lvalue;
    if (!rvalue_reference && !lvalue &&
        (!t1.cv().has(cv_const) || t1.cv().has(cv_volatile)))
        return ill_formed(at,
                          "an lvalue reference to a type that is not "
                          "const-qualified or is volatile-qualified binds "
                          "only to a reference-compatible lvalue",
                          "dcl.init.ref");
    if (rvalue_reference && lvalue)
        return ill_formed(at,
                          "if the reference is an rvalue reference, the "
                          "initializer expression shall not be an lvalue",
                          "dcl.init.ref");
    if (c1 == c2)
        return AnalysisResult::WellFormed;
    return to_base(at.first_token(), c1, m, true, true);
}

/*
 * [dcl.init]/17: the initialization of an object or reference of type type
 * by one initializer-clause that is an expression: copy-initialization
 * (= E, an element of a list), or direct-initialization (( E )); list when
 * the clause is the element of a list-initialization, whose narrowing
 * conversions are ill-formed ([dcl.init.list]/3.9).
 */
AnalysisResult SemanticAnalysis::initialize_from(SyntaxRef at,
                                                 SyntaxElement clause,
                                                 QualifiedType &type,
                                                 InitForm form,
                                                 InitializedValue &result)
{
    bool direct = is_direct(form);
    if (clause.is(SyntaxKind::BracedInitList))
        return list_initialization(clause, type, direct, result);
    const struct Type target = type_table[type.unqualified()];
    ExpressionMeaning m;
    if (target.kind == Type::Kind::Array) {
        /* [dcl.init]/17.3: "If the destination type is an array of
           characters, ... and the initializer is a string-literal, see
           [dcl.init.string]." */
        /* (a string-literal in parentheses: GCC's and clang's extension,
           without a diagnostic) */
        SyntaxElement inner = clause;
        while (!inner.is_token() && inner.is(SyntaxKind::PrimaryExpression) &&
               inner.size() == 3)
            inner = first_element(inner.elements(1));
        if (is_unparenthesized_string_literal(tokens, inner) &&
            character_type(fundamental_of(target.operand))) {
            VTRY(r, expression(clause, m));
            result.evaluation = Constness::Constant;
            result.node = m.node;
            return string_initialization(at, m, type);
        }
        if (direct)
            /* C++20's aggregate initialization from a parenthesized
               expression-list ([dcl.init]/17.5) */
            return not_supported_because(
                at, "dcl.init", "a parenthesized aggregate initialization");
        VTRY(r, expression(clause, m));
        return ill_formed(at,
                          "an array is initialized by a braced-init-list, or "
                          "by a string-literal if it is an array of "
                          "characters",
                          "dcl.init");
    }
    /* [over.over]/1: "an object or reference being initialized" */
    bool extends = declared_initializer;
    declared_initializer = false;
    VTRY(r, target_expression(clause, type, m));
    binding_extends = extends;
    AnalysisResult done = initialize_with(at, m, type, form).into(result);
    binding_extends = false;
    return done;
}

/*
 * [dcl.init]/17, from its second bullet: the initialization of an object or
 * reference of type type by the analysed expression m (the rest of
 * initialize_from, which has the braced-init-list, string-literal and
 * array bullets).  One function per bullet:
 * - "If the destination type is a reference type, see [dcl.init.ref]":
 *   reference_initialization;
 * - "Otherwise, if the destination type is a (possibly cv-qualified) class
 *   type": class_initialization;
 * - "Otherwise, if the source type is a (possibly cv-qualified) class type,
 *   conversion functions are considered", and "Otherwise, the initial value
 *   of the object being initialized is the (possibly converted) value of
 *   the initializer expression": scalar_initialization.
 */
Analysed<SemanticAnalysis::InitializedValue>
SemanticAnalysis::initialize_with(SyntaxRef at, ExpressionMeaning &m,
                                  QualifiedType type, InitForm form)
{
    bool direct = is_direct(form);
    /* [ext:clang_atomic] an atomic object is initialized as an object of
       its value type (C23 6.7.11/11: "the initial value of the object
       ... is that of the expression (after conversion)"; not atomically) */
    if (type_table[type.unqualified()].kind == Type::Kind::Atomic) {
        /* (a class or a wide value too: libc++'s __cxx_atomic_base_impl of
           a struct, its member initialized from the value) */
        QualifiedType value = type_table[type.unqualified()].operand;
        /* clang: an atomic of class type is initialized only from an
           expression of that class (no converting constructor) */
        if (type_table[value.unqualified()].kind == Type::Kind::ClassType &&
            m.type.unqualified() != value.unqualified())
            return ill_formed(at,
                              "an atomic object of class type is initialized "
                              "only from an expression of that class",
                              "dcl.init");
        return initialize_with(
            at, m, QualifiedType::make(value.unqualified(), type.cv()), form);
    }
    InitializedValue result;
    AnalysisResult r = AnalysisResult::WellFormed;
    switch (type_table[type.unqualified()].kind) {
    case Type::Kind::LvalueReference:
    case Type::Kind::RvalueReference: {
        ScopedValue<bool> binding(direct_reference_binding, direct);
        r = reference_initialization(at, m, type, result);
        break;
    }
    case Type::Kind::ClassType:
        r = class_initialization(at, m, type, direct, result);
        break;
    case Type::Kind::ExtVector:
    case Type::Kind::Vector:
        r = vector_initialization(at, m, type, result);
        break;
    case Type::Kind::Matrix:
    case Type::Kind::Complex:
        /* [ext:gnu_complex] a complex value initialized from the same
           complex type, [ext:clang_matrix_type] a matrix likewise */
        r = same_type_copy(at, m, type, m.evaluation, result);
        break;
    default:
        r = scalar_initialization(at, m, type, form, result);
        break;
    }
    if (r != AnalysisResult::WellFormed)
        return r;
    return result;
}

/* [ext:clang_ext_vector_type] the bytes of a vector's lanes, without the
   padding that rounds a vector of three up */
uint64_t SemanticAnalysis::vector_value_bytes(QualifiedType type) const
{
    const struct Type &v = type_table[type.unqualified()];
    return v.bound * size_of_type(v.operand);
}

/*
 * A vector initialized by an expression, as clang does it:
 * [ext:gnu_vector_size] from its own type, a copy of the bytes; a GNU
 * vector from any vector of its size, and an ext_vector_type from a GNU
 * vector of its size, the same bits; [ext:clang_ext_vector_type] an
 * ext_vector_type from an arithmetic scalar, converted to the element type,
 * in every lane.  Other sources (bool's splat too) are not analysed.
 */
AnalysisResult SemanticAnalysis::vector_initialization(SyntaxRef at,
                                                       ExpressionMeaning &m,
                                                       QualifiedType type,
                                                       InitializedValue &result)
{
    const struct Type target = type_table[type.unqualified()];
    if (type_table[m.type.unqualified()].kind == Type::Kind::ClassType) {
        /* [dcl.init]/17.7: by a conversion function */
        VTRY(conversion, conversion_function_call(at, m, type, false).result());
        /* ... [over.match.copy]/1: none whose result converts to the
           vector ([impl.clang] lax conversions between two different
           extended vectors are no implicit conversion) */
        if (type_table[m.type.unqualified()].kind == Type::Kind::ClassType)
            return ill_formed(at,
                              "no conversion function converts the class to "
                              "the vector type",
                              "over.match.copy");
    }
    const struct Type source = type_table[m.type.unqualified()];
    bool bits = m.type.unqualified() != type.unqualified() &&
                is_vector_kind(source.kind) &&
                (target.kind == Type::Kind::Vector ||
                 source.kind == Type::Kind::Vector) &&
                vector_value_bytes(m.type) == vector_value_bytes(type);
    bool splat = target.kind == Type::Kind::ExtVector &&
                 is_arithmetic(m.type) &&
                 fundamental_of(m.type) != FundamentalType::Bool;
    /* [ext:clang_ext_vector_type] there is no conversion between two
       different extended vector types (the implicit conversion
       sequence's rule) */
    if (!bits && !splat && source.kind == Type::Kind::ExtVector &&
        target.kind == Type::Kind::ExtVector &&
        (source.bound != target.bound ||
         source.operand.unqualified() != target.operand.unqualified()))
        return ill_formed(at,
                          "there is no conversion between two different "
                          "extended vector types",
                          "dcl.init");
    if (!bits && !splat)
        return same_type_copy(at, m, type, Constness::NotConstant, result);
    VTRY(r, operand_value(at, m));
    if (splat) {
        VTRY_SET(r, vector_splat(at, m, type));
    } else {
        vector_converted(m, type, ConversionKind::VectorCast);
    }
    result.evaluation = m.evaluation;
    result.value = 0;
    result.node = m.node;
    return r;
}

/* [ext:clang_ext_vector_type] the scalar m, converted to the element type
   of the vector type to, in every lane: of a constant, the vector of that
   element value, a constant too */
AnalysisResult SemanticAnalysis::vector_splat(SyntaxRef at,
                                              ExpressionMeaning &m,
                                              QualifiedType to)
{
    QualifiedType element = type_table[to.unqualified()].operand;
    VTRY(r, implicit_conversion(at, m, element, false));
    ConstantValue v;
    bool constant = false;
    if (m.evaluation != Constness::NotConstant)
        VTRY_SET(r, evaluate_constant(at, m.node, v, constant));
    if (!constant) {
        vector_converted(m, to, ConversionKind::VectorSplat);
        return r;
    }
    InitializedValue value;
    splat_constant(at, to, m.type, v, value);
    m = ExpressionMeaning();
    m.type = QualifiedType::make(to.unqualified(), cv_none);
    m.category = ValueCategory::Prvalue;
    m.evaluation = Constness::Constant;
    m.beyond_integral_constant = true;
    m.node = value.node;
    return r;
}

void SemanticAnalysis::splat_constant(SyntaxRef at, QualifiedType to,
                                      QualifiedType element,
                                      const ConstantValue &v,
                                      InitializedValue &result)
{
    ExpressionMeaning folded;
    folded.type = element;
    folded.category = ValueCategory::Prvalue;
    evaluated_meaning(folded, v);
    SemanticIndex lane =
        expression_node(SemanticNode::Kind::Constant, folded, at.first_token());
    OwnedArray<SemanticIndex> lanes;
    for (uint64_t i = 0; i < type_table[to.unqualified()].bound; i++)
        lanes.append(lane);
    aggregate_value(at, to, Constness::Constant, lanes, result);
}

/* m as a prvalue of the vector type to, by the conversion kind */
void SemanticAnalysis::vector_converted(ExpressionMeaning &m, QualifiedType to,
                                        ConversionKind kind)
{
    m.evaluation = Constness::NotConstant;
    m.beyond_integral_constant = true;
    m.zero_literal = false;
    m.category = ValueCategory::Prvalue;
    m.type = QualifiedType::make(to.unqualified(), cv_none);
    converted(m, kind);
}

/* an extension type initialized from an object of its own type, which is
   copied; another source type is not analysed */
AnalysisResult SemanticAnalysis::same_type_copy(SyntaxRef at,
                                                ExpressionMeaning &m,
                                                QualifiedType type,
                                                Constness evaluation,
                                                InitializedValue &result)
{
    /* (clang's extension) _Complex T from a real arithmetic value: the
       real part the value converted to T, the imaginary part 0 */
    if (m.type.unqualified() != type.unqualified() &&
        type_table[type.unqualified()].kind == Type::Kind::Complex &&
        (is_integral(m.type) ||
         fundamental_type_is_floating(fundamental_of(m.type)))) {
        QualifiedType part = type_table[type.unqualified()].operand;
        InitializedValue re, im;
        VTRY(r1, initialize_with(at, m, part, InitForm::Copy).into(re));
        ExpressionMeaning zero =
            integer_constant(FundamentalType::Int, 0, at.first_token());
        VTRY(r2, initialize_with(at, zero, part, InitForm::Copy).into(im));
        ExpressionMeaning c;
        c.type = QualifiedType::make(type.unqualified(), cv_none);
        c.category = ValueCategory::Prvalue;
        c.evaluation = combined_constness(re.evaluation, im.evaluation);
        c.beyond_integral_constant = true;
        c.node = expression_node(SemanticNode::Kind::ComplexValue, c,
                                 at.first_token(), re.node, im.node);
        result = InitializedValue();
        result.node = c.node;
        result.evaluation = c.evaluation;
        return AnalysisResult::WellFormed;
    }
    /* a _Complex of another part type, from a variable (its two parts read
       without a second evaluation of anything with effects) */
    if (m.type.unqualified() != type.unqualified() &&
        type_table[type.unqualified()].kind == Type::Kind::Complex &&
        type_table[m.type.unqualified()].kind == Type::Kind::Complex &&
        m.node && semantics[m.node].kind == SemanticNode::Kind::Entity) {
        QualifiedType part = type_table[type.unqualified()].operand;
        std::array<InitializedValue, 2> parts;
        for (uint8_t k = 0; k < 2; k++) {
            ExpressionMeaning p;
            p.type = type_table[m.type.unqualified()].operand;
            p.category = ValueCategory::Prvalue;
            p.evaluation = Constness::Unknown;
            p.beyond_integral_constant = true;
            p.node = expression_node(SemanticNode::Kind::ComplexPart, p,
                                     at.first_token(), m.node, 0, k);
            VTRY(r1,
                 initialize_with(at, p, part, InitForm::Copy).into(parts[k]));
        }
        ExpressionMeaning c;
        c.type = QualifiedType::make(type.unqualified(), cv_none);
        c.category = ValueCategory::Prvalue;
        c.evaluation = Constness::Unknown;
        c.beyond_integral_constant = true;
        c.node =
            expression_node(SemanticNode::Kind::ComplexValue, c,
                            at.first_token(), parts[0].node, parts[1].node);
        result = InitializedValue();
        result.node = c.node;
        result.evaluation = c.evaluation;
        return AnalysisResult::WellFormed;
    }
    /* a _Complex of another part type from any other operand (a call's
       result, a member): one conversion that evaluates it once and
       converts both parts ([conv.double] of each; libstdc++'s
       complex<float>(const complex<double> &) of __z.__rep()) */
    if (m.type.unqualified() != type.unqualified() &&
        type_table[type.unqualified()].kind == Type::Kind::Complex &&
        type_table[m.type.unqualified()].kind == Type::Kind::Complex &&
        m.node) {
        m.type = QualifiedType::make(type.unqualified(), cv_none);
        m.category = ValueCategory::Prvalue;
        m.evaluation = Constness::Unknown;
        m.beyond_integral_constant = true;
        converted(m, ConversionKind::Floating);
        result = InitializedValue();
        result.node = m.node;
        result.evaluation = m.evaluation;
        return AnalysisResult::WellFormed;
    }
    if (m.type.unqualified() != type.unqualified())
        return not_supported_because(
            at, "dcl.init", "an extension type initialized from another type");
    VTRY(r, operand_value(at, m));
    result.evaluation = evaluation;
    result.value = 0;
    result.node = m.node;
    return r;
}

/* [dcl.init]/17.2: "If the destination type is a reference type, see
   [dcl.init.ref]." */
AnalysisResult
SemanticAnalysis::reference_initialization(SyntaxRef at, ExpressionMeaning &m,
                                           QualifiedType type,
                                           InitializedValue &result)
{
    result.evaluation = Constness::Unknown;
    VTRY(r, reference_binding(at, m, type));
    /* the reference's own type: what lowering makes an address of */
    ExpressionMeaning bound = m;
    bound.type = type;
    result.node = expression_node(SemanticNode::Kind::BindReference, bound,
                                  at.first_token(), m.node);
    return r;
}

/*
 * [dcl.init]/17.6: "Otherwise, if the destination type is a (possibly
 * cv-qualified) class type:
 * - (17.6.1) If the initializer expression is a prvalue and the
 *   cv-unqualified version of the source type is the same class as the
 *   class of the destination, the initializer expression is used to
 *   initialize the destination object.
 * - (17.6.2) Otherwise, if the initialization is direct-initialization, or
 *   if it is copy-initialization where the cv-unqualified version of the
 *   source type is the same class as, or a derived class of, the class of
 *   the destination, constructors are considered.
 * - (17.6.3) Otherwise (i.e., for the remaining copy-initialization
 *   cases), user-defined conversions that can convert from the source type
 *   to the destination type or (when a conversion function is used) to a
 *   derived class thereof are enumerated as described in [over.match.copy]".
 * Constructors are considered by construct when the class has any, or a
 * deleted implicit copy constructor; else the implicitly-declared copy
 * constructor ([class.copy.ctor]/6) is the one, which is trivial for those
 * classes ([class.copy.ctor]/11): it copies the object representation.
 */
/*
 * Before C++17, the copy or move constructor that copies a prvalue of class
 * c into the object ([class.copy.elision]/1: elided or not).  A
 * constructor X(cv X&, ...) or X(cv X&&, ...) of an implicit instantiation
 * whose later parameters all have default arguments that failed for the
 * class's arguments ([temp.inst]/5: instantiated when "the function is
 * called in a context that requires the value of the default argument") is
 * an error when chosen (SemaCXX/default-arg-closures.cpp: throw
 * DependentDefaultCopyArg<int>()), or not analysed when the failure was
 * not.  A move constructor with known defaults is chosen over it for the
 * rvalue ([over.ics.rank]/3.2.3); constructor templates are not followed.
 */
AnalysisResult SemanticAnalysis::elided_copy_default_arguments(SyntaxRef at,
                                                               EntityIndex c)
{
    const Entity &x = entity_table[c];
    if (x.details().constructor_template || x.details().constructor_templates)
        return AnalysisResult::WellFormed;
    EntityIndex failed;
    bool known_move = false;
    for (EntityIndex k : constructors_of(x)) {
        const struct Type &f = type_table[entity_table[k].type.unqualified()];
        if (!f.parameter_count)
            continue;
        const struct Type &p =
            type_table[type_table
                           .parameters(entity_table[k].type.unqualified())[0]
                           .unqualified()];
        if ((p.kind != Type::Kind::LvalueReference &&
             p.kind != Type::Kind::RvalueReference) ||
            p.operand.unqualified() != x.type.unqualified())
            continue;
        if (entity_table[k].unknown_defaults && f.parameter_count > 1 &&
            entity_table[k].details().unknown_defaults_from == 1 &&
            !entity_table[k].details().unknown_defaults_through) {
            failed = k;
            continue;
        }
        if (p.kind == Type::Kind::RvalueReference &&
            copy_or_move_constructor(c, k))
            known_move = true;
    }
    if (!failed || known_move)
        return AnalysisResult::WellFormed;
    if (entity_table[failed].defaults_ill_formed)
        return ill_formed(at,
                          "a default argument of the copy constructor that "
                          "copies the prvalue is ill-formed for the class's "
                          "template arguments",
                          "temp.inst");
    return not_supported_because(
        at, "dcl.fct.default",
        "a copy of a prvalue whose copy constructor needs default arguments "
        "that were not analysed");
}

AnalysisResult SemanticAnalysis::class_initialization(SyntaxRef at,
                                                      ExpressionMeaning &m,
                                                      QualifiedType type,
                                                      bool direct,
                                                      InitializedValue &result)
{
    /* [temp.inst]/2: the constructors initialization uses: a specialization
       named only is defined here */
    require_complete(type);
    require_complete(m.type);
    const struct Type target = type_table[type.unqualified()];
    AnalysisResult r = AnalysisResult::WellFormed;
    if (entity_table[target.entity].kind != Entity::Kind::ClassType) {
        /* ([temp.inst]/1: a specialization whose implicit instantiation
           this declaration found ill-formed) */
        InstantiationRef made = entity_table[target.entity].instantiation;
        if (made && instantiations[made].class_ill_formed &&
            instantiations[made].failed_in == current_declaration)
            return ill_formed(at,
                              "the class specialization initialized is "
                              "ill-formed",
                              "temp.inst");
        return not_supported_because(
            at, "dcl.init", "initialization of a class that was not analysed");
    }
    bool same = m.type.unqualified() == type.unqualified();
    /* (the class came from a conversion function, [dcl.init]/17.6.3) */
    bool converted_by_function = false;
    bool related = false;
    if (type_table[m.type.unqualified()].kind == Type::Kind::ClassType &&
        !same) {
        bool ambiguous = false;
        related = base_step(type_table[m.type.unqualified()].entity,
                            target.entity, ambiguous) != 0;
    }
    /* (a class's converting constructor template taking another
       specialization of its own template, BigInt(const BigInt<O> &), is the
       better candidate than a conversion function of the source, which
       [over.match.best] then does not call) */
    bool sibling_constructor = false;
    if (type_table[m.type.unqualified()].kind == Type::Kind::ClassType && !same)
        sibling_constructor = sibling_specialization_constructor(
            target.entity, type_table[m.type.unqualified()].entity);
    if (type_table[m.type.unqualified()].kind == Type::Kind::ClassType &&
        !same && !related && !sibling_constructor) {
        /* [dcl.init]/17.6.3, [over.match.copy]/1.2: the conversion
           functions of the source class are candidates too, and in a
           direct-initialization ([over.match.ctor]) a constructor's
           parameter may be initialized by one.  The one conversion
           function that yields the class, no converting constructor
           viable beside it, is called ([over.match.conv]), its result
           initializing the object; else not analysed */
        QualifiedType unqualified =
            QualifiedType::make(type.unqualified(), cv_none);
        ConversionSequence found;
        bool cannot_tell = false;
        bool to_class =
            conversion_function_to_class(m, unqualified, found, cannot_tell);
        /* [over.match.ctor], [over.best.ics]/4: in a direct-initialization
           a converting constructor that [over.match.copy] finds beside the
           conversion function binds the argument by a standard conversion
           sequence, better than the copy constructor's user-defined one
           through the conversion function: the constructors decide (cwg243's
           A a1(b) with A(B) and B's operator A) */
        if (to_class && direct) {
            ScopedValue<bool> copying(copy_initializing_class, true);
            ConversionSequence s = class_sequence(m, unqualified, true);
            if (s.kind == ConversionSequence::Form::UserDefined &&
                (s.ambiguous || s.function != found.function))
                to_class = false;
        }
        /* before C++17 ([over.match.ctor], [over.best.ics]/4) the
           constructors of a direct-initialization take the argument by
           user-defined conversions too: one through another conversion
           function (F(int) by operator int beside the copy constructor by
           operator F) is indistinguishable from the copy, and the
           initialization is ambiguous ([over.ics.rank]/3.3); one by a
           standard conversion is better, and the constructors decide.  A
           constructor template, or one of several parameters, is not
           followed */
        if (to_class && direct &&
            tokens.files.behavior.edition < StandardEdition::Cplusplus17) {
            bool other_function = false, unknown = false;
            if (has_user_constructor_template(target.entity))
                unknown = true;
            for (EntityIndex k =
                     entity_table[target.entity].details().first_constructor;
                 k; k = entity_table[k].details().next_constructor) {
                if (copy_or_move_constructor(target.entity, k))
                    continue;
                const struct Type &signature =
                    type_table[entity_table[k].type.unqualified()];
                if (!signature.parameter_count && !signature.variadic)
                    continue;
                if (signature.parameter_count != 1 || signature.variadic) {
                    unknown = true;
                    continue;
                }
                ConversionSequence p = implicit_conversion_sequence(
                    m,
                    type_table.parameters(
                        entity_table[k].type.unqualified())[0],
                    true);
                if (p.kind == ConversionSequence::Form::Bad)
                    continue;
                if (p.kind == ConversionSequence::Form::Standard &&
                    !p.ambiguous) {
                    to_class = false;
                    break;
                }
                if (p.kind == ConversionSequence::Form::UserDefined &&
                    !p.ambiguous && !p.user_defined_if_viable && p.function &&
                    p.function != found.function)
                    other_function = true;
                else
                    unknown = true;
            }
            if (to_class && unknown)
                return not_supported_because(
                    at, "over.match.ctor",
                    "a direct-initialization whose constructors take the "
                    "argument in ways not followed");
            if (to_class && other_function)
                return ill_formed(at,
                                  "the direct-initialization is ambiguous: a "
                                  "constructor taking the argument through "
                                  "another conversion function is no worse "
                                  "than the copy",
                                  "over.match.best");
        }
        if (to_class) {
            ScopedValue<bool> copying(copy_initializing_class, !direct);
            ConversionSequence s = class_sequence(m, unqualified, true);
            /* before C++17 the result, a prvalue, initializes the object
               by its copy constructor (the move one since C++11), which
               may be elided but shall be usable ([dcl.init]/17.6.3,
               [class.copy.elision]/1); the elided call is the C++17
               initialization.  One analysis does not follow: not
               analysed */
            bool temporary_copy_usable = true;
            if (tokens.files.behavior.edition < StandardEdition::Cplusplus17) {
                bool non_throwing = true;
                /* (a volatile result binds to no implicit copy
                   constructor's const T&; a ref-qualified conversion
                   function, [ext:clang_later_edition_features] before
                   C++11, chosen for a returned local treated as an rvalue
                   first) */
                QualifiedType yielded =
                    type_table[entity_table[found.function].type.unqualified()]
                        .operand;
                const struct Type &rt = type_table[yielded.unqualified()];
                if (rt.kind == Type::Kind::LvalueReference ||
                    rt.kind == Type::Kind::RvalueReference)
                    yielded = rt.operand;
                /* [class.copy.ctor]/7: the implicit copy constructor's
                   const T& (and the move one's T&&) binds no volatile
                   object ([dcl.init.ref]/5): CWG 59's convert_to<const
                   volatile A>, clang's "no viable constructor copying" */
                if (yielded.cv().has(cv_volatile) &&
                    !has_user_constructor_template(target.entity) &&
                    !declares_copy_constructor(target.entity) &&
                    !user_declares_move_constructor(target.entity))
                    return ill_formed(at,
                                      "the copy of a volatile result has no "
                                      "viable constructor",
                                      "class.copy.ctor");
                /* a const result binds to no T&&, and a user's move
                   constructor deletes the implicit copy one */
                if (yielded.cv().has(cv_const) &&
                    !has_user_constructor_template(target.entity) &&
                    !declares_copy_constructor(target.entity) &&
                    user_declares_move_constructor(target.entity))
                    return ill_formed(at,
                                      "the copy of a const result has no "
                                      "viable constructor",
                                      "class.copy.ctor");
                /* (a ref-qualifier chose the function: its result is
                   copied as any other's) */
                if (yielded.cv().has(cv_volatile))
                    return not_supported_because(
                        at, "over.match.copy",
                        "a conversion function in this copy-initialization");
                /* (a deleted implicit copy constructor copies no bytes,
                   unless the implicit move one does) */
                temporary_copy_usable =
                    (copies_bytes(target.entity) &&
                     (!entity_table[target.entity].implicit_copy_deleted ||
                      trivial_implicit_move_declared(target.entity))) ||
                    value_parameter_constructible(
                        target.entity,
                        /* a const result binds to no T&& */
                        tokens.files.behavior.has(
                            LanguageFeature::RvalueReferences) &&
                            !yielded.cv().has(cv_const),
                        non_throwing);
            }
            /* [class.copy.ctor]/1, [dcl.init.ref]/5: a class whose only
               constructors are copy constructors taking X& (C(C&), CWG
               177) has none the prvalue result binds to */
            Type::Kind returned =
                type_table
                    [type_table[entity_table[found.function].type.unqualified()]
                         .operand.unqualified()]
                        .kind;
            /* a reference to const binds to no X& either */
            bool const_glvalue = false;
            if (returned == Type::Kind::LvalueReference) {
                const TypeIndex function_type =
                    entity_table[found.function].type.unqualified();
                const QualifiedType reference =
                    type_table[function_type].operand;
                const_glvalue =
                    type_table[reference.unqualified()].operand.cv().has(
                        cv_const);
            }
            if (!temporary_copy_usable &&
                (const_glvalue || (returned != Type::Kind::LvalueReference &&
                                   returned != Type::Kind::RvalueReference)) &&
                !has_user_constructor_template(target.entity)) {
                bool only_nonconst_copies = false, nonconst_copy = false;
                for (EntityIndex f : constructors_of(target.entity)) {
                    /* (a default constructor copies nothing; X(...) takes
                       the result) */
                    const struct Type &signature =
                        type_table[entity_table[f].type.unqualified()];
                    if (!signature.parameter_count && !signature.variadic)
                        continue;
                    only_nonconst_copies = false;
                    if (!copy_or_move_constructor(target.entity, f)) {
                        /* [over.best.ics]/4: the temporary's copy is a
                           second step that takes no user-defined
                           conversion, so a constructor whose parameter is
                           of an unrelated class or of no class type (B(C)
                           beside B's operator C, CWG84) is not viable */
                        if (signature.parameter_count &&
                            !constructor_parameter_related(target.entity, f)) {
                            only_nonconst_copies = true;
                            continue;
                        }
                        break;
                    }
                    const struct Type &p =
                        type_table[type_table
                                       .parameters(entity_table[f]
                                                       .type.unqualified())[0]
                                       .unqualified()];
                    if (p.kind != Type::Kind::LvalueReference ||
                        p.operand.cv().has(cv_const))
                        break;
                    only_nonconst_copies = nonconst_copy = true;
                }
                if (only_nonconst_copies && nonconst_copy)
                    return ill_formed(at,
                                      "the copy of the conversion's result "
                                      "has no viable constructor",
                                      "class.copy.ctor");
            }
            /* (a glvalue result is copied by the constructor overload
               resolution below, [dcl.init]/17.6.2) */
            bool glvalue_result = returned == Type::Kind::LvalueReference ||
                                  returned == Type::Kind::RvalueReference;
            /* [over.match.copy]/1, [over.best.ics]/10: a converting
               constructor and a conversion function that neither is
               better than: the copy-initialization is ambiguous */
            if (!direct && s.kind == ConversionSequence::Form::UserDefined &&
                s.ambiguous)
                return ill_formed(at,
                                  "the conversion to the class is ambiguous",
                                  "over.match.copy");
            if ((!temporary_copy_usable && !glvalue_result) ||
                s.kind != ConversionSequence::Form::UserDefined ||
                s.ambiguous || s.function != found.function)
                return not_supported_because(
                    at, "over.match.copy",
                    "a conversion function in this copy-initialization");
            VTRY_VALUE(converted,
                       conversion_function_call(at, m, unqualified, direct));
            /* [over.match.copy]/1.2: a conversion function yielding
               "cv2 T or a class derived from T" (a reference to one): its
               result's T subobject initializes the object (APSIntPtr's
               operator const APSInt & for an APInt) */
            const struct Type &yielded = type_table[m.type.unqualified()];
            /* (a prvalue of the derived class too: the copy constructor's
               const T& binds its T subobject, [dcl.init]/17.6.3) */
            if (converted && m.type.unqualified() != type.unqualified() &&
                yielded.kind == Type::Kind::ClassType &&
                derived_from(yielded.entity, target.entity)) {
                VTRY(b, to_base(first_token(at), target.entity, m));
            }
            if (!converted || m.type.unqualified() != type.unqualified())
                return not_supported_because(
                    at, "over.match.copy",
                    "a conversion function that does not yield the class");
            /* a volatile glvalue result is then copied by a constructor,
               which the implicit ones are not viable for ([class.copy.ctor]/7):
               not analysed */
            if (m.category != ValueCategory::Prvalue &&
                m.type.cv().has(cv_volatile))
                return not_supported_because(
                    at, "over.match.copy",
                    "a conversion function yielding a volatile glvalue");
            same = true;
            /* /17.6.3: the call's result "is then used to direct-initialize"
               the object: explicit constructors are candidates */
            converted_by_function = true;
        } else if (cannot_tell) {
            return not_supported_because(
                at, "over.match.copy",
                "conversion functions that cannot be decided");
        }
    }
    if (direct && !same &&
        type_table[m.type.unqualified()].kind == Type::Kind::ClassType) {
        /* [dcl.init]/17.6.2, CWG 2327: direct-initialization of a class
           from a single expression of another class type with an explicit
           conversion function to the target class (e.g. FMT_STRING) */
        QualifiedType unqualified =
            QualifiedType::make(type.unqualified(), cv_none);
        bool ambiguous = false, unknown = false;
        EntityIndex conv =
            conversion_function_for(m, unqualified, true, ambiguous, unknown);
        if (conv && entity_table[conv].explicit_ && !ambiguous && !unknown &&
            !sibling_constructor) {
            VTRY_VALUE(converted,
                       conversion_function_call(at, m, unqualified, true));
            if (converted && m.type.unqualified() == type.unqualified())
                same = true;
        }
    }
    /* before C++17 a prvalue of the class initializes the object by its
       copy or move constructor, which may be elided ([class.copy.elision]/1)
       but is called all the same: the default arguments it needs are
       instantiated ([temp.inst]/5, /13; clang's "in instantiation of
       default function argument expression") */
    if (same && m.category == ValueCategory::Prvalue &&
        tokens.files.behavior.edition < StandardEdition::Cplusplus17) {
        VTRY_SET(r, elided_copy_default_arguments(at, target.entity));
    }
    if (!(same && m.category == ValueCategory::Prvalue) &&
        (entity_table[target.entity].details().first_constructor ||
         entity_table[target.entity].details().constructor_templates ||
         /* its deleted implicit copy constructor (construct) */
         entity_table[target.entity].implicit_copy_deleted)) {
        /* /17.6.2 by [over.match.ctor]; /17.6.3: a user-defined
           conversion by a converting constructor ([class.conv.ctor]),
           whose result initializes the object (the copy elided) */
        OwnedArray<ExpressionMeaning> arguments;
        arguments.append(m);
        bool through_temporary =
            !direct && !same && !related &&
            tokens.files.behavior.edition < StandardEdition::Cplusplus17;
        if (!through_temporary)
            return construct(at, type, arguments, {}, result,
                             !direct && !converted_by_function);
        VTRY(converted, construct(at, type, arguments, {}, result, true));
        /* before C++17 ([dcl.init]/17.6.3 of C++14, /14 of C++03) the
           converting constructor's result is a temporary that then
           direct-initializes the object: that copy (the move one since
           C++11) may be elided ([class.copy.elision]/1) but shall be
           accessible and not deleted ([class.temporary]/1 of C++03: "all
           the semantic restrictions must be respected"); clang's "calling a
           private constructor" */
        ExpressionMeaning temporary =
            declval_meaning(QualifiedType::make(type.unqualified(), cv_none));
        /* (moved from since C++11: an xvalue tells construct so) */
        temporary.category = ValueCategory::Prvalue;
        if (tokens.files.behavior.has(LanguageFeature::RvalueReferences))
            temporary.category = ValueCategory::Xvalue;
        OwnedArray<ExpressionMeaning> copied;
        copied.append(temporary);
        InitializedValue elided;
        return construct(at, type, copied, {}, elided, false);
    }
    bool ambiguous = false;
    if (!same &&
        type_table[m.type.unqualified()].kind == Type::Kind::ClassType &&
        base_step(type_table[m.type.unqualified()].entity, target.entity,
                  ambiguous)) {
        /* the implicit copy constructor's const T& bound to the base
           class subobject of the derived object */
        if (!copies_bytes(target.entity))
            return not_supported_because(
                at, "class.copy.ctor",
                "a derived-to-base copy that is not a byte copy");
        VTRY_SET(r, to_base(at.first_token(), target.entity, m, true, true));
        same = true;
    }
    if (!same && direct &&
        tokens.files.behavior.edition >= StandardEdition::Cplusplus20 &&
        is_aggregate(target.entity)) {
        OwnedArray<ExpressionMeaning> arguments;
        arguments.append(m);
        return parenthesized_aggregate_initialization(at, type, arguments,
                                                      result);
    }
    if (!same && !direct &&
        type_table[m.type.unqualified()].kind == Type::Kind::ClassType) {
        /* [over.match.copy]/1.2: "When initializing a temporary to be bound
           to the first parameter of a constructor ... or in copy-initialization
           of a class by user-defined conversion, ... conversion functions
           that are not explicit": the one explicit conversion function that
           yields the class is no candidate, and nothing else is one
           (no constructor above, no base class) */
        QualifiedType unqualified =
            QualifiedType::make(type.unqualified(), cv_none);
        bool conv_ambiguous = false, unknown = false;
        EntityIndex conv = conversion_function_for(m, unqualified, true,
                                                   conv_ambiguous, unknown);
        if (conv && entity_table[conv].explicit_ && !conv_ambiguous &&
            !unknown && !entity_table[target.entity].details().base_count)
            return ill_formed(at,
                              "no conversion function candidate for "
                              "copy-initialization: an explicit conversion "
                              "function is not one",
                              "over.match.copy");
    }
    /* /17.6.3: "If the conversion cannot be done or is ambiguous, the
       initialization is ill-formed": a copy-initialization of a class
       with no constructor from a non-class, or with no base class either
       from an unrelated class none of whose conversion functions yields it
       (above), where a
       substitution is tried
       (is_assignable<S&, const U> of libc++ and json: false; elsewhere an
       overload candidate the analysis takes for this one may be the
       cause); other forms not analysed */
    /* (outside a substitution, one from a scalar, and in a translation unit
       with no error yet: a class source's conversion functions are not all
       analysed here, and clang [impl.clang] does not follow an error with this one when
       a class it names is broken) */
    bool scalar_source =
        type_table[m.type.unqualified()].kind == Type::Kind::Fundamental ||
        type_table[m.type.unqualified()].kind == Type::Kind::Pointer;
    /* (one whose definition reported no error and that has no base: no
       earlier error can have left it broken) */
    bool plain = scalar_source &&
                 !entity_table[target.entity].details().base_count &&
                 entity_table[target.entity].details().size &&
                 !class_defined_with_errors(target.entity);
    if (!same && !direct &&
        type_table[m.type.unqualified()].kind != Type::Kind::None &&
        (substituting ||
         (scalar_source && (!diagnostics.error_count || plain))) &&
        (type_table[m.type.unqualified()].kind != Type::Kind::ClassType ||
         !entity_table[target.entity].details().base_count))
        return ill_formed(at,
                          "the initialization is ill-formed if the "
                          "conversion cannot be done",
                          "dcl.init");
    /* a class source that has no conversion function, to a class with
       no constructor but the implicit ones and unrelated to it: no
       conversion exists ([over.match.copy]/1, [class.conv]) */
    if (!same && !related &&
        type_table[m.type.unqualified()].kind == Type::Kind::ClassType &&
        no_class_conversion(type_table[m.type.unqualified()].entity,
                            target.entity, m.category))
        return ill_formed(at,
                          "the initialization is ill-formed if the "
                          "conversion cannot be done",
                          "dcl.init");
    if (!same) {
        AnalysisResult refused = not_supported_because(
            at, "dcl.init", "a class initialized from this other type");
        /* [impl.clang] a scalar to a class whose definition had errors
           (a member it may have lacked): a follow-on of those errors */
        if (scalar_source && class_defined_with_errors(target.entity))
            unsupported[unsupported.size() - 1].follows_error = true;
        return refused;
    }
    VTRY_SET(r, operand_value(at, m));
    result.evaluation = Constness::Unknown;
    result.value = 0;
    result.node = m.node;
    return AnalysisResult::WellFormed;
}

/*
 * [dcl.init]/17.7: "Otherwise, if the source type is a (possibly
 * cv-qualified) class type, conversion functions are considered"; /17.9:
 * "Otherwise, the initial value of the object being initialized is the
 * (possibly converted) value of the initializer expression.  A standard
 * conversion sequence ([conv]) will be used, if necessary, to convert the
 * initializer expression to the cv-unqualified version of the destination
 * type"; a narrowing conversion in a list-initialization is ill-formed
 * ([dcl.init.list]/3.9).  /17.8 (nullptr to bool) is implicit_conversion's.
 */
AnalysisResult SemanticAnalysis::scalar_initialization(SyntaxRef at,
                                                       ExpressionMeaning &m,
                                                       QualifiedType type,
                                                       InitForm form,
                                                       InitializedValue &result)
{
    bool direct = is_direct(form);
    const struct Type target = type_table[type.unqualified()];
    AnalysisResult r = AnalysisResult::WellFormed;
    /* [ext:clang_blocks] a block pointer from a block pointer of its type;
       [impl.clang] one of another function type does not convert
       ("cannot initialize a variable of type ... with an rvalue of type
       ...") */
    if (target.kind == Type::Kind::BlockPointer &&
        type_table[m.type.unqualified()].kind == Type::Kind::BlockPointer) {
        if (!(m.type.unqualified() == type.unqualified()))
            return ill_formed(at,
                              "a block pointer initialized from a block "
                              "pointer of another type",
                              "ext.clang");
        VTRY_SET(r, operand_value(at, m));
        result.evaluation = Constness::Unknown;
        result.value = 0;
        result.node = m.node;
        return AnalysisResult::WellFormed;
    }
    if (target.kind != Type::Kind::Fundamental &&
        target.kind != Type::Kind::BitInt &&
        target.kind != Type::Kind::Pointer &&
        target.kind != Type::Kind::PointerToMember && !enumeration_of(type))
        return not_supported_because(
            at, "dcl.init", "a scalar initialization of this target type");
    if (type_table[m.type.unqualified()].kind == Type::Kind::ClassType) {
        /* [dcl.init]/17.7: by a conversion function */
        Constness object = m.evaluation;
        bool object_glvalue = m.category != ValueCategory::Prvalue;
        VTRY_VALUE(converted, conversion_function_call(at, m, type, direct));
        /* [expr.const]/5: the call on a glvalue that is no constant
           expression is none either (libc++'s variant narrowing check of
           std::declval<R>() with R's operator unsigned); a class prvalue's
           (Alt()) may be one */
        if (converted && m.evaluation == Constness::Unknown &&
            object == Constness::NotConstant && object_glvalue)
            m.evaluation = Constness::NotConstant;
    }
    if (target.kind == Type::Kind::Fundamental &&
        target.fundamental == FundamentalType::Void)
        return not_supported_because(at, "dcl.init", "initialization of void");
    if (target.kind == Type::Kind::Fundamental &&
        target.fundamental == FundamentalType::BuiltinVaList) {
        /* [impl.clang] a va_list is initialized from a va_list only (a
           copy, as va_copy's) */
        return same_type_copy(at, m, type, Constness::NotConstant, result);
    }
    unsigned bit_field_width = m.bit_field_width;
    VTRY_SET(r, operand_value(at, m));
    if (is_list(form) &&
        tokens.files.behavior.has(LanguageFeature::ListInitialization)) {
        bool narrows = false;
        VTRY_SET(r, narrowing(at, m, type, narrows, bit_field_width));
        /* [ext:microsoft_narrowing] clang accepts a narrowing conversion when it
           emulates a -fms-compatibility-version before 19.00 (-fms-extensions
           on another target); the MSVC target's is 19.52, where it is the
           error of the standard */
        if (narrows && tokens.files.behavior.microsoft_extensions &&
            !tokens.files.behavior.microsoft_abi)
            return not_supported_because(
                at, "dcl.init.list",
                "a narrowing conversion under Microsoft extensions");
        if (narrows) {
            VTRY_SET(r, extension_used(DiagnosticId::SemaNarrowing,
                                       at.first_token()));
        }
    }
    VTRY_SET(r, implicit_conversion(at, m, type, direct));
    result.evaluation = m.evaluation;
    result.value = m.value;
    result.node = m.node;
    return AnalysisResult::WellFormed;
}

/*
 * [dcl.init.list]/3: "List-initialization of an object or reference of type
 * T is defined as follows: ..."  For the types analysis has: an array
 * (aggregate initialization, [dcl.init.aggr]), or a scalar ("if the
 * initializer list has a single element of type E ... the object or
 * reference is initialized from that element"; "Otherwise, if the
 * initializer list has no elements, the object is value-initialized";
 * "Otherwise, the program is ill-formed").
 */
AnalysisResult SemanticAnalysis::list_initialization(SyntaxRef list,
                                                     QualifiedType &type,
                                                     bool direct,
                                                     InitializedValue &result)
{
    OwnedArray<SyntaxElement> clauses;
    OwnedArray<uint32_t> packs;
    DesignationSet designations;
    VTRY(gathered, list_clauses(list, clauses, packs, designations));
    /* the expansions are known to the aggregate and constructor paths:
       another type's clauses are analysed without them */
    bool expanded = false;
    for (unsigned int pack : packs)
        if (pack != no_expansion)
            expanded = true;
    Type::Kind target = type_table[type.unqualified()].kind;
    /* [dcl.init.list]/3.10: a reference to an aggregate or class binds a
       temporary list-initialized as that type */
    Type::Kind elements_of = target;
    if (target == Type::Kind::LvalueReference ||
        target == Type::Kind::RvalueReference)
        elements_of =
            type_table[type_table[type.unqualified()].operand.unqualified()]
                .kind;
    /* ([ext:gnu_vector_size] a vector's elements as an array's) */
    if (expanded &&
        (designations.any || (elements_of != Type::Kind::Array &&
                              elements_of != Type::Kind::ClassType &&
                              !is_vector_kind(elements_of))))
        return not_supported_because(
            list, "temp.variadic",
            "a designated or scalar list with a pack expansion");
    Optional<const OwnedArray<uint32_t> &> saved = clause_packs;
    clause_packs = none_value;
    if (expanded)
        clause_packs = packs;
    AnalysisResult r{};
    /* (an rvalue reference to a union is not followed: the constant
       evaluator misses a read of its inactive member) */
    bool binds_temporary = false;
    if (target == Type::Kind::LvalueReference)
        binds_temporary =
            type_table[type.unqualified()].operand.cv().has(cv_const);
    else if (target == Type::Kind::RvalueReference) {
        const struct Type &referred =
            type_table[type_table[type.unqualified()].operand.unqualified()];
        binds_temporary = referred.kind == Type::Kind::ClassType &&
                          !entity_table[referred.entity].union_;
    }
    if (designations.any && binds_temporary) {
        /* [dcl.init.list]/3.10, [impl.clang] for a designated list: a
           prvalue of the referenced aggregate, which the reference binds */
        QualifiedType prvalue = QualifiedType::make(
            type_table[type.unqualified()].operand.unqualified(), cv_none);
        InitializedValue made;
        r = designated_list_initialization(list, clauses, designations, prvalue,
                                           made);
        if (r == AnalysisResult::WellFormed) {
            ExpressionMeaning m;
            m.type = prvalue;
            m.category = ValueCategory::Prvalue;
            m.evaluation = made.evaluation;
            m.value = made.value;
            m.node = made.node;
            r = initialize_with(list, m, type, InitForm::Direct).into(result);
        }
    } else if (designations.any) {
        r = designated_list_initialization(list, clauses, designations, type,
                                           result);
    } else {
        r = list_initialization_of(list, clauses, type, direct, result);
    }
    clause_packs = saved;
    return r;
}

void SemanticAnalysis::append_clause(SyntaxElement clause,
                                     const SyntaxElement *chain, uint32_t count,
                                     OwnedArray<SyntaxElement> &clauses,
                                     Optional<OwnedArray<uint32_t> &> packs,
                                     uint32_t pack,
                                     Optional<DesignationSet &> designated)
{
    clauses.append(clause);
    if (packs)
        packs.value().append(pack);
    if (!designated)
        return;
    ClauseDesignation d;
    d.first = designated.value().pool.size();
    d.count = count;
    for (uint32_t i = 0; i < count; i++)
        designated.value().pool.append(chain[i]);
    designated.value().of.append(d);
    if (count)
        designated.value().any = true;
}

/*
 * The initializer-clauses among the children of node, in order.  A clause
 * followed by an ellipsis is [temp.variadic]/7 a pack expansion: its
 * pattern once for each element of the pack(s) it expands ([dcl.init.aggr]/
 * 4.2: the clauses of the list are those after expansion).  A designated
 * clause ([dcl.init.aggr]/3.1: ". identifier" and its initializer, or
 * [ext:gnu_designated_initializers]'s designation and clause) is the
 * clause of its initializer with its designators kept in designated; a
 * caller that gives none does not analyse designators.
 */
AnalysisResult
SemanticAnalysis::gather_clauses(SyntaxRef list, SyntaxRef node,
                                 OwnedArray<SyntaxElement> &clauses,
                                 Optional<OwnedArray<uint32_t> &> packs,
                                 Optional<DesignationSet &> designated)
{
    size_t n = node.size();
    /* [ext:gnu_designated_initializers]: the designation before the clause
       that follows it */
    OwnedArray<SyntaxElement> pending;
    OwnedArray<SyntaxElement> part;
    listed_elements(node, part);
    for (size_t k = 0; k < n; k++) {
        SyntaxElement c = part[static_cast<uint32_t>(k)];
        if (c.is(PreprocessingOpOrPunc::LeftBrace,
                 PreprocessingOpOrPunc::RightBrace,
                 PreprocessingOpOrPunc::Comma, PreprocessingOpOrPunc::Ellipsis))
            continue;
        if (c.is(SyntaxKind::InitializerList,
                 SyntaxKind::DesignatedInitializerList,
                 SyntaxKind::GnuInitializerList)) {
            VTRY(r, gather_clauses(list, c, clauses, packs, designated));
            continue;
        }
        if (c.is(SyntaxKind::DesignatedInitializerClause)) {
            /* designator brace-or-equal-initializer: ". identifier" and
               "= initializer-clause", or a braced-init-list */
            if (!designated)
                return not_supported_because(
                    list, "dcl.init.aggr",
                    "a designator where none is allowed");
            SyntaxElement initializer = first_element(c.elements(1));
            if (initializer.is(SyntaxKind::BraceOrEqualInitializer))
                initializer = first_element(initializer.elements(1));
            SyntaxElement chain = first_element(c.elements());
            append_clause(initializer, &chain, 1, clauses, packs, no_expansion,
                          designated);
            continue;
        }
        if (c.is(SyntaxKind::GnuDesignation)) {
            if (!designated)
                return ill_formed(list,
                                  "a GNU designator where none is allowed",
                                  "dcl.init.aggr");
            pending.clear();
            for (SyntaxElement d : c.elements()) {
                if (d.is(SyntaxKind::Designator) || d.is_identifier())
                    pending.append(d);
            }
            continue;
        }
        /* (a lambda-expression is a primary-expression, [expr.prim.lambda];
           a simple-template-id an id-expression, [expr.prim.id]/1: a
           variable template's specialization, libc++'s
           {__trait<_Types, ...>...} in <variant>) */
        if (c.is_node() && !syntax_kind_is_expression(c.kind()) &&
            !c.is(SyntaxKind::BracedInitList) &&
            !c.is(SyntaxKind::LambdaExpression) &&
            !c.is(SyntaxKind::SimpleTemplateId))
            return not_supported_because(
                list, "dcl.init.aggr",
                "an unexpected node in an initializer list");
        uint32_t count = 1;
        bool expansion = k + 1 < n && part[static_cast<uint32_t>(k + 1)].is(
                                          PreprocessingOpOrPunc::Ellipsis);
        if (expansion) {
            TokenIndex first_t = {}, end_t = {};
            if (c.is_token()) {
                first_t = c.token();
                end_t = first_t + 1;
            } else {
                first_t = c.first_token();
                end_t = c.end_token();
            }
            if (!packs || !pending.empty() ||
                !expansion_count(first_t, end_t, count))
                return not_supported_because(
                    list, "temp.variadic",
                    "a pack expansion in this initializer list");
        }
        for (uint32_t i = 0; i < count; i++) {
            uint32_t pack = no_expansion;
            if (expansion)
                pack = i;
            append_clause(c, pending.data(), pending.size(), clauses, packs,
                          pack, designated);
        }
        pending.clear();
    }
    return AnalysisResult::WellFormed;
}

AnalysisResult
SemanticAnalysis::list_clauses(SyntaxRef list,
                               OwnedArray<SyntaxElement> &clauses,
                               Optional<OwnedArray<uint32_t> &> packs,
                               Optional<DesignationSet &> designated)
{
    return gather_clauses(list, list, clauses, packs, designated);
}

/*
 * [dcl.init.list]/3: "List-initialization of an object or reference of type
 * T is defined as follows:" (the designated-initializer-list of (3.1) is
 * designated_list_initialization's).  By T's kind, one function each:
 * - an array: (3.3) a string-literal, (3.4) aggregate initialization,
 *   array_list_initialization;
 * - a class: (3.2), (3.4) to (3.7), class_list_initialization;
 * - a reference: (3.9), (3.10), reference_list_initialization;
 * - a scalar: (3.8), (3.9), (3.11), (3.12), scalar_list_initialization.
 */
AnalysisResult SemanticAnalysis::list_initialization_of(
    SyntaxRef list, const OwnedArray<SyntaxElement> &clauses,
    QualifiedType &type, bool direct, InitializedValue &result)
{
    switch (type_table[type.unqualified()].kind) {
    case Type::Kind::Array:
        return array_list_initialization(list, clauses, type, direct, result);
    case Type::Kind::ExtVector:
    case Type::Kind::Vector:
        /* [ext:gnu_vector_size] one clause that is a vector initializes
           the whole of it */
        if (clauses.size() == 1 && !clause_packs &&
            !clauses[0].is(SyntaxKind::BracedInitList)) {
            ExpressionMeaning e;
            VTRY(r, expression(clauses[0], e));
            if (is_vector_kind(type_table[e.type.unqualified()].kind))
                return initialize_with(clauses[0], e, type, InitForm::CopyList)
                    .into(result);
        }
        /* the elements in order, the rest zero */
        return element_list_initialization(list, clauses, type, result);
    case Type::Kind::Complex:
        /* (clang's extension: {real, imaginary}, one complex clause the
           whole of it) */
        if (clauses.size() == 1 && !clause_packs &&
            !clauses[0].is(SyntaxKind::BracedInitList)) {
            ExpressionMeaning e;
            VTRY(r, expression(clauses[0], e));
            if (type_table[e.type.unqualified()].kind == Type::Kind::Complex)
                return initialize_with(clauses[0], e, type, InitForm::CopyList)
                    .into(result);
        }
        return complex_list_initialization(list, clauses, type, result);
    case Type::Kind::ClassType:
        return class_list_initialization(list, clauses, type, direct, result);
    case Type::Kind::LvalueReference:
    case Type::Kind::RvalueReference:
        return reference_list_initialization(list, clauses, type, direct,
                                             result);
    case Type::Kind::Atomic: {
        /* [ext:clang_atomic] an atomic of class type from a braced list:
           its one clause an expression of that class, which initializes
           the object as the class's ({X(0)}); any other list is clang's
           "illegal initializer type" */
        QualifiedType value = type_table[type.unqualified()].operand;
        if (type_table[value.unqualified()].kind != Type::Kind::ClassType)
            return scalar_list_initialization(list, clauses, type, direct,
                                              result);
        if (clauses.size() == 1 && !clause_packs &&
            !clauses[0].is(SyntaxKind::BracedInitList)) {
            ExpressionMeaning e;
            VTRY(r, expression(clauses[0], e));
            if (e.type.unqualified() == value.unqualified()) {
                InitForm form = InitForm::Copy;
                if (direct)
                    form = InitForm::Direct;
                return initialize_with(clauses[0], e, type, form).into(result);
            }
        }
        return ill_formed(list, "illegal initializer type for an _Atomic",
                          "dcl.init.list");
    }
    default:
        return scalar_list_initialization(list, clauses, type, direct, result);
    }
}

/* (clang's extension) _Complex T from {real, imaginary}: each part
   list-initialized from its clause as a T, an omitted one
   value-initialized */
AnalysisResult SemanticAnalysis::complex_list_initialization(
    SyntaxRef list, const OwnedArray<SyntaxElement> &clauses,
    QualifiedType type, InitializedValue &result)
{
    if (clauses.size() > 2)
        return ill_formed(list, "excess elements in scalar initializer",
                          "dcl.init.list");
    QualifiedType part = type_table[type.unqualified()].operand;
    std::array<InitializedValue, 2> parts;
    for (size_t i = 0; i < 2; i++) {
        if (i < clauses.size()) {
            OwnedArray<SyntaxElement> one;
            one.append(clauses[i]);
            VTRY(r,
                 scalar_list_initialization(list, one, part, false, parts[i]));
            continue;
        }
        /* (the omitted part: 0 converted, a value as the other part is) */
        ExpressionMeaning zero =
            integer_constant(FundamentalType::Int, 0, list.first_token());
        VTRY(r,
             initialize_with(list, zero, part, InitForm::Copy).into(parts[i]));
    }
    ExpressionMeaning m;
    m.type = QualifiedType::make(type.unqualified(), cv_none);
    m.category = ValueCategory::Prvalue;
    m.evaluation = combined_constness(parts[0].evaluation, parts[1].evaluation);
    m.beyond_integral_constant = true;
    m.node = expression_node(SemanticNode::Kind::ComplexValue, m,
                             list.first_token(), parts[0].node, parts[1].node);
    result = InitializedValue();
    result.node = m.node;
    result.evaluation = m.evaluation;
    return AnalysisResult::WellFormed;
}

/* [dcl.init.aggr]/4: the elements of an array (or a vector) initialized
   in order by the clauses, the rest as /5 says; too many clauses are
   ill-formed (/12) */
AnalysisResult SemanticAnalysis::element_list_initialization(
    SyntaxRef list, const OwnedArray<SyntaxElement> &clauses,
    QualifiedType type, InitializedValue &result)
{
    size_t next = 0;
    VTRY(r, aggregate_elements(list, clauses, next, type, result));
    result.node = semantics.with(
        result.node, [&](SemanticNode &changed) { changed.type = type; });
    return too_many_clauses(list, clauses, next);
}

/* [dcl.init.list]/3.3 and /3.4 for an array T */
AnalysisResult SemanticAnalysis::array_list_initialization(
    SyntaxRef list, const OwnedArray<SyntaxElement> &clauses,
    QualifiedType &type, bool direct, InitializedValue &result)
{
    const struct Type target = type_table[type.unqualified()];
    /* [dcl.init.list]/3.3: "if T is a character array and the
       initializer list has a single element that is an
       appropriately-typed string-literal, initialization is performed
       as described in that subclause" */
    if (clauses.size() == 1 &&
        is_unparenthesized_string_literal(tokens, clauses[0]) &&
        character_type(fundamental_of(target.operand)))
        return initialize_from(list, clauses[0], type,
                               initialization_form(direct, true), result);
    /* ... in parentheses: an extension (initialize_from) */
    if (clauses.size() == 1 && !clauses[0].is_token() &&
        character_type(fundamental_of(target.operand))) {
        SyntaxElement inner = clauses[0];
        while (inner.is(SyntaxKind::PrimaryExpression) && inner.size() == 3)
            inner = first_element(inner.elements(1));
        if (is_unparenthesized_string_literal(tokens, inner))
            return initialize_from(list, clauses[0], type,
                                   initialization_form(direct, true), result);
    }
    /* [dcl.init.aggr]/9: "An array of unknown bound initialized with a
       brace-enclosed initializer-list containing n initializer-clauses
       is defined as having n elements" */
    uint64_t bound = target.bound;
    QualifiedType element = target.operand;
    if (!target.bound_known) {
        bound = clauses.size();
        if (!bound) {
            VTRY(r, extension_used(DiagnosticId::SemaZeroLengthArray,
                                   list.first_token()));
        }
        type =
            QualifiedType::make(type_table.array_of(element, bound), type.cv());
    }
    if (target.bound_known || clauses.empty())
        return element_list_initialization(list, clauses, type, result);
    size_t next = 0;
    VTRY(r, aggregate_elements(list, clauses, next, type, result));
    /* the elements the clauses initialized, with brace elision */
    type = QualifiedType::make(
        type_table.array_of(element,
                            semantics[result.node]
                                .as<SemanticNode::Kind::InitializerList>()
                                .elements_count()),
        type.cv());
    result.node = semantics.with(
        result.node, [&](SemanticNode &changed) { changed.type = type; });
    return too_many_clauses(list, clauses, next);
}

/* [dcl.init.list]/3 for a scalar T: "(3.8) Otherwise, if T is an
   enumeration with a fixed underlying type ..."; "(3.9) Otherwise, if the
   initializer list has a single element of type E ..., the object ... is
   initialized from that element"; "(3.11) Otherwise, if the initializer
   list has no elements, the object is value-initialized"; "(3.12)
   Otherwise, the program is ill-formed." */
AnalysisResult SemanticAnalysis::scalar_list_initialization(
    SyntaxRef list, const OwnedArray<SyntaxElement> &clauses,
    QualifiedType type, bool direct, InitializedValue &result)
{
    const struct Type target = type_table[type.unqualified()];
    /* [impl.clang] no clause list-initializes an _Atomic scalar */
    if (target.kind == Type::Kind::Atomic && !clauses.empty() &&
        type_table[target.operand.unqualified()].kind ==
            Type::Kind::Fundamental)
        return ill_formed(list, "illegal initializer type for an _Atomic",
                          "dcl.init.list");
    if (target.kind != Type::Kind::Fundamental &&
        target.kind != Type::Kind::BitInt &&
        target.kind != Type::Kind::Pointer &&
        target.kind != Type::Kind::PointerToMember &&
        target.kind != Type::Kind::Enumeration)
        return not_supported_because(list, "dcl.init.list",
                                     "list-initialization of this type");
    if (clauses.empty()) {
        /* (3.11) value-initialization; [dcl.init]/8: to value-initialize a scalar is to zero-initialize
           it: the value 0, a null pointer, a null member pointer (whose
           value analysis does not keep) */
        result.evaluation = Constness::Constant;
        if (target.kind == Type::Kind::PointerToMember)
            result.evaluation = Constness::Unknown;
        result.value = 0;
        ExpressionMeaning zero;
        zero.type = QualifiedType::make(type.unqualified(), cv_none);
        zero.evaluation = result.evaluation;
        result.node =
            expression_node(SemanticNode::Kind::Zero, zero, list.first_token());
        return AnalysisResult::WellFormed;
    }
    /* (3.12) */
    if (clauses.size() > 1)
        return ill_formed(list,
                          "a scalar is list-initialized from a single "
                          "element, or from no element; otherwise, the "
                          "program is ill-formed",
                          "dcl.init.list");
    if (clauses[0].is(SyntaxKind::BracedInitList))
        /* braces around a scalar's initializer: clang's warning */
        return not_supported_because(
            list, "dcl.init.list", "extra braces around a scalar initializer");
    if (target.kind == Type::Kind::Enumeration) {
        ExpressionMeaning e;
        VTRY(r, target_expression(clauses[0], type, e));
        if (e.type.unqualified() == type.unqualified())
            return initialize_with(list, e, type,
                                   initialization_form(direct, true))
                .into(result);
        const EnumProperties &en = as_enumeration(target.entity)->properties();
        if (!direct || !en.fixed_underlying ||
            en.underlying == FundamentalType::None)
            return initialize_with(list, e, type,
                                   initialization_form(direct, true))
                .into(result);
        /* [dcl.init.list]/3.8: direct-list-initialization of an enumeration
           with a fixed underlying type from a single element convertible to
           the underlying type without narrowing */
        QualifiedType underlying =
            QualifiedType::make(type_table.fundamental(en.underlying), cv_none);
        VTRY_VALUE(u, initialize_with(list, e, underlying, InitForm::CopyList));
        result.evaluation = u.evaluation;
        result.value = u.value;
        ExpressionMeaning converted;
        converted.type = QualifiedType::make(type.unqualified(), cv_none);
        converted.category = ValueCategory::Prvalue;
        converted.evaluation = u.evaluation;
        converted.value = u.value;
        result.node = expression_node(SemanticNode::Kind::Conversion, converted,
                                      list.first_token(), u.node, 0,
                                      ConversionKind::Integral);
        return AnalysisResult::WellFormed;
    }
    /* (3.9) */
    return initialize_from(list, clauses[0], type,
                           initialization_form(direct, true), result);
}

/*
 * [dcl.init.list]/3 for a reference: "(3.9) Otherwise, if the initializer
 * list has a single element of type E and either T is not a reference type
 * or its referenced type is reference-related to E, the object or reference
 * is initialized from that element (by copy-initialization for copy-list-
 * initialization, or by direct-initialization for direct-list-
 * initialization)"; "(3.10) Otherwise, if T is a reference type, a prvalue
 * is generated.  The prvalue initializes its result object by copy-list-
 * initialization.  The prvalue is then used to direct-initialize the
 * reference.  The type of the temporary is the type referenced by T".
 * A reference to an array of unknown bound is not analysed.
 */
AnalysisResult SemanticAnalysis::reference_list_initialization(
    SyntaxRef list, const OwnedArray<SyntaxElement> &clauses,
    QualifiedType type, bool direct, InitializedValue &result)
{
    QualifiedType referenced = type_table[type.unqualified()].operand;
    struct Type x = type_table[referenced.unqualified()];
    if (x.kind == Type::Kind::Array && !x.bound_known) {
        /* (3.10): "unless T is "reference to array of unknown bound of
           U", in which case the type of the temporary is the type of x in
           the declaration U x[] H": of scalar elements, one per clause
           (brace elision for class or array elements is not counted) */
        if (clauses.empty() ||
            tokens.files.behavior.edition < StandardEdition::Cplusplus20)
            return not_supported_because(
                list, "dcl.init.list",
                "a reference to an array of unknown bound from an empty list "
                "or before C++20");
        if (!scalar_type(x.operand.unqualified()))
            return not_supported_because(
                list, "dcl.init.list",
                "a reference to an array of unknown bound of non-scalar "
                "elements from a list");
        for (SyntaxElement c : clauses)
            if (c.is(SyntaxKind::BracedInitList) ||
                c.is(SyntaxKind::DesignatedInitializerClause))
                return not_supported_because(
                    list, "dcl.init.list",
                    "a reference to an array of unknown bound from a list "
                    "with braced or designated elements");
        referenced = QualifiedType::make(
            type_table.array_of(x.operand, clauses.size()), referenced.cv());
        x = type_table[referenced.unqualified()];
    }
    QualifiedType prvalue_type =
        QualifiedType::make(referenced.unqualified(), cv_none);
    ExpressionMeaning m;
    m.type = prvalue_type;
    m.category = ValueCategory::Prvalue;
    InitializedValue made;
    /* (a clause that is one element of a pack expansion is analysed with
       the pack's element, by the list-initialization of the prvalue) */
    if (clauses.size() == 1 && !clause_packs &&
        !clauses[0].is(SyntaxKind::BracedInitList)) {
        ExpressionMeaning e;
        VTRY(r, target_expression(clauses[0], type, e));
        bool ambiguous = false;
        bool related = reference_related(referenced, e.type, ambiguous);
        if (related)
            /* (3.9): initialized from the element */
            return initialize_with(list, e, type,
                                   initialization_form(direct, true))
                .into(result);
        if (x.kind != Type::Kind::ClassType && x.kind != Type::Kind::Array) {
            /* (3.10): the prvalue initialized from the element, analysed
               already (narrowing checked) */
            VTRY(r2, initialize_with(list, e, prvalue_type, InitForm::CopyList)
                         .into(made));
            m.evaluation = made.evaluation;
            m.value = made.value;
            m.node = made.node;
            return initialize_with(list, m, type, InitForm::Direct)
                .into(result);
        }
        /* a class or an array initialized from it: the clause is analysed
           again by the list-initialization of the prvalue */
    }
    /* [dcl.init.list]/3.10 [impl.clang] as clang has it (and as C++11 to C++17
       worded it): by copy-list-initialization or direct-list-initialization,
       depending on the kind of initialization for the reference; the text since
       CWG 2267 always copies */
    VTRY(r, list_initialization_of(list, clauses, prvalue_type, direct, made));
    m.evaluation = made.evaluation;
    m.value = made.value;
    m.node = made.node;
    return initialize_with(list, m, type, InitForm::Direct).into(result);
}

/*
 * The initializer of a declarator: [dcl.init]/17.1: "If the initializer is
 * a (non-parenthesized) braced-init-list or is = braced-init-list, the
 * object or reference is list-initialized"; [dcl.init]/15: "The
 * initialization that occurs in the = form of a brace-or-equal-initializer
 * ... is called copy-initialization"; /16: "The initialization that occurs
 * ... in the forms T x(a); T x{a}; ... is called direct-initialization."
 */
AnalysisResult SemanticAnalysis::initializer(SyntaxElement init,
                                             QualifiedType &type,
                                             InitializedValue &result)
{
    if (init.is_token())
        return not_supported_because(current_declaration, "dcl.init",
                                     "an initializer that is a single token");
    /* [temp.spec]/6: a static data member or variable template
       initializer is checked */
    FlagSet checked(explicit_declaration_names, false);
    InitializerParts parts(init);
    switch (parts.form) {
    case InitializerParts::SyntaxForm::Braced:
        return list_initialization(parts.clause, type, true, result);
    case InitializerParts::SyntaxForm::Equals:
        if (SyntaxElement list = parts.braced_list())
            return list_initialization(list, type, false, result);
        return initialize_from(init, parts.clause, type, InitForm::Copy,
                               result);
    case InitializerParts::SyntaxForm::Parenthesized:
        if (!parts.list)
            return not_supported_because(
                init, "dcl.init",
                "a parenthesized initializer with no expressions");
        /* [dcl.init]/17.1: only a non-parenthesized braced-init-list
           list-initializes; a reference binds no list in parentheses */
        if (!parts.list_of_several() &&
            parts.list.is(SyntaxKind::BracedInitList) &&
            (type_table[type.unqualified()].kind ==
                 Type::Kind::LvalueReference ||
             type_table[type.unqualified()].kind ==
                 Type::Kind::RvalueReference))
            return ill_formed(init,
                              "a reference cannot be initialized by a "
                              "parenthesized braced-init-list",
                              "dcl.init");
        /* a braced-init-list argument of a constructor ([over.best.ics]/1:
           its sequence is [over.ics.list]'s), kept as written.  An empty
           one only for a class with no constructor callable without
           arguments, whose copy constructor {} then cannot reach: the
           ambiguity with it otherwise (CWG1902) is not told */
        if (!parts.list_of_several() &&
            parts.list.is(SyntaxKind::BracedInitList) &&
            (parts.list.end_token() > parts.list.first_token() + 2 ||
             (type_table[type.unqualified()].kind == Type::Kind::ClassType &&
              !may_be_default_constructible(
                  type_table[type.unqualified()].entity))) &&
            type_table[type.unqualified()].kind == Type::Kind::ClassType) {
            EntityIndex c = type_table[type.unqualified()].entity;
            require_complete(c);
            if (entity_table[c].kind == Entity::Kind::ClassType &&
                entity_table[c].details().first_constructor &&
                !is_aggregate(c)) {
                OwnedArray<ExpressionMeaning> arguments;
                OwnedArray<SyntaxElement> written;
                VTRY(r,
                     expression_list_meanings(parts.list, arguments, written));
                return construct(init, type, arguments, {}, result, false,
                                 written);
            }
        }
        if (parts.list_of_several()) {
            const struct Type target = type_table[type.unqualified()];
            /* [temp.variadic]/5: a class's constructor takes the
               expansion's elements as arguments (expression_list_meanings);
               other targets of one are not analysed */
            const bool scalar = target.kind != Type::Kind::ClassType;
            if ((scalar ||
                 (entity_table[target.entity].kind == Entity::Kind::ClassType &&
                  !entity_table[target.entity].details().first_constructor &&
                  !entity_table[target.entity]
                       .details()
                       .constructor_templates)) &&
                has_pack_expansion(parts.list)) {
                /* (in a specialization the expansion has its elements:
                   one is the initializer, as T x(std::forward<Args>(args)...)
                   with T = int, or a class with only implicit
                   constructors) */
                OwnedArray<ExpressionMeaning> arguments;
                VTRY(r, expression_list_meanings(parts.list, arguments));
                if (arguments.size() == 1)
                    return initialize_with(init, arguments[0], type,
                                           InitForm::Direct)
                        .into(result);
                /* none: value-initialized, as T x{} ([dcl.init]/11) */
                if (arguments.empty())
                    return omitted_element_value(init, type, {}, {}, result);
                if (scalar)
                    return ill_formed(init,
                                      "if the entity being initialized does "
                                      "not have class type, the "
                                      "expression-list in a parenthesized "
                                      "initializer shall be a single "
                                      "expression",
                                      "dcl.init");
            }
            if (target.kind == Type::Kind::Array)
                return not_supported_because(
                    init, "dcl.init",
                    "an array initialized from several parenthesized values");
            if (target.kind == Type::Kind::ClassType) {
                /* [dcl.init]/17.6.2: the constructor called with the
                   expression-list as its arguments */
                /* (a union with constructor templates only: its
                   constructors' deleted-destructor rules are not
                   followed) */
                if (entity_table[target.entity].kind ==
                        Entity::Kind::ClassType &&
                    !entity_table[target.entity].details().first_constructor &&
                    !entity_table[target.entity]
                         .details()
                         .constructor_templates &&
                    tokens.files.behavior.edition >=
                        StandardEdition::Cplusplus20 &&
                    is_aggregate(target.entity)) {
                    OwnedArray<ExpressionMeaning> arguments;
                    VTRY(r, expression_list_meanings(parts.list, arguments));
                    return parenthesized_aggregate_initialization(
                        init, type, arguments, result);
                }
                if (entity_table[target.entity].kind !=
                        Entity::Kind::ClassType ||
                    (!entity_table[target.entity].details().first_constructor &&
                     entity_table[target.entity].union_) ||
                    (!entity_table[target.entity].details().first_constructor &&
                     !entity_table[target.entity]
                          .details()
                          .constructor_templates))
                    return not_supported_because(
                        init, "dcl.init",
                        "several arguments for a class without constructors");
                OwnedArray<ExpressionMeaning> arguments;
                OwnedArray<SyntaxElement> written;
                VTRY(r,
                     expression_list_meanings(parts.list, arguments, written));
                return construct(init, type, arguments, {}, result, false,
                                 written);
            }
            return ill_formed(init,
                              "if the entity being initialized does not have "
                              "class type, the expression-list in a "
                              "parenthesized initializer shall be a single "
                              "expression",
                              "dcl.init");
        }
        return initialize_from(init, parts.list, type, InitForm::Direct,
                               result);
    case InitializerParts::SyntaxForm::None:
        break;
    }
    return not_supported_because(init, "dcl.init",
                                 "an initializer of no known form");
}

/* [class.default.ctor]/1, [class.ctor]: class c has a constructor to call:
   one with an entity, or a constructor template.  A class whose only
   constructors are templates and whose implicit copy constructor is
   deleted ([class.copy.ctor]/10) has no constructor entity, but
   default-initialization still selects the template's specialization
   ([over.match.best]/2.4). */
bool SemanticAnalysis::has_constructors(EntityIndex c) const
{
    const EntityDetails &d = entity_table[c].details();
    return d.first_constructor || d.constructor_templates;
}

bool SemanticAnalysis::has_user_constructor_template(EntityIndex c) const
{
    EntityIndex held = entity_table[c].details().constructor_templates;
    if (!held)
        return false;
    const RecordChains &chains = held_templates();
    for (uint32_t i = chains.first(held); i; i = chains.after(i)) {
        const FunctionTemplate &t =
            function_templates[TemplateRef::from_number(i)];
        if (t.name == held && !entity_table[t.entity].deleted &&
            !(t.definition && t.definition.size() &&
              deleted_body(last_element(t.definition.elements()))))
            return true;
    }
    return false;
}

/*
 * [dcl.init.list]/3.5: "if the initializer list has no elements and T is a
 * class type with a default constructor, the object is value-initialized";
 * without one, /3.7 and [over.match.list]/1.1: the constructors taking a
 * std::initializer_list are candidates with the empty list.
 */
bool SemanticAnalysis::empty_list_uses_constructors(EntityIndex c) const
{
    /* std::initializer_list<E> itself: [dcl.init.list]/3.6 */
    if (named(c, "initializer_list") &&
        std_namespace(entity_table[c].enclosing))
        return true;
    bool initializer_list_constructor = false;
    for (EntityIndex k : constructors_of(c)) {
        const Entity &x = entity_table[k];
        if (x.deleted)
            continue;
        const struct Type &ft = type_table[x.type.unqualified()];
        if (ft.parameter_count == x.details().default_arguments)
            return false;
        QualifiedType first = type_table.parameters(x.type.unqualified())[0];
        const struct Type *p = &type_table[first.unqualified()];
        if (p->kind == Type::Kind::LvalueReference ||
            p->kind == Type::Kind::RvalueReference)
            p = &type_table[p->operand.unqualified()];
        if (p->kind == Type::Kind::ClassType &&
            named(p->entity, "initializer_list") &&
            std_namespace(entity_table[p->entity].enclosing))
            initializer_list_constructor = true;
    }
    return initializer_list_constructor;
}

/*
 * [dcl.init.list]/3 for a class T: "(3.4) Otherwise, if T is an aggregate,
 * aggregate initialization is performed ([dcl.init.aggr])"; "(3.5)
 * Otherwise, if the initializer list has no elements and T is a class type
 * with a default constructor, the object is value-initialized"; (3.7) a
 * constructor otherwise.  (3.2) first: "If T is a class type and the
 * initializer list has a single element of type cv U, where U is T or a
 * class derived from T, the object is initialized from that element".
 *
 * [dcl.init.aggr]/4: "For each explicitly initialized element: ... (4.2)
 * Otherwise, the element is copy-initialized from the corresponding
 * initializer-clause"; /5: "For a non-union aggregate, each element that
 * is not an explicitly initialized element is initialized as follows:
 * (5.1) If the element has a default member initializer, ... (5.2)
 * Otherwise, if the element is not a reference, the element is
 * copy-initialized from an empty initializer list ([dcl.init.list])."
 * Without brace elision ([dcl.init.aggr]/15): an element that is an
 * aggregate takes a braced-init-list.
 */
AnalysisResult SemanticAnalysis::class_list_initialization(
    SyntaxRef list, const OwnedArray<SyntaxElement> &clauses,
    QualifiedType type, bool direct, InitializedValue &result)
{
    EntityIndex c = type_table[type.unqualified()].entity;
    /* [temp.inst]/2: a specialization named where no complete type was
       needed is defined by the initialization of an object of it */
    require_complete(c);
    if (entity_table[c].kind != Entity::Kind::ClassType)
        return not_supported_because(
            list, "class.pre",
            "list-initialization of a class that was not analysed");
    /* [dcl.init.list]/3.6: "Otherwise, if T is a specialization of
       std::initializer_list<E>, the object is constructed as described
       below" */
    if (named(c, "initializer_list") &&
        std_namespace(entity_table[c].enclosing)) {
        if (!entity_table[c].instantiation)
            return not_supported_because(
                list, "dcl.init.list",
                "an initializer_list that is no specialization");
        const InstantiationRecord &inst =
            instantiations[entity_table[c].instantiation];
        if (inst.argument_count < 1 ||
            template_arguments[inst.first_argument].kind !=
                TemplateArgument::KindT::Type)
            return not_supported_because(
                list, "dcl.init.list",
                "an initializer_list with no element type argument");
        QualifiedType elem = template_arguments[inst.first_argument].type;
        OwnedArray<EntityIndex> fields;
        for (EntityIndex m : members_of(c)) {
            if (entity_table[m].kind == Entity::Kind::Variable &&
                entity_table[m].nonstatic_member)
                fields.append(m);
        }
        if (fields.size() != 2)
            return not_supported_because(
                list, "dcl.init.list",
                "an initializer_list without two data members");
        QualifiedType f0 = entity_table[fields[0]].type;
        QualifiedType f1 = entity_table[fields[1]].type;
        if (type_table[f0.unqualified()].kind != Type::Kind::Pointer)
            return not_supported_because(
                list, "dcl.init.list",
                "an initializer_list whose first member is no pointer");
        bool second_is_int = is_integral(f1);
        if (!second_is_int &&
            type_table[f1.unqualified()].kind != Type::Kind::Pointer)
            return not_supported_because(
                list, "dcl.init.list",
                "an initializer_list with an unknown second member");
        TokenIndex at = list.first_token();
        SemanticIndex first_node = {};
        SemanticIndex second_node = {};
        if (clauses.empty()) {
            ExpressionMeaning nullp;
            nullp.type = f0;
            nullp.category = ValueCategory::Prvalue;
            nullp.evaluation = Constness::Constant;
            nullp.value = 0;
            first_node =
                expression_node(SemanticNode::Kind::Constant, nullp, at);
            ExpressionMeaning zero;
            zero.type = f1;
            zero.category = ValueCategory::Prvalue;
            zero.evaluation = Constness::Constant;
            zero.value = 0;
            second_node =
                expression_node(SemanticNode::Kind::Constant, zero, at);
        } else {
            QualifiedType elem_const =
                QualifiedType::make(elem.unqualified(), elem.cv() | cv_const);
            QualifiedType arr_type = QualifiedType::make(
                type_table.array_of(elem_const, clauses.size()), cv_none);
            InitializedValue arr_init;
            VTRY(r, list_initialization(list, arr_type, false, arr_init));
            ExpressionMeaning arr_obj;
            arr_obj.type = arr_type;
            arr_obj.category = ValueCategory::Lvalue;
            arr_obj.evaluation = Constness::NotConstant;
            SemanticIndex cl =
                expression_node(SemanticNode::Kind::CompoundLiteral, arr_obj,
                                at, arr_init.node);
            ExpressionMeaning decayed;
            decayed.type = f0;
            decayed.category = ValueCategory::Prvalue;
            decayed.evaluation = Constness::NotConstant;
            first_node = expression_node(SemanticNode::Kind::Conversion,
                                         decayed, at, cl);
            if (second_is_int) {
                ExpressionMeaning sz;
                sz.type = f1;
                sz.category = ValueCategory::Prvalue;
                sz.evaluation = Constness::Constant;
                sz.value =
                    static_cast<uint64_t>(static_cast<int64_t>(clauses.size()));
                second_node =
                    expression_node(SemanticNode::Kind::Constant, sz, at);
            } else {
                return not_supported_because(
                    list, "dcl.init.list",
                    "an initializer_list with a pointer end member");
            }
        }
        OwnedArray<SemanticIndex> items;
        items.append(first_node);
        items.append(second_node);
        ExpressionMeaning out;
        out.type = type;
        out.category = ValueCategory::Prvalue;
        out.evaluation = Constness::NotConstant;
        result.node =
            expression_node(SemanticNode::Kind::InitializerList, out, at);
        semantics.set_list(result.node, {items.data(), items.size()});
        result.evaluation = Constness::NotConstant;
        return AnalysisResult::WellFormed;
    }
    require_complete(c);
    /* a member class of a specialization whose argument is being defined
       (CRTP: AbstractManglingParser<Derived, ...>::OperatorInfo in libc++abi)
       waits for it, unless an object of it is made, as here */
    if (!entity_table[c].details().size && !entity_table[c].instantiation)
        define_deferred_member_class(c, true);
    if (!entity_table[c].details().size)
        /* [dcl.init.list]/3: list-initialization of an incomplete class:
           clang's "incomplete type" error */
        return not_supported_because(
            list, "dcl.init.list",
            "list-initialization of an incomplete class");
    if (!is_aggregate(c)) {
        /* (3.5): "Otherwise, if the initializer list has no elements and T
           is a class type with a default constructor, the object is
           value-initialized"; [dcl.init]/8.1: "if T is a (possibly
           cv-qualified) class type with ... a user-provided ... default
           constructor, then the object is default-initialized" */
        if (clauses.empty() && entity_table[c].details().first_constructor &&
            empty_list_uses_constructors(c))
            return constructor_list_initialization(list, clauses, type, direct,
                                                   result);
        if (clauses.empty() && entity_table[c].details().first_constructor) {
            OwnedArray<ExpressionMeaning> none;
            AnalysisResult r = construct(list, type, none, {}, result);
            if (r == AnalysisResult::WellFormed)
                result.node = mark_value_initialization(result.node);
            if (r == AnalysisResult::WellFormed && !direct &&
                semantics[result.node].kind == SemanticNode::Kind::Construct &&
                entity_table[semantics[result.node].entity_b()].explicit_)
                /* [over.match.list]/1 */
                return ill_formed(list,
                                  "In copy-list-initialization, if an explicit "
                                  "constructor is chosen, the initialization "
                                  "is ill-formed",
                                  "over.match.list");
            return r;
        }
        /* (3.5) without a user-provided default constructor (X() =
           default, or an empty base class or a private member making it
           no aggregate): [dcl.init]/8.2: "the object is zero-initialized
           and ... if T has a non-trivial default constructor, the object
           is default-initialized", the elements as an empty list
           initializes an aggregate's ([dcl.init.aggr]/5); an empty base
           class subobject ([class.derived]/4), no element, only when
           trivial */
        const Entity &x = entity_table[c];
        bool trivial_empty_bases = true;
        for (EntityIndex base_index : bases_of(x)) {
            const Entity &b = entity_table[base_index];
            if (b.field != UINT32_MAX)
                continue;
            /* (value-initializing it does nothing: a user-declared
               assignment operator, say, is no matter) */
            EntityIndex base = type_table[b.type.unqualified()].entity;
            bool known = true;
            if (b.virtual_base || !trivial_default_constructor(base, known) ||
                !known || destroys(base))
                trivial_empty_bases = false;
        }
        if (clauses.empty() && !x.details().first_constructor &&
            !x.details().dynamic && trivial_empty_bases &&
            !x.details().constructor_template &&
            !x.details().constructor_templates) {
            if (!direct && x.explicit_default_constructor)
                /* [over.match.list]/1 */
                return ill_formed(list,
                                  "In copy-list-initialization, if an explicit "
                                  "constructor is chosen, the initialization "
                                  "is ill-formed",
                                  "over.match.list");
            size_t next = 0;
            return aggregate_elements(list, clauses, next, type, result);
        }
        bool none_declared = !entity_table[c].details().first_constructor &&
                             !entity_table[c].details().constructor_template &&
                             !entity_table[c].details().constructor_templates;
        /* [over.match.list], [over.match.ctor]: a class with neither bases
           nor other constructors has the implicit and defaulted ones alone,
           none of two parameters (std::allocator_arg_t) */
        if (none_declared && clauses.size() > 1 &&
            !entity_table[c].details().base_count)
            return ill_formed(list, "no constructor takes the elements",
                              "over.match.list");
        if (clauses.empty() || none_declared)
            return ill_formed(
                list,
                "list-initialization of a non-aggregate with no constructor "
                "match",
                "over.match.list");
        return constructor_list_initialization(list, clauses, type, direct,
                                               result);
    }
    if (clauses.size() == 1 && !clauses[0].is(SyntaxKind::BracedInitList)) {
        /* (3.2): an element of the class's own type or of a class derived
           from it (CWG 1467) */
        ExpressionMeaning e;
        VTRY(r, clause_expression(clauses, 0, e));
        if (e.type.unqualified() == type.unqualified() ||
            same_or_derived_class(e, c))
            return initialize_with(list, e, type, InitForm::CopyList)
                .into(result);
        /* an element initialized from it: analysed again below */
    }
    size_t next = 0;
    VTRY(r, aggregate_elements(list, clauses, next, type, result));
    return too_many_clauses(list, clauses, next);
}

/*
 * [dcl.init.list]/3.7: "Otherwise, if T is a class type, constructors are
 * considered.  The applicable constructors are enumerated and the best one
 * is chosen through overload resolution ([over.match], [over.match.list]).
 * If a narrowing conversion (see below) is required to convert any of the
 * arguments, the program is ill-formed."  [over.match.list]/1.2: without
 * an initializer-list constructor, "the candidate functions are all the
 * constructors of the class T and the argument list consists of the
 * elements of the initializer list".  A constructor taking a class named
 * initializer_list (3.6), and braced elements, are not analysed; explicit
 * constructors are candidates, ill-formed when chosen in copy-list-
 * initialization ([over.match.list]/1).
 */
AnalysisResult SemanticAnalysis::constructor_list_initialization(
    SyntaxRef list, const OwnedArray<SyntaxElement> &clauses,
    QualifiedType type, bool direct, InitializedValue &result)
{
    EntityIndex c = type_table[type.unqualified()].entity;
    /* [over.match.list]/1.1: first phase: initializer-list constructors */
    OwnedArray<EntityIndex> ilist_ctors;
    OwnedArray<QualifiedType> ilist_types;
    for (EntityIndex k : constructors_of(c)) {
        const struct Type &f = type_table[entity_table[k].type.unqualified()];
        if (!f.parameter_count)
            continue;
        if (f.parameter_count > 1 &&
            entity_table[k].details().default_arguments < f.parameter_count - 1)
            continue;
        QualifiedType first =
            type_table.parameters(entity_table[k].type.unqualified())[0];
        const struct Type &p = type_table[first.unqualified()];
        if (p.kind == Type::Kind::LvalueReference ||
            p.kind == Type::Kind::RvalueReference)
            first = p.operand;
        const struct Type &p0 = type_table[first.unqualified()];
        if (p0.kind == Type::Kind::ClassType && p0.entity != c &&
            named(p0.entity, "initializer_list") &&
            std_namespace(entity_table[p0.entity].enclosing)) {
            ilist_ctors.append(k);
            ilist_types.append(
                QualifiedType::make(first.unqualified(), cv_none));
        }
    }
    /* ... and constructor templates whose one parameter is a
       std::initializer_list that depends on no template-parameter
       (abseil's Span); construct deduces their other arguments */
    if (EntityIndex held = entity_table[c].details().constructor_templates) {
        OwnedArray<TemplateRef> group;
        function_template_overloads(held, group);
        for (TemplateRef g : group) {
            EntityIndex k = function_templates[g].entity;
            QualifiedType signature = entity_table[k].type;
            if (type_table[signature.unqualified()].parameter_count != 1)
                continue;
            QualifiedType first =
                type_table.parameters(signature.unqualified())[0];
            const struct Type &p = type_table[first.unqualified()];
            if (p.kind == Type::Kind::LvalueReference ||
                p.kind == Type::Kind::RvalueReference)
                first = p.operand;
            const struct Type &p0 = type_table[first.unqualified()];
            if (p0.kind != Type::Kind::ClassType ||
                !named(p0.entity, "initializer_list") ||
                !std_namespace(entity_table[p0.entity].enclosing))
                continue;
            ilist_ctors.append(k);
            ilist_types.append(
                QualifiedType::make(first.unqualified(), cv_none));
        }
    }
    /* [over.match.list]/1.1 with [over.ics.list]/5: several
       initializer-list constructors compete by the worst conversion of an
       element to each X ([over.match.best]/2, [dcl.init.list]/3.7's example:
       S{1, 2, 3} calls S(initializer_list<int>) over
       S(initializer_list<double>)): the one whose sequence is better than
       the others' is the one */
    if (ilist_ctors.size() > 1) {
        OwnedArray<SyntaxElement> elements;
        OwnedArray<uint32_t> packs;
        VTRY(r, list_clauses(list, elements, packs));
        OwnedArray<ConversionSequence> sequences;
        OwnedArray<size_t> viable;
        for (size_t i = 0; i < ilist_ctors.size(); i++) {
            QualifiedType element;
            if (!initializer_list_element(ilist_types[i], element))
                return not_supported_because(list, "over.match.list",
                                             "an initializer_list constructor "
                                             "of an unknown element type");
            ConversionSequence worst = list_elements_sequence(
                elements, packs, element, true, none_value);
            if (worst.kind == ConversionSequence::Form::Unknown)
                return not_supported_because(
                    list, "over.match.list",
                    "several initializer_list constructors whose conversions "
                    "are not known");
            sequences.append(worst);
            if (worst.kind != ConversionSequence::Form::Bad)
                viable.append(i);
        }
        size_t pick = ilist_ctors.size();
        for (size_t i : viable) {
            bool best = true;
            for (size_t j : viable)
                if (i != j &&
                    compare_conversions(sequences[i], sequences[j]) >= 0)
                    best = false;
            if (best)
                pick = i;
        }
        /* none viable: [over.match.list]/1.2's second phase, all the
           constructors with the elements as arguments (llvm::EnumSet
           T{*this}: the copy constructor) */
        if (viable.empty()) {
            ilist_ctors.resize(0);
            ilist_types.resize(0);
        } else if (pick == ilist_ctors.size()) {
            return not_supported_because(list, "over.match.list",
                                         "several initializer_list "
                                         "constructors, none better");
        } else {
            ilist_ctors[0] = ilist_ctors[pick];
            ilist_types[0] = ilist_types[pick];
            ilist_ctors.resize(1);
            ilist_types.resize(1);
        }
    }
    /* (not viable when an element converts to no E: std::string{""}) */
    if (ilist_ctors.size() == 1 &&
        list_sequence_possible(list, ilist_types[0])) {
        QualifiedType ilist_type = ilist_types[0];
        InitializedValue ilist_val;
        SubstitutionMark mark = mark_substitution();
        substituting++;
        AnalysisResult ir = class_list_initialization(list, clauses, ilist_type,
                                                      false, ilist_val);
        substituting--;
        if (ir == AnalysisResult::WellFormed) {
            ExpressionMeaning arg;
            arg.type = ilist_type;
            arg.category = ValueCategory::Prvalue;
            arg.evaluation = ilist_val.evaluation;
            arg.node = ilist_val.node;
            OwnedArray<ExpressionMeaning> one;
            one.append(arg);
            return construct(list, type, one, {}, result, !direct);
        }
        if (ir != AnalysisResult::IllFormed || !undo_substitution(mark))
            return ir;
    }
    OwnedArray<ExpressionMeaning> arguments;
    for (size_t i = 0; i < clauses.size(); i++) {
        ExpressionMeaning e;
        /* [over.over]/1: an overload set's name stays the set, which each
           constructor's parameter resolves (construct, as for C(...)) */
        bool expands = clause_packs && i < clause_packs->size() &&
                       (*clause_packs)[i] != no_expansion;
        if (!clauses[i].is(SyntaxKind::BracedInitList) &&
            (expands || !overload_set_operand(clauses[i], e))) {
            VTRY(r, clause_expression(clauses, i, e));
        }
        arguments.append(e);
    }
    if (arguments.size() == 1 && !clauses[0].is(SyntaxKind::BracedInitList) &&
        arguments[0].category == ValueCategory::Prvalue &&
        arguments[0].type.unqualified() == type.unqualified()) {
        /* [dcl.init.list]/3.4 (CWG 2311): in C++17 and later, a braced-init-list
           of a single prvalue of the same class type directly initializes the
           object with no copy/move constructor */
        /* before C++17 it is the copy or move constructor, which may be
           elided ([class.copy.elision]/1) but is called all the same: its
           default arguments are instantiated, as for T t = prvalue */
        if (tokens.files.behavior.edition < StandardEdition::Cplusplus17) {
            VTRY(copied, elided_copy_default_arguments(
                             list, type_table[type.unqualified()].entity));
        }
        result.node = arguments[0].node;
        result.evaluation = arguments[0].evaluation;
        result.value = arguments[0].value;
        return AnalysisResult::WellFormed;
    }
    /* [dcl.init.list]/3.7, CWG 2327: direct-list-initialization of a class
       from a single expression of another class type with an explicit
       conversion function to the target class (e.g. local_days{ymd} in
       libc++ <chrono>) */
    if (direct && arguments.size() == 1 &&
        !clauses[0].is(SyntaxKind::BracedInitList) &&
        type_table[arguments[0].type.unqualified()].kind ==
            Type::Kind::ClassType &&
        arguments[0].type.unqualified() != type.unqualified()) {
        QualifiedType unqualified =
            QualifiedType::make(type.unqualified(), cv_none);
        bool ambiguous = false, unknown = false;
        EntityIndex conv = conversion_function_for(arguments[0], unqualified,
                                                   true, ambiguous, unknown);
        if (conv && entity_table[conv].explicit_ && !ambiguous && !unknown &&
            !sibling_specialization_constructor(
                type_table[type.unqualified()].entity,
                type_table[arguments[0].type.unqualified()].entity)) {
            VTRY_VALUE(converted, conversion_function_call(list, arguments[0],
                                                           unqualified, true));
            if (converted &&
                arguments[0].type.unqualified() == type.unqualified()) {
                result.node = arguments[0].node;
                result.evaluation = arguments[0].evaluation;
                result.value = arguments[0].value;
                return AnalysisResult::WellFormed;
            }
        }
    }
    /* the arguments before the conversions overload resolution adds */
    OwnedArray<ExpressionMeaning> before;
    for (const ExpressionMeaning &e : arguments)
        before.append(e);
    bool nested_list =
        clauses.size() == 1 && clauses[0].is(SyntaxKind::BracedInitList);
    VTRY(r, construct(list, type, arguments, {}, result, false, clauses,
                      nested_list));
    if (semantics[result.node].kind != SemanticNode::Kind::Construct) {
        /* (T{{a}}: the copy or move constructor's parameter initialized
           from {a} and elided into the object) */
        if (arguments.size() == 1 &&
            (!clauses[0].is(SyntaxKind::BracedInitList) || nested_list) &&
            semantics[result.node].type.unqualified() == type.unqualified())
            return AnalysisResult::WellFormed;
        return not_supported_because(list, "over.match.list",
                                     "no constructor chosen for the list");
    }
    EntityIndex chosen = semantics[result.node].entity_b();
    if (!chosen)
        return not_supported_because(list, "over.match.list",
                                     "no constructor chosen for the list");
    if (!direct && entity_table[chosen].explicit_)
        /* [over.match.list]/1 */
        return ill_formed(
            list,
            "In copy-list-initialization, if an explicit constructor is "
            "chosen, the initialization is ill-formed",
            "over.match.list");
    CheckedSpan<const QualifiedType> parameters =
        type_table.parameters(entity_table[chosen].type.unqualified());
    uint32_t count =
        type_table[entity_table[chosen].type.unqualified()].parameter_count;
    for (size_t i = 0; i < before.size() && i < count; i++) {
        if (clauses[i].is(SyntaxKind::BracedInitList))
            continue;
        QualifiedType to = parameters[i];
        const struct Type &p = type_table[to.unqualified()];
        bool reference = p.kind == Type::Kind::LvalueReference ||
                         p.kind == Type::Kind::RvalueReference;
        if (reference)
            to = p.operand;
        if (type_table[before[i].type.unqualified()].kind ==
                Type::Kind::ClassType ||
            type_table[to.unqualified()].kind == Type::Kind::ClassType)
            continue;
        SyntaxRef at = list;
        if (!clauses[i].is_token())
            at = clauses[i];
        ExpressionMeaning value = before[i];
        VTRY_SET(r, operand_value(at, value));
        bool narrows = false;
        VTRY_SET(r, narrowing(at, value, to, narrows));
        /* [impl.clang] into a reference's temporary: its own warning
           group (-Wc++11-narrowing-const-reference) */
        /* (in overload resolution's trial of a candidate, as a parameter
           that is no reference: [over.ics.list] forms the sequence whatever
           the narrowing, which only the call of the candidate chosen
           checks; LLVM's DenseMap::insert({key, size}) beside a
           DenseMapPair overload) */
        if (narrows && ((reference && !substituting) ||
                        tokens.files.behavior.microsoft_extensions))
            return not_supported_because(
                at, "dcl.init.list",
                "narrowing into a reference or under Microsoft extensions");
        if (narrows) {
            VTRY_SET(r, extension_used(DiagnosticId::SemaNarrowing,
                                       at.first_token()));
        }
    }
    return AnalysisResult::WellFormed;
}

/* the expression of clauses[i]: a pack expansion's pattern for its element
   ([temp.variadic]/7) */
AnalysisResult
SemanticAnalysis::clause_expression(const OwnedArray<SyntaxElement> &clauses,
                                    size_t i, ExpressionMeaning &e)
{
    bool has_pack = clause_packs && i < clause_packs->size() &&
                    (*clause_packs)[i] != no_expansion;
    uint32_t element = 0;
    if (has_pack)
        element = (*clause_packs)[i];
    ExpansionScope scope(*this, has_pack, element);
    return expression(clauses[i], e);
}

/* [dcl.init.aggr]/11: "An initializer-list is ill-formed if the number of
   initializer-clauses exceeds the number of elements of the aggregate." */
AnalysisResult SemanticAnalysis::too_many_clauses(
    SyntaxRef list, const OwnedArray<SyntaxElement> &clauses, size_t next)
{
    if (next < clauses.size())
        return ill_formed(list,
                          "an initializer-list is ill-formed if the number of "
                          "initializer-clauses exceeds the number of elements "
                          "of the aggregate",
                          "dcl.init.aggr");
    return AnalysisResult::WellFormed;
}

/* whether a constructor of class c may be callable with no arguments: an
   implicit or defaulted default one, one with no parameters or default
   arguments, or a constructor template */
bool SemanticAnalysis::may_be_default_constructible(EntityIndex c)
{
    require_complete(c);
    const Entity &x = entity_table[c];
    if (x.defaulted_default_constructor || x.details().constructor_templates ||
        !x.details().first_constructor)
        return true;
    for (EntityIndex k : constructors_of(x)) {
        const Entity &f = entity_table[k];
        if (f.implicit)
            continue;
        uint32_t count = type_table[f.type.unqualified()].parameter_count;
        if (count == 0 || f.details().default_arguments >= count)
            return true;
    }
    return false;
}

/* whether the initializer init has only literals (true, false, nullptr; not string or
   user-defined: [lex.string], [over.literal]) and operators or
   punctuators among its tokens: it looks up no name and has no this */
bool SemanticAnalysis::initializer_names_nothing(SyntaxRef init) const
{
    for (TokenIndex t = init.first_token(); t < init.end_token(); t++) {
        const struct Token &k = tokens[t];
        if (k.kind == TokenKind::OperatorOrPunctuator)
            continue;
        if (k.kind == TokenKind::Literal &&
            k.literal != LiteralKind::StringLiteral &&
            k.literal != LiteralKind::UserDefinedLiteral)
            continue;
        if (k.kind == TokenKind::Keyword) {
            StandardKeyword w = this->syntax_parser.keyword_of(k);
            if (w == StandardKeyword::True || w == StandardKeyword::False ||
                w == StandardKeyword::Nullptr)
                continue;
        }
        return false;
    }
    return true;
}

/*
 * [dcl.init.aggr]/1: "The elements of an aggregate are: ... for a class,
 * the direct base classes in declaration order, followed by the direct
 * non-static data members ([class.mem]) that are not members of an
 * anonymous union, in declaration order"; [class.bit]/2: "Unnamed
 * bit-fields are not members".  A base class that is no field (an empty
 * one, [class.derived]/4) is an element with no place in the object's
 * fields (empty_base); a non-empty one is the field it is.
 */
void SemanticAnalysis::aggregate_class_elements(
    EntityIndex c, OwnedArray<AggregateClassElement> &out) const
{
    const Entity &x = entity_table[c];
    for (EntityIndex base_index : bases_of(x)) {
        const Entity &b = entity_table[base_index];
        AggregateClassElement e;
        e.type = b.type;
        e.empty_base = b.field == UINT32_MAX;
        if (!e.empty_base) {
            e.member = class_members[x.first_member + b.field];
            e.type = entity_table[e.member].type;
        }
        out.append(e);
    }
    for (EntityIndex k : members_of(x)) {
        const Entity &m = entity_table[k];
        if (m.base_subobject || (m.bit_field && !m.name))
            continue;
        AggregateClassElement e;
        e.type = m.type;
        e.default_initializer = m.details().default_initializer;
        e.member = k;
        out.append(e);
    }
}

/*
 * The elements of the aggregate type (an array or an aggregate class),
 * initialized from clauses[next ..], next moved past the clauses used.
 * [dcl.init.aggr]/1: "The elements of an aggregate are: for an array, the
 * array elements in increasing subscript order", for a class
 * aggregate_class_elements.  /3.2: "the explicitly initialized elements of the aggregate are the first
 * n elements"; /5: the others are value-initialized (zero here: the
 * elements analysis has).  /16: "When a union is initialized with an
 * initializer list, there shall not be more than one explicitly initialized
 * element": without designators, the first.
 */
AnalysisResult SemanticAnalysis::aggregate_elements(
    SyntaxRef list, const OwnedArray<SyntaxElement> &clauses, size_t &next,
    QualifiedType type, InitializedValue &result)
{
    const struct Type target = type_table[type.unqualified()];
    /* [ext:gnu_vector_size] a vector's elements are listed as an array's */
    bool arraylike =
        target.kind == Type::Kind::Array || is_vector_kind(target.kind);
    OwnedArray<AggregateClassElement> members;
    uint64_t count = 0;
    size_t union_default = 0, first_element = 0;
    bool unknown_bound = false;
    if (arraylike) {
        count = target.bound;
        unknown_bound = target.kind == Type::Kind::Array && !target.bound_known;
    } else {
        const Entity &x = entity_table[target.entity];
        aggregate_class_elements(target.entity, members);
        count = members.size();
        if (x.union_ && count > 1)
            count = 1;
        /* [dcl.init.aggr]/5.4.2 (C++20 /5.4): an empty list initializes a
           union's member that has a default member initializer, not its
           first member: that member is the active one, as a designator
           makes it */
        if (x.union_ && next >= clauses.size())
            for (size_t i = 1; i < members.size() && !union_default; i++)
                if (members[i].default_initializer &&
                    !members[0].default_initializer)
                    union_default = i;
        if (union_default) {
            first_element = union_default;
            count = union_default + 1;
        }
    }
    OwnedArray<SemanticIndex> elements;
    Constness all = Constness::Constant;
    for (uint64_t i = first_element; i < count || unknown_bound; i++) {
        if (unknown_bound && next == clauses.size())
            break;
        QualifiedType element = target.operand;
        if (!arraylike)
            element = members[i].type;
        InitializedValue one;
        bool has_default = !arraylike && members[i].default_initializer;
        if (!arraylike && members[i].empty_base) {
            VTRY(r, empty_base_element(list, clauses, next, element,
                                       is_aggregate(target.entity)));
            continue;
        }
        if (next >= clauses.size()) {
            VTRY(r, omitted_element_checks(list, element, has_default));
        }
        if (next < clauses.size()) {
            VTRY(r, aggregate_element(list, clauses, next, element, one));
        } else if (arraylike &&
                   !(type_table[element.unqualified()].kind ==
                         Type::Kind::ClassType &&
                     entity_table[type_table[element.unqualified()].entity]
                             .kind == Entity::Kind::ClassType &&
                     (entity_table[type_table[element.unqualified()].entity]
                          .details()
                          .first_constructor ||
                      destroys(type_table[element.unqualified()].entity))) &&
                   !empty_list_runs_code(element)) {
            /* the rest of an array: zero, as the lowering fills it */
            break;
        } else {
            SyntaxRef default_initializer;
            if (!arraylike)
                default_initializer = members[i].default_initializer;
            VTRY(r, omitted_element_value(list, element, default_initializer,
                                          target.entity, one));
        }
        all = combined_constness(all, one.evaluation);
        elements.append(one.node);
        /* [dcl.init.aggr]/8: "The destructor for each element of class type
           is potentially invoked ([class.dtor]) from the context where the
           aggregate initialization occurs": a deleted or inaccessible one
           is ill-formed ([dcl.fct.def.delete]/2, [class.access]) */
        QualifiedType destroyed = element;
        while (type_table[destroyed.unqualified()].kind == Type::Kind::Array)
            destroyed = type_table[destroyed.unqualified()].operand;
        if (type_table[destroyed.unqualified()].kind == Type::Kind::ClassType) {
            EntityIndex sub = type_table[destroyed.unqualified()].entity;
            if (entity_table[sub].kind == Entity::Kind::ClassType &&
                (destructor_deleted(sub) ||
                 (entity_table[sub].details().destructor &&
                  !accessible(entity_table[sub].details().destructor))))
                return ill_formed(list,
                                  "the destructor of an element of an "
                                  "aggregate is potentially invoked by its "
                                  "initialization and it is deleted or "
                                  "inaccessible",
                                  "dcl.init.aggr");
        }
    }
    aggregate_value(list, type, all, elements, result);
    if (union_default)
        result.node = semantics.with(result.node, [&](SemanticNode &changed) {
            changed.set_entity_a(members[union_default].member);
        });
    return AnalysisResult::WellFormed;
}

/*
 * [dcl.init]/17.6.2.2 (C++20, P0960R3): parenthesized aggregate
 * initialization of an aggregate class from an expression-list.  Differs
 * from braced aggregate initialization: narrowing conversions are allowed
 * (list = false), brace elision is not performed, and each element is
 * copy-initialized from the corresponding argument (or value-initialized /
 * default-member-initialized if omitted).
 */
AnalysisResult SemanticAnalysis::parenthesized_aggregate_initialization(
    SyntaxRef at, QualifiedType type, OwnedArray<ExpressionMeaning> &arguments,
    InitializedValue &result)
{
    const struct Type target = type_table[type.unqualified()];
    EntityIndex c = target.entity;
    const Entity &x = entity_table[c];
    OwnedArray<AggregateClassElement> members;
    aggregate_class_elements(c, members);
    uint64_t count = members.size();
    if (x.union_ && count > 1)
        count = 1;
    if (arguments.size() > count)
        return ill_formed(at,
                          "too many initializers in parenthesized aggregate "
                          "initialization",
                          "dcl.init");
    OwnedArray<SemanticIndex> elements;
    Constness all = Constness::Constant;
    for (uint64_t i = 0; i < count; i++) {
        QualifiedType element = members[i].type;
        InitializedValue one;
        if (members[i].empty_base) {
            if (i < arguments.size()) {
                VTRY(r,
                     initialize_with(at, arguments[i], element, InitForm::Copy)
                         .into(one));
            }
            continue;
        }
        if (i < arguments.size()) {
            VTRY(r, initialize_with(at, arguments[i], element, InitForm::Copy)
                        .into(one));
        } else {
            bool has_default =
                static_cast<bool>(members[i].default_initializer);
            VTRY(r1, omitted_element_checks(at, element, has_default));
            VTRY(r2, omitted_element_value(
                         at, element, members[i].default_initializer, c, one));
        }
        all = combined_constness(all, one.evaluation);
        elements.append(one.node);
        QualifiedType destroyed = element;
        while (type_table[destroyed.unqualified()].kind == Type::Kind::Array)
            destroyed = type_table[destroyed.unqualified()].operand;
        if (type_table[destroyed.unqualified()].kind == Type::Kind::ClassType) {
            EntityIndex sub = type_table[destroyed.unqualified()].entity;
            if (entity_table[sub].kind == Entity::Kind::ClassType &&
                (destructor_deleted(sub) ||
                 (entity_table[sub].details().destructor &&
                  !accessible(entity_table[sub].details().destructor))))
                return ill_formed(at,
                                  "the destructor of an element of an "
                                  "aggregate is potentially invoked by its "
                                  "initialization and it is deleted or "
                                  "inaccessible",
                                  "dcl.init.aggr");
        }
    }
    aggregate_value(at, type, all, elements, result);
    /* (op 1: from parentheses, which extend no temporary's lifetime,
       [class.temporary]/6) */
    if (result.node)
        result.node = semantics.with(
            result.node, [&](SemanticNode &changed) { changed.op = 1; });
    return AnalysisResult::WellFormed;
}

/*
 * [dcl.init.aggr]/2: the direct base classes are elements of an aggregate;
 * [class.derived]/4 an empty one has no storage, so no field holds its
 * value: the element is initialized as any ([dcl.init.aggr]/4.2, /5), and
 * the object it makes is nothing the program can tell from any other of the
 * class, as long as making it does nothing: a closure without captures, a
 * class with no constructor of its own and no destructor, from a braced
 * list, a conversion or an object (a clause that calls a function to make
 * it is not analysed).
 */
AnalysisResult SemanticAnalysis::empty_base_element(
    SyntaxRef list, const OwnedArray<SyntaxElement> &clauses, size_t &next,
    QualifiedType element, bool aggregate)
{
    EntityIndex base = type_table[element.unqualified()].entity;
    /* (an omitted one is only default-constructed and destroyed) */
    bool omitted = next >= clauses.size();
    bool known = true;
    /* [dcl.init.aggr]/5 (C++20): value-initialization, which a deleted
       default constructor ill-forms */
    if (omitted &&
        tokens.files.behavior.edition >= StandardEdition::Cplusplus20)
        for (EntityIndex k : constructors_of(base))
            if (entity_table[k].deleted &&
                !type_table[entity_table[k].type.unqualified()].parameter_count)
                return ill_formed_at_token(list.end_token() - 1,
                                           "call to deleted constructor of an "
                                           "omitted base",
                                           "dcl.init.aggr");
    bool trivial = omitted && trivial_default_constructor(base, known) &&
                   known && !destroys(base);
    if (!trivial && !trivial_special_members(base))
        return not_supported_because(
            list, "dcl.init.aggr",
            "an empty base with non-trivial special members");
    if (omitted) {
        /* [over.match.list]/1: copy-list-initialization chooses no explicit
           constructor */
        /* (a class that is no aggregate is value-initialized by its own
           constructor, which may call it) */
        if (aggregate && entity_table[base].explicit_default_constructor)
            return ill_formed_at_token(list.end_token() - 1,
                                       "an omitted base's constructor is "
                                       "explicit",
                                       "over.match.list");
        /* /5.2: from an empty initializer list */
        return omitted_element_checks(list, element, false);
    }
    InitializedValue one;
    VTRY(r, aggregate_element(list, clauses, next, element, one));
    if (!makes_no_effect(one.node))
        return not_supported_because(
            list, "dcl.init.aggr",
            "an empty base initializer that has an effect");
    return AnalysisResult::WellFormed;
}

/* whether evaluating the expression of an empty class does nothing: the
   shapes empty_base_element accepts */
bool SemanticAnalysis::makes_no_effect(SemanticIndex n) const
{
    const SemanticNode &x = semantics[n];
    switch (x.kind) {
    case SemanticNode::Kind::Constant:
    case SemanticNode::Kind::Zero:
    case SemanticNode::Kind::Entity:
        return true;
    case SemanticNode::Kind::InitializerList:
        for (uint32_t i = 0;
             i < x.as<SemanticNode::Kind::InitializerList>().elements_count();
             i++)
            if (!makes_no_effect(
                    semantics.nodes(x.as<SemanticNode::Kind::InitializerList>()
                                        .elements_first())[i]))
                return false;
        return true;
    case SemanticNode::Kind::Conversion:
    case SemanticNode::Kind::BindReference:
        return makes_no_effect(x.children()[0]);
    case SemanticNode::Kind::Call: {
        auto call_node = x.as<SemanticNode::Kind::Call>();
        /* [forward]: std::forward, std::move and the other library
           builtins only name their argument */
        const SemanticNode &callee = semantics[call_node.callee()];
        return !call_node.object() && call_node.arguments_count() == 1 &&
               callee.kind == SemanticNode::Kind::Entity &&
               cxx_library_builtin(callee.entity_a()) &&
               makes_no_effect(semantics.nodes(call_node.arguments_first())[0]);
    }
    default:
        return false;
    }
}

/* [dcl.init.aggr]/5.2 and 5.3: an element no clause initializes, which is
   left out of the list: of a class with constructors, or of reference type
   without a default member initializer, analysis has no rules (or the
   program is ill-formed) */
AnalysisResult SemanticAnalysis::omitted_element_checks(SyntaxRef list,
                                                        QualifiedType element,
                                                        bool has_default)
{
    const struct Type of_element = type_table[element.unqualified()];
    if ((of_element.kind == Type::Kind::LvalueReference ||
         of_element.kind == Type::Kind::RvalueReference) &&
        !has_default)
        /* (5.2): "If the element is not a reference, the element is
           copy-initialized from an empty initializer list"; (5.3):
           "Otherwise, the program is ill-formed" */
        return ill_formed(list,
                          "an element of reference type that is not "
                          "explicitly initialized and has no default "
                          "member initializer makes the program "
                          "ill-formed",
                          "dcl.init.aggr");
    return AnalysisResult::WellFormed;
}

/* [temp.res]/10 hides from an instantiation's names what is declared
   after the template; a default member initializer of a class that is not
   templated is not part of any template, though one analysed where it is
   first needed may be inside an instantiation ([class.mem]/7: it is a
   complete-class context of its class) */
TokenIndex SemanticAnalysis::member_initializer_horizon(EntityIndex cls) const
{
    for (EntityIndex c = cls; c; c = entity_table[c].enclosing)
        if (entity_table[c].instantiation)
            return lookup_horizon;
    return {};
}

/* [dcl.init.aggr]/5.1, [class.mem]/6: a default member initializer that
   names members is a complete-class context whose `this` is the aggregate
   being initialized: analysed in the class's scope with a `this` of its
   type (a variable of the class, which the lowering binds to the
   aggregate), as a constructor analyses it ([class.base.init]/9.1,
   default_member_initializer), and the value is not a constant, which the
   evaluator has no object for */
AnalysisResult SemanticAnalysis::member_default_in_aggregate(
    SyntaxRef list, EntityIndex owner, SyntaxRef default_initializer,
    QualifiedType member_type, InitializedValue &one)
{
    if (!owner || entity_table[owner].kind != Entity::Kind::ClassType)
        return not_supported_because(
            list, "dcl.init.aggr", "a default member initializer of no class");
    /* (an initializer whose value needs its own: clang's "default member
       initializer needed within definition of enclosing class" when the
       class is not complete yet) */
    for (SyntaxRef d : member_defaults_analysed) {
        if (d != default_initializer)
            continue;
        /* [dcl.init.aggr]/12: "If a member has a default member initializer
           and a potentially-evaluated subexpression thereof is an aggregate
           initialization that would use that default member initializer,
           the program is ill-formed." */
        if (!unevaluated)
            return ill_formed(list,
                              "an aggregate initialization in a member's "
                              "default member initializer shall not use that "
                              "default member initializer",
                              "dcl.init.aggr");
        return not_supported_because(
            list, "dcl.init.aggr",
            "a default member initializer that needs itself");
    }
    /* (in a default argument ([dcl.fct.default]/1): the lowering of the
       call that uses it has no object for its `this`) */
    /* (in a class being defined: the default member initializer of one of
       its members, which a constructor of the class uses) */
    bool this_unsupported = defining_class || call_site_depth;
    /* the class's scope with a `this` of its own: no function's */
    EntityIndex caller_function = function_state.function;
    if (!caller_function)
        caller_function = dmi_enclosing_function;
    ScopedValue<EntityIndex> of_dmi_caller(dmi_enclosing_function,
                                           caller_function);
    FunctionContext outer = std::move(function_state);
    EntityIndex outer_scope = current_scope;
    function_state = FunctionContext();
    EntityIndex this_object_entity =
        entity_table.make(Entity::Kind::Variable, 0, owner);
    entity_table[this_object_entity].type = QualifiedType::make(
        type_table.pointer_to(QualifiedType::make(
            entity_table[owner].type.unqualified(), cv_none)),
        cv_none);
    entity_table[this_object_entity].automatic = true;
    function_state.this_entity = this_object_entity;
    function_state.this_class = owner;
    current_scope = owner;
    uint32_t locations_before = source_location_uses;
    SemanticIndex nodes_before(semantics.size());
    member_defaults_analysed.append(default_initializer);
    ScopedValue<TokenIndex> horizon(lookup_horizon,
                                    member_initializer_horizon(owner));
    AnalysisResult r = initializer(default_initializer, member_type, one);
    member_defaults_analysed.resize(member_defaults_analysed.size() - 1);
    function_state = std::move(outer);
    current_scope = outer_scope;
    if (r != AnalysisResult::WellFormed)
        return r;
    /* [ext:clang_source_location] a builtin in it is the place of the
       aggregate's initialization, which is not the initializer's */
    if (source_location_uses != locations_before)
        return not_supported_because(
            list, "dcl.init.aggr",
            "a source location builtin in a default member initializer");
    if (!one.node)
        return not_supported_because(
            list, "dcl.init.aggr",
            "a default member initializer with no value");
    /* [class.mem]/6: names looked up in the class that use no `this`
       (a static member, a type, a function of another class): the value is
       the initializer's own, as anywhere else, with no object to bind */
    bool uses_this = false;
    for (SemanticIndex n = nodes_before; semantics.contains(n) && !uses_this;
         n++)
        uses_this = semantics[n].kind == SemanticNode::Kind::Entity &&
                    semantics[n].entity_a() == this_object_entity;
    if (!uses_this)
        return AnalysisResult::WellFormed;
    if (this_unsupported)
        return not_supported_because(
            list, "dcl.init.aggr",
            "a default member initializer using this in this context");
    /* the evaluator binds `this` to the aggregate under construction, whose
       earlier elements it has stored; its value is not known here */
    ExpressionMeaning wrapped;
    wrapped.type = member_type;
    wrapped.evaluation = Constness::Unknown;
    SemanticIndex node = expression_node(
        SemanticNode::Kind::DefaultMemberInitializer, wrapped,
        list.first_token(), one.node, this_object_entity.index());
    one.node = node;
    one.evaluation = Constness::Unknown;
    return AnalysisResult::WellFormed;
}

/* whether an object of type initialized from an empty list may be more
   than zeros: a class, or an array of one, with a virtual table, a
   destructor, a declared constructor or a default member initializer, in it
   or in a subobject */
bool SemanticAnalysis::empty_list_runs_code(QualifiedType type) const
{
    while (type_table[type.unqualified()].kind == Type::Kind::Array)
        type = type_table[type.unqualified()].operand;
    const struct Type &t = type_table[type.unqualified()];
    if (t.kind != Type::Kind::ClassType ||
        entity_table[t.entity].kind != Entity::Kind::ClassType)
        return false;
    const Entity &x = entity_table[t.entity];
    if (x.details().dynamic || x.details().destructor)
        return true;
    for (EntityIndex k : constructors_of(x))
        if (!entity_table[k].implicit)
            return true;
    for (EntityIndex member_index : members_of(x))
        if (entity_table[member_index].details().default_initializer)
            return true;
    OwnedArray<EntityIndex> classes;
    subobject_classes(t.entity, classes);
    for (EntityIndex k : classes)
        if (empty_list_runs_code(entity_table[k].type))
            return true;
    return false;
}

/* the value of an element no clause initializes ([dcl.init.aggr]/5) */
AnalysisResult SemanticAnalysis::omitted_element_value(
    SyntaxRef list, QualifiedType element, SyntaxRef default_initializer,
    EntityIndex owner, InitializedValue &one)
{
    if (default_initializer) {
        /* (5.1): "If the element has a default member initializer
           ([class.mem]), the element is initialized from that
           initializer", whose this is the aggregate being initialized
           and whose names are looked up in the class: analysed here
           only when it names nothing (literals and operators) */
        QualifiedType member_type = element;
        const struct Type member = type_table[element.unqualified()];
        /* [abi:closure-types] a lambda in it is the data member's, one
           closure type with the constructors' */
        EntityIndex initialized = {};
        if (owner && entity_table[owner].kind == Entity::Kind::ClassType)
            for (EntityIndex k : members_of(owner)) {
                if (entity_table[k].details().default_initializer ==
                    default_initializer)
                    initialized = k;
            }
        ScopedValue<EntityIndex> of_member(initialized_member, initialized);
        if (initializer_names_nothing(default_initializer)) {
            VTRY(r, initializer(default_initializer, member_type, one));
        } else {
            VTRY(r, member_default_in_aggregate(
                        list, owner, default_initializer, member_type, one));
        }
        /* (one that names members is wrapped, with the aggregate as its
           `this`: what it initializes with is the wrapped value) */
        SemanticIndex made = one.node;
        if (made && semantics[made].kind ==
                        SemanticNode::Kind::DefaultMemberInitializer)
            made = semantics[made]
                       .as<SemanticNode::Kind::DefaultMemberInitializer>()
                       .initializer();
        if (member.kind == Type::Kind::ClassType &&
            entity_table[member.entity].kind == Entity::Kind::ClassType &&
            (entity_table[member.entity].details().first_constructor ||
             destroys(member.entity)) &&
            !aggregate_value_stored(member.entity, made) &&
            !aggregate_built_in_place(made) &&
            (!made || semantics[made].kind != SemanticNode::Kind::Construct) &&
            !(made && semantics[made].kind == SemanticNode::Kind::Call &&
              semantics[made].category == ValueCategory::Prvalue &&
              semantics[made].type.unqualified() ==
                  entity_table[member.entity].type.unqualified()))
            /* a class with constructors initialized in place by something
               other than a constructor call or ([dcl.init]/17.6.1) a call
               whose prvalue result is the member: not analysed */
            return not_supported_because(
                list, "dcl.init.aggr",
                "a class member default that needs construction in place");
        return AnalysisResult::WellFormed;
    }
    /* (5.2): from an empty initializer list, a class's own elements when
       it is an aggregate ([dcl.init.list]/3.4) in which something is to
       run; else value-initialization
       ([dcl.init.list]/3.11 for a scalar, a default constructor for a
       class with constructors, all zero otherwise) */
    const struct Type of_element = type_table[element.unqualified()];
    if (of_element.kind == Type::Kind::Array && empty_list_runs_code(element)) {
        OwnedArray<SyntaxElement> no_clauses;
        return element_list_initialization(list, no_clauses, element, one);
    }
    if (of_element.kind == Type::Kind::ClassType &&
        empty_list_runs_code(element) && is_aggregate(of_element.entity)) {
        OwnedArray<SyntaxElement> no_clauses;
        return class_list_initialization(list, no_clauses, element, false, one);
    }
    if (of_element.kind == Type::Kind::ClassType &&
        entity_table[of_element.entity].kind == Entity::Kind::ClassType &&
        entity_table[of_element.entity].details().first_constructor) {
        /* [dcl.init.list]/3.6: an initializer_list without a default
           constructor (not the library's) has a backing array of no
           elements, which is not made */
        bool backed = named(of_element.entity, "initializer_list") &&
                      std_namespace(entity_table[of_element.entity].enclosing);
        for (EntityIndex k =
                 entity_table[of_element.entity].details().first_constructor;
             k; k = entity_table[k].details().next_constructor)
            if (type_table[entity_table[k].type.unqualified()]
                    .parameter_count ==
                entity_table[k].details().default_arguments)
                backed = false;
        if (backed)
            return not_supported_because(
                list, "dcl.init.list",
                "an omitted initializer_list without a default constructor");
        OwnedArray<ExpressionMeaning> none;
        if (empty_list_uses_constructors(of_element.entity)) {
            OwnedArray<SyntaxElement> no_clauses;
            return class_list_initialization(list, no_clauses, element, false,
                                             one);
        }
        AnalysisResult r = construct(list, element, none, {}, one);
        if (r == AnalysisResult::WellFormed)
            one.node = mark_value_initialization(one.node);
        return r;
    }
    ExpressionMeaning zero;
    zero.type = QualifiedType::make(element.unqualified(), cv_none);
    zero.evaluation = Constness::Constant;
    one.evaluation = Constness::Constant;
    one.node =
        expression_node(SemanticNode::Kind::Zero, zero, list.first_token());
    return AnalysisResult::WellFormed;
}

/* the value of the aggregate of type: its elements in order */
void SemanticAnalysis::aggregate_value(
    SyntaxRef list, QualifiedType type, Constness all,
    const OwnedArray<SemanticIndex> &elements, InitializedValue &result)
{
    result.evaluation = all;
    result.value = 0;
    ExpressionMeaning list_meaning;
    list_meaning.type = QualifiedType::make(type.unqualified(), cv_none);
    if (type_table[type.unqualified()].kind == Type::Kind::Array ||
        is_vector_kind(type_table[type.unqualified()].kind))
        list_meaning.type = type;
    list_meaning.evaluation = all;
    result.node = expression_node(SemanticNode::Kind::InitializerList,
                                  list_meaning, list.first_token());
    semantics.set_list(result.node, {elements.data(), elements.size()});
}

/*
 * One element of an aggregate from clauses[next], or with its braces elided
 * from as many clauses as it has elements.  [dcl.init.aggr]/4.2: "the
 * element is copy-initialized from the corresponding initializer-clause ...
 * If the initializer-clause is an expression and a narrowing conversion is
 * required to convert the expression, the program is ill-formed."  /16:
 * "If the initializer-clause is an expression and an implicit conversion
 * sequence can be formed that converts the expression to the type of the
 * element, the element is initialized"; "If the initializer-list of a
 * subaggregate does not begin with a left brace, then only enough
 * initializer-clauses from the list are taken to initialize the elements
 * of the subaggregate".
 */
AnalysisResult SemanticAnalysis::aggregate_element(
    SyntaxRef list, const OwnedArray<SyntaxElement> &clauses, size_t &next,
    QualifiedType element, InitializedValue &one)
{
    SyntaxElement clause = clauses[next];
    SyntaxRef at = list;
    if (!clause.is_token())
        at = clause;
    /* [temp.variadic]/7: the clause of a pack expansion is its pattern for
       one element */
    bool has_pack = clause_packs && next < clause_packs->size() &&
                    (*clause_packs)[next] != no_expansion;
    uint32_t pack_idx = 0;
    if (has_pack)
        pack_idx = (*clause_packs)[next];
    ExpansionScope scope(*this, has_pack, pack_idx);
    return aggregate_element_clause(list, clauses, next, element, one, clause,
                                    at);
}

AnalysisResult SemanticAnalysis::aggregate_element_clause(
    SyntaxRef list, const OwnedArray<SyntaxElement> &clauses, size_t &next,
    QualifiedType element, InitializedValue &one, SyntaxElement clause,
    SyntaxRef at)
{
    /* a copy: analysing the clause adds types, which may move
       type_table's */
    const struct Type record = type_table[element.unqualified()];
    bool braced = clause.is(SyntaxKind::BracedInitList);
    /* (a class template's specialization may not be instantiated yet:
       whether it is an aggregate is known of the complete class) */
    if (record.kind == Type::Kind::ClassType)
        require_complete(record.entity);
    bool subaggregate =
        record.kind == Type::Kind::Array || is_vector_kind(record.kind) ||
        (record.kind == Type::Kind::ClassType &&
         entity_table[record.entity].kind == Entity::Kind::ClassType &&
         is_aggregate(record.entity));
    if (braced || (record.kind == Type::Kind::Array &&
                   is_unparenthesized_string_literal(tokens, clause) &&
                   character_type(fundamental_of(record.operand)))) {
        next++;
        return initialize_from(at, clause, element, InitForm::CopyList, one);
    }
    if (record.kind == Type::Kind::ClassType) {
        ExpressionMeaning e;
        VTRY(r, expression(clause, e));
        if (e.type.unqualified() == element.unqualified()) {
            next++;
            return initialize_with(at, e, element, InitForm::CopyList)
                .into(one);
        }
        if (!subaggregate) {
            next++;
            return initialize_with(at, e, element, InitForm::CopyList)
                .into(one);
        }
        /* a conversion from another class (a constructor or conversion
           function) into a subaggregate */
        if (type_table[e.type.unqualified()].kind == Type::Kind::ClassType) {
            /* [dcl.init.aggr]/16: the element is initialized from the
               expression if an implicit conversion sequence reaches it;
               else braces are elided into the subaggregate */
            ConversionSequence reached =
                implicit_conversion_sequence(e, element, true);
            /* (elision that would bind a reference member first is not
               followed: such an object's lifetime rules are not checked) */
            const Entity &sub = entity_table[record.entity];
            bool binds = false;
            if (sub.member_count) {
                EntityIndex first = class_members[sub.first_member];
                Type::Kind k =
                    type_table[entity_table[first].type.unqualified()].kind;
                binds = k == Type::Kind::LvalueReference ||
                        k == Type::Kind::RvalueReference;
            }
            if (reached.kind == ConversionSequence::Form::Unknown ||
                (reached.kind == ConversionSequence::Form::Bad && binds))
                return not_supported_because(
                    list, "dcl.init.aggr",
                    "a subaggregate converted from another class");
            if (reached.kind != ConversionSequence::Form::Bad) {
                next++;
                return initialize_with(at, e, element, InitForm::CopyList)
                    .into(one);
            }
        }
    }
    if (is_vector_kind(record.kind)) {
        /* /16: a clause that is a vector initializes the whole vector;
           scalars go to its elements, braces elided */
        ExpressionMeaning e;
        VTRY(r, expression(clause, e));
        bool whole = is_vector_kind(type_table[e.type.unqualified()].kind);
        if (type_table[e.type.unqualified()].kind == Type::Kind::ClassType) {
            /* (or a class that converts to the vector) */
            bool ambiguous = false, unknown = false;
            whole =
                conversion_function_for(e, element, false, ambiguous, unknown)
                    .index() != 0;
        }
        if (whole) {
            next++;
            return initialize_with(at, e, element, InitForm::CopyList)
                .into(one);
        }
    }
    if (!subaggregate) {
        next++;
        return initialize_from(at, clause, element, InitForm::CopyList, one);
    }
    if (record.kind == Type::Kind::Array && !record.bound_known)
        /* a flexible array member */
        return not_supported_because(list, "dcl.init.aggr",
                                     "a flexible array member initializer");
    if ((record.kind == Type::Kind::Array && !record.bound) ||
        (record.kind == Type::Kind::ClassType &&
         !entity_table[record.entity].member_count)) {
        /* [dcl.init.aggr]/16: the braces elided, a subaggregate with no
           elements takes no clause and the clause is one too many (clang's
           "initializer for aggregate with no elements requires explicit
           braces"): ill-formed, so a conversion to it is no candidate
           (StringSet<>({...}) beside explicit StringSet(MallocAllocator)) */
        /* [impl.clang] (written in a program, the class may have lost a
           member to an error clang reports alone, and then no error here) */
        if (!substituting && record.kind == Type::Kind::ClassType &&
            entity_table[record.entity].member_ill_formed) {
            next++;
            return AnalysisResult::WellFormed;
        }
        return ill_formed(list,
                          "a subaggregate with no elements takes no "
                          "initializer clause",
                          "dcl.init.aggr");
    }
    /* the braces elided: the subaggregate's elements from the clauses */
    return aggregate_elements(list, clauses, next, element, one);
}

/*
 * [dcl.init.aggr]/3.1: "If the initializer list is a designated-
 * initializer-list, the aggregate shall be of class type, the identifier
 * in each designator shall name a direct non-static data member of the
 * class, and the explicitly initialized elements of the aggregate are the
 * elements that are, or contain, those members."  [ext:gnu_designated_
 * initializers] (GCC manual 6.29, as clang takes it in C++): "[ index ] ="
 * and "[ first ... last ] =" for an array, designators in any order (clang
 * warns: -Wreorder-init-list), nested ".a.b =" and ".a[i] =", clauses with
 * and without designators in one list.
 */
AnalysisResult SemanticAnalysis::designated_list_initialization(
    SyntaxRef list, const OwnedArray<SyntaxElement> &clauses,
    const DesignationSet &designations, QualifiedType &type,
    InitializedValue &result)
{
    /* [dcl.init]/1's grammar has no list that mixes clauses with
       and without designators, and [ext.clang]'s extension is an error in
       some modes: not followed for an aggregate with base classes */
    const struct Type &listed = type_table[type.unqualified()];
    if (listed.kind == Type::Kind::ClassType &&
        !entity_table[listed.entity].name &&
        !entity_table[listed.entity].details().linkage_name &&
        entity_table[listed.entity].details().base_count) {
        for (size_t i = 0; i < clauses.size(); i++)
            if (!designations.of[i].count)
                return not_supported_because(
                    list, "dcl.init.aggr",
                    "designated and other clauses mixed for an aggregate "
                    "with base classes and no name");
    }
    OwnedArray<DesignatedItem> items;
    for (size_t i = 0; i < clauses.size(); i++) {
        DesignatedItem item;
        item.clause = static_cast<uint32_t>(i);
        item.chain_first = designations.of[i].first;
        item.chain_count = designations.of[i].count;
        items.append(item);
    }
    return designated_elements(list, clauses, designations, items, type,
                               result);
}

/*
 * The elements of one aggregate (an array or an aggregate class) from the
 * clauses in items, some with designators.  A designator selects the
 * element(s) the clause initializes, and the clauses after it (without
 * designators) continue from the element after ([dcl.init.aggr]/4.1:
 * "the explicitly initialized elements ... are the first n"; C99 6.7.9/17).
 * A clause with more designators initializes a subobject of the element: the
 * clauses designating the element so are its own list (the recursion).
 * A name that is a member of an anonymous union or structure of the class
 * selects that member of the class and is a designator of it, the same
 * clause one level down ([class.union.anon]/1: its members are members of
 * the enclosing scope; clang designates through the anonymous member).
 * A union holds the member its designators name; the node's a is that
 * member's entity unless it is the first (0).
 * Left to refuse: a clause without designator after a nested one (C's
 * current object is then inside the element), the same element designated
 * in part and as a whole.
 */
AnalysisResult SemanticAnalysis::designated_elements(
    SyntaxRef list, const OwnedArray<SyntaxElement> &clauses,
    const DesignationSet &designations, const OwnedArray<DesignatedItem> &items,
    QualifiedType &type, InitializedValue &result)
{
    const struct Type target = type_table[type.unqualified()];
    bool is_array = target.kind == Type::Kind::Array;
    OwnedArray<QualifiedType> types;
    OwnedArray<SyntaxRef> defaults;
    OwnedArray<EntityIndex> members;
    uint64_t bound = 0;
    bool bound_known = true, is_union = false;
    /* an empty base precedes the members (and the non-empty bases) as an
       element, but is not in the element list here */
    bool empty_base = false;
    if (is_array) {
        bound = target.bound;
        bound_known = target.bound_known;
    } else if (target.kind == Type::Kind::ClassType &&
               entity_table[target.entity].kind == Entity::Kind::ClassType) {
        require_complete(target.entity);
        if (!entity_table[target.entity].details().size)
            return not_supported_because(
                list, "dcl.init.list",
                "designated initialization of an incomplete class");
        if (!is_aggregate(target.entity))
            return ill_formed(list,
                              "a designator selects an element of an "
                              "aggregate",
                              "dcl.init.aggr");
        const Entity &x = entity_table[target.entity];
        is_union = x.union_;
        OwnedArray<AggregateClassElement> elements;
        aggregate_class_elements(target.entity, elements);
        for (const AggregateClassElement &e : elements) {
            /* [dcl.init.aggr]/5.2: an empty base class is an element too,
               which no designator initializes: value-initialized (nothing
               to do when its special members are trivial) */
            if (e.empty_base) {
                empty_base = true;
                if (!trivial_special_members(
                        type_table[e.type.unqualified()].entity))
                    return not_supported_because(
                        list, "dcl.init.aggr",
                        "an empty base with non-trivial members before "
                        "designators");
                continue;
            }
            types.append(e.type);
            defaults.append(e.default_initializer);
            members.append(e.member);
        }
        bound = members.size();
    } else if (target.kind == Type::Kind::LvalueReference ||
               target.kind == Type::Kind::RvalueReference) {
        return not_supported_because(list, "dcl.init.list",
                                     "a designated list for a reference");
    } else {
        return ill_formed(list,
                          "a designator selects an element of an aggregate",
                          "dcl.init.aggr");
    }
    /* the elements that can be initialized: a union's first */
    uint64_t room = bound;
    if (is_union && room > 1)
        room = 1;
    if (is_array && !bound_known)
        room = UINT64_MAX;
    /* the largest array a designated list is expanded for (its gaps are
       zero nodes) */
    const uint64_t limit = 1u << 20;

    OwnedArray<SemanticIndex> slots;
    OwnedArray<uint8_t> consumed;
    if (!items.empty())
        memset(consumed.extend(items.size()), 0, items.size());
    Constness all = Constness::Constant;
    uint64_t pos = 0, extent = 0;
    bool after_nested = false;
    /* a union's member the clauses so far initialize */
    uint64_t active = 0;
    bool active_set = false;
    for (size_t i = 0; i < items.size(); i++) {
        if (consumed[i])
            continue;
        const DesignatedItem item = items[i];
        uint64_t first = pos, last = pos;
        bool through = false;
        if (item.chain_count) {
            VTRY(r, designator_elements(
                        list, designations.pool[item.chain_first], target,
                        members, bound, bound_known, first, last, through));
            if (is_union && active_set && first != active)
            /* [dcl.init.aggr]/19: "When a union is initialized with an
                   initializer list, there shall not be more than one
                   explicitly initialized element" (clang: "initializer
                   partially overrides prior initialization of this
                   subobject") */
            {
                VTRY_SET(r,
                         extension_used(DiagnosticId::SemaInitializerOverrides,
                                        list.first_token()));
                /* (as a warning: the override is not modelled) */
                return not_supported_because(
                    list, "dcl.init.aggr",
                    "a designator overriding another union member");
            }
        } else {
            if (after_nested)
                return not_supported_because(
                    list, "dcl.init.aggr",
                    "an undesignated clause after a nested designator");
            if (empty_base)
                /* a clause without a designator mixed with designated
                   ones (clang's -Wc99-designator) counts the empty
                   bases' positions, which this element list leaves out:
                   not modelled */
                return not_supported_because(
                    list, "dcl.init.aggr",
                    "mixed designators with an empty base");
            if (pos >= room)
                return ill_formed(list,
                                  "an initializer-list is ill-formed if the "
                                  "number of initializer-clauses exceeds the "
                                  "number of elements of the aggregate",
                                  "dcl.init.aggr");
        }
        if (last >= limit)
            return not_supported_because(list, "dcl.init.aggr",
                                         "an array designator index too large");
        QualifiedType element = target.operand;
        if (!is_array)
            element = types[first];
        InitializedValue one;
        if (item.chain_count > 1 || through) {
            /* a subobject of the element: the clauses designating the
               element so, as a list of its own */
            if (first != last || (first < slots.size() && slots[first]))
                return not_supported_because(
                    list, "dcl.init.aggr",
                    "a nested designator over a range or initialized element");
            OwnedArray<DesignatedItem> inner;
            for (size_t j = i; j < items.size(); j++) {
                if (consumed[j] || !items[j].chain_count)
                    continue;
                uint64_t a = 0, b = 0;
                bool through_j = through;
                if (j != i) {
                    VTRY(r, designator_elements(
                                list, designations.pool[items[j].chain_first],
                                target, members, bound, bound_known, a, b,
                                through_j));
                    if (is_union && a != first)
                        /* another member: refused when it is reached */
                        continue;
                    if (a != first || b != last)
                        continue;
                    if (items[j].chain_count == 1 && !through_j)
                        /* the element designated in part and as a whole */
                        return not_supported_because(
                            list, "dcl.init.aggr",
                            "an element designated both in part and whole");
                }
                DesignatedItem d = items[j];
                if (!through_j) {
                    d.chain_first++;
                    d.chain_count--;
                }
                inner.append(d);
                consumed[j] = 1;
            }
            VTRY(r, designated_elements(list, clauses, designations, inner,
                                        element, one));
            after_nested = true;
        } else {
            /* the clause, and the clauses after it without designators it
               may take with its braces elided */
            OwnedArray<SyntaxElement> run;
            for (size_t j = i; j < items.size(); j++) {
                if (j != i && (consumed[j] || items[j].chain_count))
                    break;
                run.append(clauses[items[j].clause]);
            }
            size_t next = 0;
            VTRY(r, aggregate_element(list, run, next, element, one));
            if (!next)
                return not_supported_because(
                    list, "dcl.init.aggr",
                    "a designated element that takes no clause");
            i += next - 1;
            after_nested = false;
        }
        if (last > first && one.evaluation != Constness::Constant)
            /* [ext:gnu_designated_initializers]: a range's initializer is
               evaluated once; the list holds its node once per element, so
               only a constant (no side effect) is the same for each */
            return not_supported_because(
                list, "dcl.init.aggr",
                "a range designator with a non-constant value");
        if (slots.size() <= last)
            slots.resize_zeroed(last + 1);
        for (uint64_t k = first; k <= last; k++)
            slots[k] = one.node;
        if (item.chain_count) {
            active = first;
            active_set = true;
        }
        all = combined_constness(all, one.evaluation);
        pos = last + 1;
        common::keep_max(extent, pos);
    }
    /* the elements: those no clause initializes by [dcl.init.aggr]/5 */
    uint64_t count = extent;
    if (!is_array)
        count = bound;
    if (is_union && count > 1)
        count = 1;
    if (is_array && bound_known && count > target.bound)
        count = target.bound;
    OwnedArray<SemanticIndex> elements;
    EntityIndex active_member = {};
    if (is_union && active_set && active != 0 && active < slots.size() &&
        slots[active]) {
        /* a union member but the first: the list holds its value alone and
           the node names the member (the lowering's initialized field) */
        elements.append(slots[active]);
        active_member = members[active];
        count = 0;
    }
    for (uint64_t i = 0; i < count; i++) {
        if (i < slots.size() && slots[i]) {
            elements.append(slots[i]);
            continue;
        }
        QualifiedType element = target.operand;
        SyntaxRef default_initializer;
        if (!is_array) {
            element = types[i];
            default_initializer = defaults[i];
        }
        InitializedValue one;
        VTRY(r, omitted_element_checks(list, element,
                                       static_cast<bool>(default_initializer)));
        VTRY_SET(r, omitted_element_value(list, element, default_initializer,
                                          target.entity, one));
        all = combined_constness(all, one.evaluation);
        elements.append(one.node);
    }
    if (is_array && !bound_known)
        /* [dcl.init.aggr]/4.2 (unknown bound): the greatest index and one */
        type = QualifiedType::make(type_table.array_of(target.operand, extent),
                                   type.cv());
    aggregate_value(list, type, all, elements, result);
    result.node = semantics.with(result.node, [&](SemanticNode &changed) {
        changed.set_entity_a(active_member);
    });
    return AnalysisResult::WellFormed;
}

/* Whether the class declares a member named name, or has an anonymous union
   or structure member that does ([class.union.anon]/1) */
bool SemanticAnalysis::anonymous_member_declares(EntityIndex cls, uint32_t name)
{
    const Entity &x = entity_table[cls];
    for (EntityIndex member_index : members_of(x)) {
        const Entity &m = entity_table[member_index];
        if (m.name == name)
            return true;
        if (m.name || m.bit_field || m.base_subobject)
            continue;
        const struct Type mt = type_table[m.type.unqualified()];
        if (mt.kind == Type::Kind::ClassType &&
            anonymous_member_declares(mt.entity, name))
            return true;
    }
    return false;
}

/*
 * The elements a designator selects of the aggregate target, first to last
 * (more than one for GNU's "[ first ... last ]").  [dcl.init.aggr]/3.1:
 * ". identifier" names a direct non-static data member of a class; C99's
 * "[ constant-expression ]" ([ext:gnu_designated_initializers]) an element
 * of an array, "the constant-expression shall be an integer constant
 * expression ... within the array bounds" (C17 6.7.9/6); the obsolete
 * "identifier :" is a field designator.
 */
AnalysisResult SemanticAnalysis::designator_elements(
    SyntaxRef list, SyntaxElement designator, const struct Type &target,
    const OwnedArray<EntityIndex> &members, uint64_t bound, bool bound_known,
    uint64_t &first, uint64_t &last, bool &through)
{
    through = false;
    bool is_array = target.kind == Type::Kind::Array;
    SyntaxRef at = list;
    if (designator.is_node())
        at = designator;
    TokenIndex name_token = {};
    if (designator.is_token())
        name_token = designator.token();
    else if (first_element(designator.elements())
                 .is(PreprocessingOpOrPunc::Dot))
        name_token = first_element(designator.elements(1)).token();
    if (name_token) {
        if (is_array)
            return ill_formed(at,
                              "a field designator cannot initialize an "
                              "array",
                              "dcl.init.aggr");
        uint32_t name = tokens.identifier(name_token);
        for (size_t i = 0; i < members.size(); i++) {
            if (entity_table[members[i]].name == name) {
                first = last = i;
                return AnalysisResult::WellFormed;
            }
        }
        /* a member of an anonymous union or structure is bound through it:
           the designator selects the anonymous member and the same
           designator then names the member in it */
        for (size_t i = 0; i < members.size(); i++) {
            const Entity &m = entity_table[members[i]];
            if (m.name || m.base_subobject)
                continue;
            const struct Type mt = type_table[m.type.unqualified()];
            if (mt.kind == Type::Kind::ClassType &&
                anonymous_member_declares(mt.entity, name)) {
                first = last = i;
                through = true;
                return AnalysisResult::WellFormed;
            }
        }
        return ill_formed(at,
                          "the identifier in each designator shall name a "
                          "direct non-static data member of the class",
                          "dcl.init.aggr");
    }
    if (!is_array)
        return ill_formed(at,
                          "an array designator cannot initialize an "
                          "object of class type",
                          "dcl.init.aggr");
    const ImplementationDefinedBehavior &behavior = tokens.files.behavior;
    std::array<uint64_t, 2> bounds = {0, 0};
    uint32_t operands = 1;
    uint32_t index = 1;
    if (designator.size() > 4)
        operands = 2;
    for (auto &entry : common::vspan(bounds.data(), operands)) {
        ExpressionMeaning e;
        VTRY(r, expression(first_element(designator.elements(index)), e));
        VTRY_SET(r, operand_value(at, e));
        /* an enumerator: its value as an integer */
        if (!promote_enumeration(e))
            enumeration_as_underlying(e);
        if (!is_integral(e.type))
            return ill_formed(at,
                              "an array designator's index shall be an "
                              "integer constant expression",
                              "dcl.init.aggr");
        bool constant = false;
        VTRY_SET(r, integral_constant_expression(at, e, constant));
        if (!constant)
            return not_supported_because(
                at, "expr.const",
                "an array designator index not evaluated as a constant");
        common::Int128 value =
            integer_value(behavior, fundamental_of(e.type), e.value);
        if (value < 0)
            return ill_formed(at,
                              "an array designator's index shall not be "
                              "negative",
                              "dcl.init.aggr");
        if (value > static_cast<common::Int128>(UINT32_MAX))
            return not_supported_because(at, "dcl.init.aggr",
                                         "an array designator index too large");
        entry = static_cast<uint64_t>(value);
        index = 3;
    }
    first = bounds[0];
    last = bounds[0];
    if (operands == 2)
        last = bounds[1];
    if (last < first)
        return ill_formed(at, "an array designator's range is empty",
                          "dcl.init.aggr");
    if (bound_known && last >= bound)
        return ill_formed(at,
                          "an array designator's index shall be within the "
                          "array bounds",
                          "dcl.init.aggr");
    return AnalysisResult::WellFormed;
}

/* whether no conversion function of class from and no constructor of class
   to (beside its implicit ones, which take only to itself) can convert a
   from to a to: both defined, from with no conversion function (templates
   included), to with no user-declared constructor or constructor template,
   neither a base of the other */
bool SemanticAnalysis::no_class_conversion(EntityIndex from, EntityIndex to,
                                           ValueCategory category)
{
    require_complete(from);
    require_complete(to);
    const Entity &f = entity_table[from], &t = entity_table[to];
    if (f.kind != Entity::Kind::ClassType ||
        t.kind != Entity::Kind::ClassType || !f.details().size ||
        !t.details().size || class_defined_with_errors(from) ||
        class_defined_with_errors(to) || t.details().constructor_templates ||
        t.details().constructor_template)
        return false;
    bool ambiguous = false;
    if (base_step(from, to, ambiguous) || base_step(to, from, ambiguous))
        return false;
    /* (a closure type converts to a function pointer by a conversion
       function not listed among its members) */
    for (EntityIndex c : closure_entities)
        if (c == from || c == to)
            return false;
    /* (two specializations of one class template taking a non-type or
       template argument may be one specialization not yet told apart; a
       pack's explicit arguments are not extended by deduction yet, so
       the source's may be the one meant) */
    TemplateRef template_from = class_template_of(from);
    if (template_from && template_from == class_template_of(to)) {
        const FunctionTemplate &ft = function_templates[template_from];
        for (uint32_t i = 0; i < ft.parameter_count; i++)
            if (!template_parameter_nodes[ft.first_parameter + i].is(
                    SyntaxKind::TypeParameter) ||
                template_parameter_is_pack(ft.first_parameter + i))
                return false;
    }
    for (EntityIndex k : constructors_of(to))
        if (!entity_table[k].implicit)
            return false;
    OwnedArray<EntityIndex> functions, templates;
    if (!visible_conversion_functions(from, functions, templates) ||
        !templates.empty())
        return false;
    /* [over.match.copy]/1.2: the candidates are the conversion functions
       that yield the class or a class derived from it; one whose
       ref-qualifier the source's value category does not bind
       ([over.match.funcs]/5: & to an lvalue, && to an rvalue) is not
       viable */
    for (EntityIndex function : functions) {
        QualifiedType yields =
            type_table[entity_table[function].type.unqualified()].operand;
        const struct Type &y = type_table[yields.unqualified()];
        if (y.kind == Type::Kind::LvalueReference ||
            y.kind == Type::Kind::RvalueReference)
            yields = y.operand;
        EntityIndex k = element_class(yields);
        if (type_table[yields.unqualified()].kind != Type::Kind::ClassType ||
            !k)
            return false;
        bool unrelated = k != to;
        if (unrelated && base_step(k, to, ambiguous))
            unrelated = false;
        if (unrelated)
            continue;
        RefQualifier ref = entity_table[function].member_ref;
        if (ref == RefQualifier::None)
            return false;
        if (ref == RefQualifier::Rvalue && category != ValueCategory::Lvalue)
            return false;
        if (ref == RefQualifier::Lvalue && category == ValueCategory::Lvalue)
            return false;
        /* (an & one on an rvalue: viable when const, which binds) */
        if (ref == RefQualifier::Lvalue &&
            entity_table[function].member_cv.has(cv_const))
            return false;
    }
    return true;
}

/* whether constructor f of class c takes a c (or its base) in its first
   parameter by a standard conversion: the parameter, or what it refers to,
   is c or a base class of it */
bool SemanticAnalysis::constructor_parameter_related(EntityIndex c,
                                                     EntityIndex f)
{
    QualifiedType p =
        type_table.parameters(entity_table[f].type.unqualified())[0];
    const struct Type &pt = type_table[p.unqualified()];
    if (pt.kind == Type::Kind::LvalueReference ||
        pt.kind == Type::Kind::RvalueReference)
        p = pt.operand;
    const struct Type &named = type_table[p.unqualified()];
    if (named.kind != Type::Kind::ClassType)
        return named.kind == Type::Kind::Dependent ||
               named.kind == Type::Kind::None;
    if (named.entity == c)
        return true;
    bool ambiguous = false;
    if (base_step(c, named.entity, ambiguous))
        return true;
    return ambiguous;
}

} // namespace cplusplus
