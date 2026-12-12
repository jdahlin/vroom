/*
 * expression.cpp: [expr.pre] Expressions: the analysis of one expression,
 * by the nonterminal the parser gave it.
 *
 * [expr.pre]/1: "An expression is a sequence of operators and operands
 * that specifies a computation."  Each nonterminal's rules are in the file
 * of its subclause (primary-expression.cpp, unary-expression.cpp,
 * binary-expression.cpp ...); here they are dispatched, and every expression
 * with a meaning is recorded for the type and constant claims
 * (-fcxx-dump=type-claims).
 */
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"

namespace cplusplus
{

/* [ext:gnu_float128]: a name of an object, or a cast (which analysis
   allows only to the type itself or void), is a value only passed on */
bool SemanticAnalysis::passes_binary128(SyntaxElement e,
                                        const ExpressionMeaning &m) const
{
    SyntaxElement operand = e;
    while (operand.is(SyntaxKind::PrimaryExpression) && operand.size() == 3 &&
           first_element(operand.elements())
               .is(PreprocessingOpOrPunc::LeftParenthesis))
        operand = first_element(operand.elements(1));
    if (operand.is(SyntaxKind::CastExpression))
        return true;
    if (!m.node || m.category != ValueCategory::Lvalue)
        return false;
    const SemanticNode &n = semantics[m.node];
    return (n.kind == SemanticNode::Kind::Entity &&
            n.as<SemanticNode::Kind::Entity>().entity()) ||
           (n.kind == SemanticNode::Kind::Member &&
            n.as<SemanticNode::Kind::Member>().member());
}

/* [ext:gnu_float128], [ext:gnu_complex] */
bool SemanticAnalysis::binary128_or_complex(QualifiedType t) const
{
    const struct Type record = type_table[t.unqualified()];
    return record.kind == Type::Kind::Complex ||
           (record.kind == Type::Kind::Fundamental &&
            record.fundamental == FundamentalType::Float128);
}

/* [ext:gnu_complex]: the conversions of a complex value are not analysed:
   only an identity is; [ext:gnu_float128] __float128's are the floating
   conversions ([conv.double], [conv.fpint]), except to or from x87's long
   double, which clang refuses (neither holds the other's values) */
bool SemanticAnalysis::binary128_conversion(QualifiedType from,
                                            QualifiedType to) const
{
    if (from.unqualified() == to.unqualified())
        return false;
    auto complex = [&](QualifiedType t) {
        return type_table[t.unqualified()].kind == Type::Kind::Complex;
    };
    if (complex(from) || complex(to))
        return true;
    FundamentalType f = fundamental_of(from), t = fundamental_of(to);
    bool float128 =
        f == FundamentalType::Float128 || t == FundamentalType::Float128;
    bool long_double =
        f == FundamentalType::LongDouble || t == FundamentalType::LongDouble;
    if (float128 && long_double)
        return true;
    /* (an arithmetic type, an enumeration or bool: the standard
       conversions; a class, a pointer: not analysed) */
    if (float128 && (!is_arithmetic(from) || !is_arithmetic(to)))
        return type_table[from.unqualified()].kind != Type::Kind::Enumeration &&
               type_table[to.unqualified()].kind != Type::Kind::Enumeration;
    return false;
}

/* [ext:gnu_float128] the operand of a call: a binary128 object's name is
   a value that is only passed on */
AnalysisResult SemanticAnalysis::passed_expression(SyntaxElement e,
                                                   ExpressionMeaning &m)
{
    binary128_value_passes = true;
    atomic_object_operand = true;
    AnalysisResult r = expression(e, m);
    binary128_value_passes = false;
    atomic_object_operand = false;
    return r;
}

AnalysisResult SemanticAnalysis::passed_target_expression(SyntaxElement e,
                                                          QualifiedType target,
                                                          ExpressionMeaning &m)
{
    binary128_value_passes = true;
    atomic_object_operand = true;
    AnalysisResult r = target_expression(e, target, m);
    binary128_value_passes = false;
    atomic_object_operand = false;
    return r;
}

AnalysisResult SemanticAnalysis::expression(SyntaxElement e,
                                            ExpressionMeaning &m)
{
    m = ExpressionMeaning();
    /* [implimits]/2.1: "Nesting levels of parenthesized expressions" and
       the operands of a long chain of operators recurse here; a chain of
       tens of thousands of terms ends in a diagnostic, not a crash. */
    if (port::stack_guard_low())
        return not_supported_because(
            current_declaration, "implimits",
            "expression nesting too deep: the stack is nearly exhausted");
    ScopedValue<TokenIndex> operation_at(floating_at, e.first_token());
    bool passes = binary128_value_passes;
    binary128_value_passes = false;
    bool atomic_object = atomic_object_operand;
    atomic_object_operand = false;
    if (e.is(SyntaxKind::PrimaryExpression,
             SyntaxKind::GnuExtensionExpression)) {
        binary128_value_passes = passes;
        atomic_object_operand = atomic_object;
    }
    VTRY(r, expression_kind(e, m));
    atomic_object_operand = false;
    /* [ext:clang_atomic], [ext:clang_bit_int] the operations on an atomic
       object or a _BitInt are not analysed yet */
    Type::Kind k = type_table[m.type.unqualified()].kind;
    (void)passes;
    /* [ext:gnu_float128] binary128 arithmetic is analysed, its values are
       not kept (a double does not hold them): no __float128 constant */
    if (k == Type::Kind::Fundamental &&
        type_table[m.type.unqualified()].fundamental ==
            FundamentalType::Float128 &&
        m.evaluation == Constness::Constant)
        m.evaluation = Constness::Unknown;
    if ((k == Type::Kind::Atomic &&
         (m.category == ValueCategory::Prvalue ||
          (!atomic_value_type(m.type) && !atomic_class_value_type(m.type)))) ||
        (k == Type::Kind::BitInt &&
         type_table[m.type.unqualified()].bound > 64) ||
        (k == Type::Kind::ExtVector &&
         (type_table[m.type.unqualified()].bound &
          (type_table[m.type.unqualified()].bound - 1)))) {
        if (e.is_token())
            return not_supported_because(
                current_declaration, "ext.clang",
                "a value of atomic prvalue, _BitInt or ext_vector of 3 type");
        return not_supported_because(
            e, "ext.clang",
            "a value of atomic prvalue, _BitInt or ext_vector of 3 type");
    }
    /* [expr.type]/2: "If a prvalue initially has the type "cv T", where T
       is a cv-unqualified non-class, non-array type, the type of the
       expression is adjusted to T prior to any further analysis." */
    const struct Type record = type_table[m.type.unqualified()];
    if (m.category == ValueCategory::Prvalue &&
        record.kind != Type::Kind::ClassType &&
        record.kind != Type::Kind::Array) {
        /* ([ext:gnu_restrict] this of a __restrict member function stays
           X *__restrict, as clang has it; no other prvalue keeps it) */
        Qualifiers kept = cv_none;
        if (e.is(StandardKeyword::This))
            kept = m.type.cv() & cv_restrict;
        m.type = QualifiedType::make(m.type.unqualified(), kept);
    }
    if (m.node && semantics[m.node].type != m.type)
        m.node = semantics.with(
            m.node, [&](SemanticNode &changed) { changed.type = m.type; });
    AnalysedExpression x;
    x.at = e;
    x.declaration = current_declaration;
    x.meaning = m;
    x.place = claim_place;
    x.placeable = current_scope == claim_scope;
    /* in a lambda's body a claim is an unevaluated operand, where clang
       gives a name of an entity the lambda captures by copy the entity's
       type, not the capture's ([expr.prim.id.unqual]/2) */
    if (current_lambda())
        x.placeable = false;
    /* a name in its own declaration's initializer: [basic.scope.pdecl]/1
       "The point of declaration for a name is immediately after its
       complete declarator ([dcl.decl]) and before its initializer (if
       any)", but the initializer can complete the type (an array's bound),
       so after the declaration the name may have another type */
    if (e.is_identifier()) {
        const struct Type &named = type_table[m.type.unqualified()];
        if (named.kind == Type::Kind::Array && !named.bound_known)
            x.placeable = false;
    }
    /* (a property assigned: the meaning is its put= call's, not the
       left operand's, property_use) */
    bool claimed = true;
    if (property_put_left &&
        SyntaxChild(e).bits == SyntaxChild(property_put_left).bits) {
        property_put_left = SyntaxElement();
        claimed = false;
    }
    if (property_put_whole &&
        SyntaxChild(e).bits == SyntaxChild(property_put_whole).bits) {
        property_put_whole = SyntaxElement();
        claimed = false;
    }
    /* 88 bytes an expression, read by the analysis dumps alone */
    if (record_claims && claimed) {
        note_expression_of(x.meaning.node);
        expressions.append(x);
    }
    /* [ext:clang_atomic] an atomic object (the expression's type, as
       clang's) is read where it is not the operand of &, sizeof or an
       assignment's left operand (C23 6.3.2.1/2: an lvalue of atomic type
       converts to the value of its type's unqualified, non-atomic
       version), with one atomic load; the lvalue an assignment or a prefix
       ++ or -- results in ([expr.ass]/1) is read only where its value is
       used (operand_value), not where it is discarded */
    if (k == Type::Kind::Atomic && !atomic_object && m.node &&
        semantics[m.node].kind != SemanticNode::Kind::Assignment &&
        semantics[m.node].kind != SemanticNode::Kind::Increment) {
        SyntaxRef at = current_declaration;
        if (!e.is_token())
            at = e;
        VTRY_SET(r, operand_value(at, m));
    }
    return AnalysisResult::WellFormed;
}

/*
 * [expr.pre]/1: "[expr] defines the syntax, order of evaluation, and
 * meaning of expressions": one function per production of the grammar,
 * [expr.prim] (literals, this, id-expressions, parentheses) to
 * [expr.comma], chosen by the node's kind.
 */
AnalysisResult SemanticAnalysis::expression_kind(SyntaxElement e,
                                                 ExpressionMeaning &m)
{
    if (e.is_token()) {
        const Token &t = tokens[e.token()];
        /* true, false and nullptr are keywords that are literals */
        if (t.literal == LiteralKind::UserDefinedLiteral)
            return user_defined_literal(e.token(), m);
        if (t.literal != LiteralKind::None) {
            /* the value of a literal analysis does not evaluate (a long
               double's) is the token's */
            AnalysisResult r = literal(e.token(), m);
            SemanticNode::Kind kind = SemanticNode::Kind::Constant;
            if (t.literal == LiteralKind::StringLiteral)
                kind = SemanticNode::Kind::StringLiteral;
            /* (an imaginary constant made its own node, its two parts) */
            const bool made = m.node && semantics[m.node].kind ==
                                            SemanticNode::Kind::ComplexValue;
            if (r == AnalysisResult::WellFormed && !made)
                m.node = expression_node(kind, m, e.token());
            return r;
        }
        if (t.kind == TokenKind::Identifier)
            return id_expression(e.token(), m);
        if (t.kind == TokenKind::Keyword &&
            syntax_parser.keyword_of(t) == StandardKeyword::This)
            return this_pointer(e.token(), m);
        if (t.kind == TokenKind::Keyword &&
            syntax_parser.extension_keyword_of(t) ==
                ExtensionKeyword::PredefinedName)
            return predefined_name(e.token(), m);
        return not_supported_because(
            current_declaration, "expr.prim",
            "a primary expression starting with an unhandled token");
    }
    switch (e.kind()) {
    case SyntaxKind::GnuExtensionExpression:
        /* [ext:gnu_extension_keyword]: __extension__ changes no meaning */
        return expression(first_element(e.elements(1)), m);
    case SyntaxKind::PrimaryExpression:
        return parenthesized(e, m);
    case SyntaxKind::QualifiedId:
        return qualified_id(e, m);
    case SyntaxKind::UnaryExpression:
        return unary(e, m);
    case SyntaxKind::PostfixExpression:
        return postfix(e, m);
    case SyntaxKind::CastExpression:
        return cast(e, m);
    case SyntaxKind::PmExpression:
    case SyntaxKind::CompareExpression:
    case SyntaxKind::MultiplicativeExpression:
    case SyntaxKind::AdditiveExpression:
    case SyntaxKind::ShiftExpression:
    case SyntaxKind::RelationalExpression:
    case SyntaxKind::EqualityExpression:
    case SyntaxKind::AndExpression:
    case SyntaxKind::ExclusiveOrExpression:
    case SyntaxKind::InclusiveOrExpression:
    case SyntaxKind::LogicalAndExpression:
    case SyntaxKind::LogicalOrExpression:
        return binary(e, m);
    case SyntaxKind::ConditionalExpression:
        return conditional(e, m);
    case SyntaxKind::AssignmentExpression:
        return assignment(e, m);
    case SyntaxKind::Expression:
        return comma(e, m);
    case SyntaxKind::NewExpression:
        return new_expression(e, m);
    case SyntaxKind::DeleteExpression:
        return delete_expression(e, m);
    case SyntaxKind::ThrowExpression:
        return throw_expression(e, m);
    case SyntaxKind::FoldExpression:
        return fold(e, m);
    case SyntaxKind::LambdaExpression:
        return lambda_expression(e, m);
    case SyntaxKind::ClangBlockLiteral:
        return clang_block_literal(e, m);
    case SyntaxKind::NoexceptExpression:
        return noexcept_operator(e, m);
    case SyntaxKind::SimpleTemplateId:
        return variable_template_id(e, m);
    case SyntaxKind::RequiresExpression:
        return requires_expression(e, m);
    case SyntaxKind::ClangTypeTraitExpression:
        return clang_type_trait(e, m);
    case SyntaxKind::GnuOffsetofExpression:
        return gnu_offsetof(e, m);
    case SyntaxKind::GnuLabelAddress:
        return gnu_label_address(e, m);
    case SyntaxKind::GnuVaArgExpression:
        return gnu_va_arg(e, m);
    case SyntaxKind::GnuCompoundLiteral:
        return gnu_compound_literal(e, m);
    case SyntaxKind::ClangBitCastExpression:
        return clang_bit_cast(e, m);
    case SyntaxKind::ClangConvertvectorExpression:
        return clang_convertvector(e, m);
    case SyntaxKind::ClangPackIndexExpression:
        return pack_index_expression(e, m);
    case SyntaxKind::ClangSourceLocationExpression:
        return clang_source_location(e, m);
    case SyntaxKind::OperatorFunctionId: {
        DeclaratorMeaning function_name;
        VTRY(r, operator_function_id(e.operator_function_id(), function_name));
        /* [class.copy.assign]/2: an unqualified operator= that finds a
           class's member names its implicit copy and move assignment
           operators too, as C::operator= does */
        if (tokens.identifier(function_name.id) ==
            operator_name(PreprocessingOpOrPunc::Equal)) {
            LookupResult found = lookup_unqualified(
                tokens.identifier(function_name.id), LookupFilter::Any);
            EntityIndex in = {};
            if (found.entity)
                in = entity_table[found.entity].enclosing;
            if (in && entity_table[in].kind == Entity::Kind::ClassType) {
                VTRY(declared, named_assignment_operators(in, e));
            }
        }
        return id_expression(function_name.id, m);
    }
    case SyntaxKind::ConversionFunctionId:
        return implicit_conversion_function(e, m);
    default:
        return not_supported_because(
            e, syntax_kind_subclause(e.kind()),
            "an expression of an unhandled syntactic kind");
    }
}

/*
 * [class.mfct.non-static]/2: an unqualified conversion-function-id naming a
 * member of the class of a non-static member function's object (operator
 * bool() in the class's own member function) is (*this).operator T, the
 * conversion function to T found as in a class member access
 * ([class.conv.fct]/1, [class.member.lookup]).
 */
AnalysisResult
SemanticAnalysis::implicit_conversion_function(SyntaxElement e,
                                               ExpressionMeaning &m)
{
    if (!has_this_object())
        return not_supported_because(
            e, "class.conv.fct",
            "a conversion function named with no object of its class");
    QualifiedType target;
    VTRY(r, conversion_type(e, target));
    VTRY(t, this_object(e.first_token(), m));
    if (type_table[m.type.unqualified()].kind != Type::Kind::ClassType)
        return not_supported_because(
            e, "class.conv.fct",
            "a conversion function named on an object of no class type");
    bool ambiguous = false, unknown = false;
    EntityIndex f =
        conversion_function_for(m, target, true, ambiguous, unknown);
    /* [class.conv.fct]/1, [basic.lookup]: the name operator T finds the
       conversion functions to T alone; with none to T and no template
       among the class's, it names nothing ("use of undeclared 'operator
       float'", whatever converts to T) */
    EntityIndex c = type_table[m.type.unqualified()].entity;
    OwnedArray<EntityIndex> functions, templates;
    if (!unknown && entity_table[c].kind == Entity::Kind::ClassType &&
        entity_table[c].details().size &&
        visible_conversion_functions(c, functions, templates) &&
        templates.empty()) {
        size_t named = 0;
        EntityIndex exact;
        for (EntityIndex g : functions)
            if (type_table[entity_table[g].type.unqualified()].operand ==
                target) {
                named++;
                exact = g;
            }
        /* (the one it names, whatever else converts better) */
        if (named == 1) {
            f = exact;
            ambiguous = false;
        }
        if (!named && !ambiguous)
            return ill_formed(e,
                              "a conversion-function-id names a conversion "
                              "function to its type, and the class has none",
                              "class.conv.fct");
    }
    if (unknown || ambiguous || !f ||
        type_table[entity_table[f].type.unqualified()].operand != target)
        return not_supported_because(e, "class.conv.fct",
                                     "a conversion function name with no "
                                     "single exactly matching function");
    VTRY_SET(r, need_specialization_definition(e, f));
    return member_access(e.first_token(), f, m);
}

} // namespace cplusplus
