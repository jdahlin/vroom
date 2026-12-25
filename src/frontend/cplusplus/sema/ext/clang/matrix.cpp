/*
 * matrix.cpp: [ext:clang_matrix_type] (clang Language Extensions, Matrix
 * Types): __attribute__((matrix_type(rows, columns))) on a typedef or an
 * alias-declaration of an integer or floating-point type, with
 * -fenable-matrix.  The type has clang's layout (rows * columns elements,
 * aligned as one).  Its values (operators, subscripts, the
 * __builtin_matrix_* builtins) are not analysed yet: an expression of the
 * type is unsupported.
 */
#include "common/int128.h"
#include "../../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"

namespace cplusplus
{

/* clang's limit: rows and columns each, and their product, at most 2^20 - 1 */
static constexpr uint64_t matrix_limit = 0xfffff;

/* one dimension of matrix_type: a positive integral constant expression */
AnalysisResult
SemanticAnalysis::clang_matrix_dimension(SyntaxRef at, SyntaxElement count,
                                         uint32_t &dimension,
                                         Optional<sema::Declared> &parameter)
{
    /* in a template's own declaration, a non-type template-parameter of
       integral type */
    if (Optional<sema::DependentEntity> named = value_parameter_named(count)) {
        if (!is_integral(entity_table[named].type))
            return not_supported_because(
                at, "ext.clang",
                "a matrix_type dimension naming a parameter of "
                "non-integral type");
        parameter = declared_or_none(named.value().index());
        return AnalysisResult::WellFormed;
    }
    ExpressionMeaning m;
    AnalysisResult r = expression(count, m);
    if (r == AnalysisResult::WellFormed)
        r = operand_value(at, m);
    bool constant = false;
    if (r != AnalysisResult::WellFormed)
        return r;
    if (is_integral(m.type))
        VTRY_SET(r, integral_constant_expression(at, m, constant));
    if (!constant)
        return ill_formed(at,
                          "matrix_type attribute requires an integer "
                          "constant",
                          "ext.clang");
    common::Int128 n =
        integer_value(tokens.files.behavior, fundamental_of(m.type), m.value);
    if (n < 1 || n > static_cast<common::Int128>(matrix_limit))
        return ill_formed(at,
                          "invalid matrix dimension: must be a positive "
                          "number of at most 1048575",
                          "ext.clang");
    dimension = static_cast<uint32_t>(n);
    return AnalysisResult::WellFormed;
}

/* matrix_type(R, C)'s two arguments */
AnalysisResult SemanticAnalysis::clang_matrix_dimensions(SyntaxRef at,
                                                         SyntaxElement first,
                                                         SyntaxElement second,
                                                         GnuAttributeSet &g)
{
    if (!tokens.files.behavior.enable_matrix)
        return ill_formed(at,
                          "matrix types extension is disabled; pass "
                          "-fenable-matrix to enable it",
                          "ext.clang");
    uint32_t rows = 0, columns = 0;
    Optional<sema::Declared> rows_parameter, columns_parameter;
    VTRY(r, clang_matrix_dimension(at, first, rows, rows_parameter));
    VTRY_SET(r, clang_matrix_dimension(at, second, columns, columns_parameter));
    if (static_cast<uint64_t>(rows) * columns > matrix_limit)
        return ill_formed(at, "matrix has too many elements", "ext.clang");
    g.ext_vector.matrix = true;
    g.ext_vector.matrix_rows = rows;
    g.ext_vector.matrix_columns = columns;
    g.ext_vector.matrix_rows_parameter = index_of(rows_parameter);
    g.ext_vector.matrix_columns_parameter = index_of(columns_parameter);
    return AnalysisResult::WellFormed;
}

/* the matrix g asks for, of the elements of type: an integer type (not
   bool or an enumeration) or a floating-point type, or a template's type
   parameter */
AnalysisResult SemanticAnalysis::clang_matrix_type(SyntaxRef at,
                                                   const GnuAttributeSet &g,
                                                   QualifiedType &type)
{
    const struct Type &element = type_table[type.unqualified()];
    /* (the clang this follows takes a _BitInt of any width) */
    bool valid =
        element.kind == Type::Kind::TemplateParameter ||
        element.kind == Type::Kind::BitInt ||
        (element.kind == Type::Kind::Fundamental &&
         element.fundamental != FundamentalType::Bool && is_arithmetic(type));
    if (!valid)
        return ill_formed(at, "invalid matrix element type", "ext.clang");
    type = QualifiedType::make(
        type_table.matrix_of(QualifiedType::make(type.unqualified(), cv_none),
                             g.ext_vector.matrix_rows,
                             g.ext_vector.matrix_columns,
                             g.ext_vector.matrix_rows_parameter,
                             g.ext_vector.matrix_columns_parameter),
        cv_none);
    return AnalysisResult::WellFormed;
}

/* [impl.clang] the matrix's size, or alignment: the elements in sequence */
uint64_t SemanticAnalysis::matrix_layout(const struct Type &record,
                                         bool alignment) const
{
    if (alignment)
        return alignment_of_type(record.operand);
    return (record.bound & 0xffffffff) * (record.bound >> 32) *
           size_of_type(record.operand);
}

/* [ext:clang_matrix_type] m[i][j]: the element of row i and column j, an
   lvalue where the matrix is one.  m[i] alone is a row, which only the
   second subscript takes (row_allowed); base is the matrix, or its row. */
AnalysisResult SemanticAnalysis::matrix_subscript(SyntaxRef n, bool row_allowed,
                                                  ExpressionMeaning &base,
                                                  ExpressionMeaning &index,
                                                  ExpressionMeaning &m)
{
    const struct Type matrix = type_table[base.type.unqualified()];
    if (depends_on_template_parameter(base.type))
        return not_supported_because(n, "ext.clang",
                                     "a subscript of a dependent matrix");
    if (!base.matrix_row && !row_allowed)
        return ill_formed(n,
                          "single subscript expressions are not allowed for "
                          "matrix values",
                          "ext.clang");
    if (base.category == ValueCategory::Prvalue && !base.matrix_row) {
        VTRY(r, operand_value(n, base));
    }
    VTRY(r, operand_value(n, index));
    promote_enumeration(index);
    if (!is_integral(index.type))
        return ill_formed(n, "matrix subscript is not an integer", "ext.clang");
    /* a constant index outside the dimension: the rows for the first
       subscript, the columns for the second */
    uint64_t limit = matrix.bound & 0xffffffff;
    if (base.matrix_row)
        limit = matrix.bound >> 32;
    if (index.evaluation == Constness::Constant) {
        common::Int128 v = integer_value(
            tokens.files.behavior, fundamental_of(index.type), index.value);
        if (v < 0 || v >= static_cast<common::Int128>(limit))
            return ill_formed(n, "matrix index is outside the allowed range",
                              "ext.clang");
    }
    QualifiedType type = base.type;
    ValueCategory category = base.category;
    if (!base.matrix_row) {
        m = ExpressionMeaning();
        m.type = type;
        m.category = category;
        m.matrix_row = true;
        m.evaluation = Constness::NotConstant;
        m.beyond_integral_constant = true;
        m.node = expression_node(SemanticNode::Kind::Subscript, m,
                                 n.first_token(), base.node, index.node);
        return AnalysisResult::WellFormed;
    }
    m = ExpressionMeaning();
    /* (clang gives the element the matrix's value category but not its
       qualifiers) */
    m.type = QualifiedType::make(matrix.operand.unqualified(), cv_none);
    m.category = category;
    m.evaluation = Constness::NotConstant;
    m.beyond_integral_constant = true;
    m.node = expression_node(SemanticNode::Kind::Subscript, m, n.first_token(),
                             base.node, index.node);
    return AnalysisResult::WellFormed;
}

/* [ext:clang_matrix_type] the built-in operators on matrix operands: + and -
   of two matrices of one type, * of an R x K and a K x C matrix of one
   element type, and the four of a matrix and a scalar of its element type
   (either side of + - *); every other operand pair of a matrix is invalid.
   A scalar of another type than the elements' is not analysed. */
AnalysisResult SemanticAnalysis::matrix_arithmetic(SyntaxRef n,
                                                   PreprocessingOpOrPunc op,
                                                   ExpressionMeaning &left,
                                                   ExpressionMeaning &right,
                                                   ExpressionMeaning &m)
{
    const Type l = type_table[left.type.unqualified()];
    const Type r = type_table[right.type.unqualified()];
    bool left_matrix = l.kind == Type::Kind::Matrix;
    bool right_matrix = r.kind == Type::Kind::Matrix;
    if ((left_matrix && depends_on_template_parameter(left.type)) ||
        (right_matrix && depends_on_template_parameter(right.type)))
        return not_supported_because(n, "ext.clang",
                                     "a matrix operator on a dependent type");
    QualifiedType result;
    if (op != PreprocessingOpOrPunc::Plus &&
        op != PreprocessingOpOrPunc::Minus &&
        op != PreprocessingOpOrPunc::Star && op != PreprocessingOpOrPunc::Slash)
        return ill_formed(n, "invalid operands to a matrix operator",
                          "ext.clang");
    if (left_matrix && right_matrix) {
        auto lr = static_cast<uint32_t>(l.bound);
        auto lc = static_cast<uint32_t>(l.bound >> 32);
        auto rr = static_cast<uint32_t>(r.bound);
        auto rc = static_cast<uint32_t>(r.bound >> 32);
        if (l.operand.unqualified() != r.operand.unqualified())
            return ill_formed(n, "invalid operands to a matrix operator",
                              "ext.clang");
        if (op == PreprocessingOpOrPunc::Plus ||
            op == PreprocessingOpOrPunc::Minus) {
            if (lr != rr || lc != rc)
                return ill_formed(n, "invalid operands to a matrix operator",
                                  "ext.clang");
            result = QualifiedType::make(left.type.unqualified(), cv_none);
        } else if (op == PreprocessingOpOrPunc::Star && lc == rr) {
            result = QualifiedType::make(
                type_table.matrix_of(l.operand, lr, rc), cv_none);
        } else {
            return ill_formed(n, "invalid operands to a matrix operator",
                              "ext.clang");
        }
    } else {
        /* a matrix and a scalar */
        const ExpressionMeaning *matrix_operand = &right;
        const ExpressionMeaning *scalar = &left;
        if (left_matrix) {
            matrix_operand = &left;
            scalar = &right;
        }
        if (!left_matrix && op == PreprocessingOpOrPunc::Slash)
            return ill_formed(n, "invalid operands to a matrix operator",
                              "ext.clang");
        const struct Type &matrix =
            type_table[matrix_operand->type.unqualified()];
        if (scalar->type.unqualified() != matrix.operand.unqualified())
            return not_supported_because(
                n, "ext.clang",
                "a matrix operator with a scalar that is not of the "
                "elements' type");
        result =
            QualifiedType::make(matrix_operand->type.unqualified(), cv_none);
    }
    m = ExpressionMeaning();
    m.type = result;
    m.category = ValueCategory::Prvalue;
    m.evaluation = Constness::NotConstant;
    return AnalysisResult::WellFormed;
}

} // namespace cplusplus
