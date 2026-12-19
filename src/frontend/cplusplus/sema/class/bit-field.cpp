/*
 * bit-field.cpp: [class.bit] Bit-fields: the declaration of a bit-field
 * member (/1, /2); its allocation is the layout's
 * (abi/itanium/layout.cpp).
 */
#include "common/int128.h"
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"

namespace cplusplus
{

/* [ext:clang_vla] clang folds an integer constant that reads nothing but
   casts as reinterpret_cast does ((long)(S *)6), with a warning: a
   bit-field's width, an enumerator's value */
void SemanticAnalysis::fold_reinterpreted_integer(ExpressionMeaning &m,
                                                  bool &constant)
{
    ConstantValue folded;
    if (!constant && m.node &&
        evaluate_value(m.node, folded) == Constness::NotConstant &&
        evaluation_rule_note() &&
        strstr(evaluation_rule_note(), "reinterpret_cast") &&
        fold_constant(m.node, folded) == Constness::Constant &&
        folded.kind == ConstantValue::Kind::Integer) {
        constant = true;
        m.value = static_cast<uint64_t>(folded.integer);
    }
}

/*
 * [class.bit]/1: "A member-declarator of the form
 *     identifier_opt attribute-specifier-seq_opt : constant-expression brace-or-equal-initializer_opt
 * specifies a bit-field.  The optional attribute-specifier-seq appertains
 * to the entity being declared.  A bit-field shall not be a static member.
 * A bit-field shall have integral or enumeration type ...  The
 * constant-expression shall be an integral constant expression with a
 * value greater than or equal to zero and is called the width of the
 * bit-field.  If the width of a bit-field is larger than the width of the
 * bit-field's type (or, in case of an enumeration type, of its underlying
 * type), the extra bits are padding bits.  Allocation of bit-fields within
 * a class object is implementation-defined."  /2: "A declaration for a
 * bit-field that omits the identifier declares an unnamed bit-field.
 * Unnamed bit-fields are not members and cannot be initialized. ... As a
 * special case, an unnamed bit-field with a width of zero specifies
 * alignment of the next bit-field at an allocation unit boundary.  Only
 * when declaring an unnamed bit-field may the width be zero."
 *
 * The allocation is the layout's, at the closing } (abi/itanium/layout.cpp:
 * clang's for aarch64 Linux).  Bit-fields with
 * padding bits, with an initializer or attributes are not
 * analysed yet.
 */
AnalysisResult SemanticAnalysis::member_bit_field(sema::Class c,
                                                  SyntaxRef declaration,
                                                  SyntaxElement d,
                                                  const Specified &s,
                                                  Access access)
{
    TokenIndex id = 0;
    uint32_t k = 0;
    if (k < d.size() && first_element(d.elements(k)).is_token() &&
        first_element(d.elements(k)).is_identifier()) {
        id = first_element(d.elements(k)).token();
        k++;
    }
    SyntaxRef default_init = 0;
    if (k + 3 == d.size() &&
        first_element(d.elements(k)).is(PreprocessingOpOrPunc::Colon) &&
        first_element(d.elements(k + 2))
            .is(SyntaxKind::BraceOrEqualInitializer,
                SyntaxKind::BracedInitList) &&
        tokens.files.behavior.edition >= StandardEdition::Cplusplus20) {
        default_init = first_element(d.elements(k + 2));
    } else if (k + 2 != d.size() ||
               !first_element(d.elements(k)).is(PreprocessingOpOrPunc::Colon)) {
        /* attributes, a brace-or-equal-initializer */
        return not_supported_because(
            d, "class.bit",
            "a bit-field declarator with attributes, an initializer or another "
            "form than name : width");
    }
    SyntaxElement width_expression = first_element(d.elements(k + 1));
    /* [dcl.stc]/8: mutable applies to a bit-field as to any non-static
       data member (LLVM's mutable bool IsSplatSet : 1) */
    /* [class.bit]/1: a member-declarator of a non-static data member */
    if (s.static_)
        return ill_formed(declaration, "a static member cannot be a bit-field",
                          "class.bit");
    /* [class.bit]/1: a bit-field is a data member, which a typedef
       declaration does not declare ([dcl.typedef]/1) */
    if (s.typedef_)
        return ill_formed(declaration, "a typedef member cannot be a bit-field",
                          "class.bit");
    /* [ext:microsoft_declspec] a property names its accessors' member:
       an unnamed bit-field cannot be one (clang: "anonymous property is
       not supported") */
    if (!id && s.gnu_flags.has(GnuFlag::MsProperty))
        return ill_formed(declaration, "a property shall be named", "ext.gnu");
    if (!s.has_type || s.static_ || s.extern_ || s.inline_ || s.constexpr_ ||
        s.aligned || (s.gnu_flags.without(GnuFlag::DefaultVisibility)))
        return not_supported_because(
            declaration, "class.bit",
            "a bit-field with no type or with a specifier such as static, "
            "constexpr, alignment or a GNU attribute");
    QualifiedType type = s.type;
    const struct Type record = type_table[type.unqualified()];
    /* [class.bit]/1: "A bit-field shall have integral or enumeration
       type"; an enumeration whose underlying type is not fixed yet (an
       incomplete one) has no size */
    bool enumeration = record.kind == Type::Kind::Enumeration;
    if (enumeration && !size_of_type(type))
        return not_supported_because(
            declaration, "class.bit",
            "a bit-field of an enumeration type with no known size");
    /* [ext:clang_bit_int] a _BitInt bit-field: its layout is not written */
    if (record.kind == Type::Kind::BitInt)
        return not_supported_because(declaration, "ext.clang",
                                     "a bit-field of _BitInt type");
    if (!enumeration && (record.kind != Type::Kind::Fundamental ||
                         !fundamental_type_is_integral(record.fundamental)))
        return ill_formed(declaration,
                          "a bit-field shall have integral or enumeration "
                          "type",
                          "class.bit");
    ExpressionMeaning w;
    VTRY(r, expression(width_expression, w));
    /* [expr.const]/10: a class object is implicitly converted */
    if (type_table[w.type.unqualified()].kind == Type::Kind::ClassType) {
        VTRY_SET(r, switch_class_condition(declaration, w));
    }
    VTRY_SET(r, operand_value(declaration, w));
    promote_enumeration(w);
    if (!is_integral(w.type))
        return not_supported_because(
            declaration, "class.bit",
            "a bit-field width that is not of integral type");
    /* [class.bit]/1: "The constant-expression shall be an integral
       constant expression with a value greater than or equal to zero and
       is called the width of the bit-field." */
    if (w.node && (fundamental_of(w.type) == FundamentalType::Int128 ||
                   fundamental_of(w.type) == FundamentalType::UnsignedInt128)) {
        ConstantEvaluation state;
        ConstantValue v;
        if (evaluate_node(state, w.node, v) == Constness::Constant &&
            v.kind == ConstantValue::Kind::Integer) {
            if (fundamental_of(w.type) == FundamentalType::Int128 &&
                static_cast<common::Int128>(v.integer) < 0)
                return ill_formed(declaration,
                                  "the width of a bit-field shall be greater "
                                  "than or equal to zero",
                                  "class.bit");
            if (v.integer > UINT64_MAX)
                return ill_formed(declaration,
                                  "the width of a bit-field is too wide",
                                  "class.bit");
        }
    }
    bool constant_width = false;
    VTRY_SET(r, integral_constant_expression(declaration, w, constant_width));
    fold_reinterpreted_integer(w, constant_width);
    /* [impl.clang] a width that is no constant expression and folds
       (clang warns), an allocation not deallocated too */
    if (!constant_width && w.node) {
        ConstantEvaluation state;
        state.folding = true;
        ConstantValue folded;
        if (evaluate_node(state, w.node, folded) == Constness::Constant &&
            folded.kind == ConstantValue::Kind::Integer) {
            constant_width = true;
            w.value = static_cast<uint64_t>(folded.integer);
        }
    }
    if (!constant_width)
        return not_a_constant_expression(declaration);
    common::Int128 width_value =
        integer_value(tokens.files.behavior, fundamental_of(w.type), w.value);
    if (width_value < 0)
        return ill_formed(declaration,
                          "the width of a bit-field shall be greater than or "
                          "equal to zero",
                          "class.bit");
    if (width_value == 0 && id)
        return ill_formed(declaration,
                          "only when declaring an unnamed bit-field may the "
                          "width be zero",
                          "class.bit");
    uint64_t alignment = alignment_of_type(type);
    if (!alignment || width_value > UINT16_MAX)
        /* padding bits (clang's warning) */
        return not_supported_because(declaration, "class.bit",
                                     "a bit-field wider than its type (padding "
                                     "bits) or of unknown alignment");
    auto width = static_cast<uint64_t>(width_value);
    uint32_t name = 0;
    Optional<sema::Declared> hides;
    if (id) {
        name = tokens.identifier(id);
        Optional<sema::Declared> prior = c.scope().bound(name);
        /* [basic.lookup]/4: a data member hides a class or enumeration
           of its name declared in the class (clang's
           Decl::IdentifierNamespace) */
        if (prior && entity_table[prior].enclosing == c &&
            (entity_table[prior].kind == Entity::Kind::ClassType ||
             entity_table[prior].kind == Entity::Kind::Enumeration))
            hides = prior;
        else if (prior)
            return not_supported_because(
                declaration, "class.mem",
                "a bit-field with the name of an earlier member");
    }
    sema::Field e = make_data_member(c, name, type);
    entity_table[e].bit_field = true;
    if (hides)
        entity_table.set(entity_table[e], &EntityDetails::hidden_type,
                         index_of(hides));
    entity_table[e].mutable_member = s.mutable_;
    entity_table.set(entity_table[e], &EntityDetails::bit_width,
                     static_cast<uint16_t>(width));
    if (default_init)
        entity_table.set(entity_table[e], &EntityDetails::default_initializer,
                         default_init);
    entity_table[e].linkage_of_name = c.linkage_of_name();
    entity_table[e].access = access;
    entity_table.add_declaration(e, declaration);
    if (name)
        entity_table.bind(c, name, e);
    last_declared = e;
    return AnalysisResult::WellFormed;
}

} // namespace cplusplus
