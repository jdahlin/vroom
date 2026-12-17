/*
 * pack-indexing.cpp: [ext:clang_pack_indexing] (clang Language Extensions,
 * Pack indexing: C++26's P2662R3, which clang accepts in every mode and
 * libc++'s tuple and integer_sequence use): one element of a pack, from 0.
 *
 *     simple-type-specifier:
 *         clang-pack-index-specifier
 *
 *     clang-pack-index-specifier:
 *         identifier ... [ constant-expression ]
 *
 *     primary-expression:
 *         clang-pack-index-expression
 *
 *     clang-pack-index-expression:
 *         identifier ... [ constant-expression ]
 *
 * The identifier names a pack; the index is a converted constant expression
 * of type std::size_t less than the pack's size.  The element is what the
 * identifier denotes in the pattern of an expansion of the pack
 * ([temp.variadic]/5) analysed for that element.
 */
#include "../../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"

namespace cplusplus
{

/*
 * The element n names.  dependent: the pack is the template's own, not
 * bound to elements, or the index is value-dependent
 * ([temp.dep.constexpr]/2), and element is not set.
 */
AnalysisResult SemanticAnalysis::pack_index(SyntaxRef n, uint32_t &element,
                                            bool &dependent)
{
    element = 0;
    dependent = false;
    TokenIndex name = first_element(n.elements()).token();
    uint32_t count = 0;
    bool own = false;
    if (!expansion_count(name, name + 1, count, own)) {
        if (!own)
            return not_supported_because(
                n, "ext.clang", "an index into a pack that has no rules here");
        dependent = true;
        return AnalysisResult::WellFormed;
    }
    SyntaxElement index = first_element(n.elements(3));
    TokenIndex first = first_token(index);
    TokenIndex end = first + 1;
    if (!index.is_token())
        end = index.end_token();
    if (names_dependent_entity(first, end)) {
        dependent = true;
        return AnalysisResult::WellFormed;
    }
    ExpressionMeaning m;
    AnalysisResult r = expression(index, m);
    if (r != AnalysisResult::WellFormed)
        return r;
    VTRY_SET(r, operand_value(n, m));
    bool constant = false;
    if (is_integral(m.type)) {
        VTRY_SET(r, converted_constant_expression(n, m, size_fundamental_type(),
                                                  constant));
    }
    if (!constant)
        return ill_formed(n,
                          "the index of a pack indexing is an integral "
                          "constant expression",
                          "ext.clang");
    if (m.value >= count)
        return ill_formed(n,
                          "the index of a pack indexing is less than the "
                          "size of the pack",
                          "ext.clang");
    element = static_cast<uint32_t>(m.value);
    return AnalysisResult::WellFormed;
}

/* [ext:clang_pack_indexing] T...[I] as a type */
AnalysisResult SemanticAnalysis::pack_index_type(SyntaxRef n,
                                                 QualifiedType &type,
                                                 Qualifiers &cv)
{
    uint32_t element = 0;
    bool dependent = false;
    VTRY(r, pack_index(n, element, dependent));
    /* [temp.names]/1, [temp.arg.template]: a template template-parameter's
       element names a class template, whose specialization a type needs
       its arguments for (before C++17, which deduces them from an
       initializer, [dcl.type.class.deduct]): [impl.clang] "too few
       template arguments for template template parameter" */
    /* (the template's own error, whatever its argument: in an
       instantiation not the specialization's, count_error) */
    if (tokens.files.behavior.edition < StandardEdition::Cplusplus17 &&
        pack_index_template_parameter(n, element, dependent)) {
        ScopedValue<bool> independent(argument_named, false);
        return ill_formed(n,
                          "a template template-parameter pack's element "
                          "used as a type without template arguments",
                          "temp.names");
    }
    if (dependent) {
        /* [temp.dep.type]: a type known by how it is written */
        type = QualifiedType::make(dependent_written_type(n), cv_none);
        return AnalysisResult::WellFormed;
    }
    TokenIndex name = first_element(n.elements()).token();
    ExpansionScope scope(*this, true, element, true);
    LookupResult found =
        lookup_unqualified(tokens.identifier(name), LookupFilter::Types);
    if (!found.entity ||
        entity_table[index_of(found.entity)].kind != Entity::Kind::TypedefName)
        return not_supported_because(
            n, "ext.clang",
            "a pack-index-specifier whose element is not an analysed type");
    QualifiedType t = entity_table[index_of(found.entity)].type;
    type = QualifiedType::make(t.unqualified(), cv_none);
    cv |= t.cv();
    return AnalysisResult::WellFormed;
}

bool SemanticAnalysis::pack_index_template_parameter(SyntaxRef n,
                                                     uint32_t element,
                                                     bool dependent)
{
    TokenIndex name = first_element(n.elements()).token();
    LookupResult found =
        lookup_unqualified(tokens.identifier(name), LookupFilter::Any);
    if (found.entity &&
        is_template_template_parameter(declared_of(index_of(found.entity))))
        return true;
    /* (in an instantiation the pack is bound: its element's kind) */
    if (dependent)
        return false;
    EntityIndex pack = index_of(find_pack(tokens.identifier(name)));
    return pack && element < entity_table[pack].member_count &&
           class_template_of(declared_or_none(
               pack_elements[entity_table[pack].value + element]));
}

/* [ext:clang_pack_indexing] E...[I] as an expression */
AnalysisResult SemanticAnalysis::pack_index_expression(SyntaxRef n,
                                                       ExpressionMeaning &m)
{
    uint32_t element = 0;
    bool dependent = false;
    VTRY(r, pack_index(n, element, dependent));
    if (dependent)
        return not_supported_because(n, "temp.dep.expr",
                                     "a type-dependent pack indexing");
    ExpansionScope scope(*this, true, element);
    LookupResult found = lookup_unqualified(
        tokens.identifier(first_element(n.elements()).token()),
        LookupFilter::Any);
    if (found.entity &&
        entity_table[index_of(found.entity)].kind == Entity::Kind::TypedefName)
        return not_supported_because(
            n, "expr.type.conv",
            "a pack-index-specifier as the type of a conversion");
    return expression(first_element(n.elements()), m);
}

} // namespace cplusplus
