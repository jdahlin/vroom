/*
 * type-id.cpp: [dcl.name] Type names.
 *
 * [dcl.name]/1: "To specify type conversions explicitly, and as an argument
 * of sizeof, alignof, new, or typeid, the name of a type shall be
 * specified."
 *
 *     type-id:
 *         type-specifier-seq abstract-declarator_opt
 *
 * The abstract-declarator is declaration/declarator.cpp's declarator in its
 * abstract form.  The type-specifier-seq is parsed as a
 * defining-type-specifier-seq: [dcl.type]/3's rule that a type-specifier-seq
 * has no class-specifier or enum-specifier is a semantic one.
 */
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"

namespace cplusplus
{

/*
 * [dcl.name]/1: "It is possible to identify uniquely the location in the
 * abstract-declarator where the identifier would appear if the
 * construction were a declarator in a declaration.  The named type is then
 * the same as the type of the hypothetical identifier."
 */
/*
 * [ext:gnu_attributes] A typedef-name declared with aligned has that
 * alignment for an object or member of the type it names; a declarator
 * that makes a pointer, reference or function leaves it behind, an array
 * keeps it (the elements', [dcl.array]/1).
 */
uint32_t SemanticAnalysis::typedef_alignment_of(const Specified &s,
                                                QualifiedType declared) const
{
    if (!s.typedef_aligned)
        return 0;
    TypeIndex t = declared.unqualified();
    while (t != s.type.unqualified() && type_table[t].kind == Type::Kind::Array)
        t = type_table[t].operand.unqualified();
    if (t != s.type.unqualified())
        return 0;
    return s.typedef_aligned;
}

/*
 * clang: "size of array element of type 'T' (N bytes) isn't a multiple of
 * its alignment (M bytes)": an array of `element`, a typedef-name declared
 * with aligned, whose alignment (`through`, typedef_alignment_of) must divide
 * its size (not of one that names an array, whose alignment is the whole array's).
 */
AnalysisResult SemanticAnalysis::array_element_alignment(SyntaxRef at,
                                                         QualifiedType declared,
                                                         QualifiedType element,
                                                         uint32_t through)
{
    if (!through ||
        type_table[declared.unqualified()].kind != Type::Kind::Array)
        return AnalysisResult::WellFormed;
    if (type_table[element.unqualified()].kind == Type::Kind::Array) {
        if (size_of_type(declared) % through &&
            declared.unqualified() != element.unqualified())
            return not_supported_because(
                at, "ext.gnu", "an array padded to its element's alignment");
        return AnalysisResult::WellFormed;
    }
    uint64_t size = size_of_type(element);
    if (size && size % through)
        return ill_formed(at,
                          "the size of an array's element is a multiple of "
                          "its alignment",
                          "ext.gnu");
    return AnalysisResult::WellFormed;
}

/* whether an abstract declarator has a trailing-return-type ([dcl.decl]/5) */
bool SemanticAnalysis::has_trailing_return_type(SyntaxElement d) const
{
    if (d.is_token())
        return false;
    if (d.is(SyntaxKind::TrailingReturnType))
        return true;
    for (SyntaxElement c : d.elements())
        if (has_trailing_return_type(c))
            return true;
    return false;
}

Analysed<QualifiedType>
SemanticAnalysis::type_id(TypeId n, Optional<uint32_t &> typedef_alignment)
{
    if (!n.type_specifier_seq() || n.size() > 2)
        return not_supported_because(n, "dcl.name",
                                     "a type-id of an unexpected shape");
    /* [temp.variadic]/5: a template-argument's pack expansion, T ...
       (type_id_expansion: its pattern analysed) */
    uint32_t count = n.size();
    bool expansion = type_id_expansion;
    type_id_expansion = false;
    if (expansion && count == 2 &&
        first_element(n.elements(1)).is(PreprocessingOpOrPunc::Ellipsis))
        count = 1;
    bool run_time_bounds =
        (variable_type_id && function_state.active) || variable_trait_type_id;
    variable_type_id = false;
    variable_trait_type_id = false;
    Specified s;
    const char *forbidden = placeholder_forbidden;
    placeholder_forbidden = "";
    /* [dcl.spec.auto]/3 and [dcl.fct]/2: auto before a declarator
       with a trailing-return-type, in a type-id too (auto(*)() -> void) */
    if (count == 2 &&
        first_element(n.elements(1)).is(SyntaxKind::AbstractDeclarator) &&
        (!forbidden[0] ||
         has_trailing_return_type(first_element(n.elements(1)))))
        placeholder_allowed = true;
    if (!placeholder_allowed)
        placeholder_forbidden = forbidden;
    /* [ext:clang_ext_vector_type] [ext:clang_matrix_type] T
       __attribute__((ext_vector_type(N))) or matrix_type(R, C) in a type-id
       makes the type a vector or a matrix */
    s.ext_vector.allowed =
        tokens.files.behavior.has(Extension::ClangExtVectorType);
    VTRY(r, decl_specifier_seq(n.type_specifier_seq(), s, false));
    if (!s.has_type)
        return not_supported_because(n, "dcl.name",
                                     "a type-id whose specifiers name no type");
    QualifiedType type = s.type;
    if (s.ext_vector.given()) {
        GnuAttributeSet g;
        g.ext_vector = s.ext_vector;
        VTRY_SET(r, clang_ext_vector_type(n, g, type));
    }
    if (count == 1) {
        if (typedef_alignment)
            typedef_alignment.value() = s.typedef_aligned;
        return type;
    }
    DeclaratorMeaning m;
    ScopedValue<bool> run_time(variable_length_declarator, run_time_bounds);
    VTRY_SET(r, declarator(current_declaration, first_element(n.elements(1)),
                           type, m));
    if (m.has_id)
        return not_supported_because(
            n, "dcl.name", "an abstract declarator that declares a name");
    const uint32_t through = typedef_alignment_of(s, type);
    VTRY(checked, array_element_alignment(n, type, s.type, through));
    if (typedef_alignment)
        typedef_alignment.value() = through;
    return type;
}

} // namespace cplusplus
