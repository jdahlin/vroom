/*
 * labeled-statement.cpp: [stmt.label] Labeled statement.
 *
 *     labeled-statement:
 *         attribute-specifier-seq_opt identifier : statement
 *         attribute-specifier-seq_opt case constant-expression : statement
 *         attribute-specifier-seq_opt default : statement
 *
 * [stmt.label]/1: "The optional attribute-specifier-seq appertains to the
 * label."  P2324R2 (C++23) lets a label end a compound-statement; before
 * it that is [ext.clang] clang's extension, P9's.
 */
#include "frontend/cplusplus/sema.h"
#include "../../parser/statement/ambiguity-resolution.h"

namespace cplusplus
{

/* the identifier labels of a function body, before its statements are
   analysed: a goto can name a label that follows it ([stmt.label]/1); a
   lambda's or a local class's body is another function's */
void SemanticAnalysis::collect_labels(SyntaxElement s)
{
    if (s.is_token())
        return;
    if (s.is(SyntaxKind::LambdaExpression, SyntaxKind::ClassSpecifier))
        return;
    /* [ext:gnu_local_labels] __label__ a, b; names labels of the block it
       is in; a use of the name in that block (a nested block's own
       declaration hides it) is that label, apart from a label of the same
       name elsewhere in the function */
    if (s.is(SyntaxKind::CompoundStatement)) {
        TokenIndex outer_begin = block_begin, outer_end = block_end;
        uint32_t outer_next = block_next;
        block_begin = s.first_token();
        block_end = s.end_token();
        block_next = s.first_token().index() + 1;
        for (auto child : s.elements())
            collect_labels(child);
        block_begin = outer_begin;
        block_end = outer_end;
        block_next = outer_next;
        return;
    }
    if (s.is(SyntaxKind::GnuLocalLabelDeclaration)) {
        /* GCC: the declarations come first in their block */
        bool leading = s.first_token().index() == block_next;
        block_next = s.end_token().index();
        for (auto part : s.elements())
            if (part.is_token() && part.is_identifier()) {
                LocalLabel d;
                d.name = tokens.identifier(part.token());
                d.begin = block_begin;
                d.end = block_end;
                d.at = s.first_token().index();
                d.misplaced = !leading;
                for (const LocalLabel &earlier : function_state.local_labels)
                    if (earlier.name == d.name && earlier.begin == d.begin)
                        d.duplicate = true;
                OwnedBuffer spelled;
                tokens.spelling(part.token(), spelled.get());
                std::array<char, 320> joined = {};
                int length = snprintf(
                    joined.data(), joined.size(), "%.*s.%u",
                    static_cast<int>(std::min<size_t>(spelled.size(), 300)),
                    spelled.data(),
                    static_cast<unsigned>(function_state.local_labels.size()));
                /* (an identifier is its table index plus one) */
                d.renamed = tokens.files.identifiers.intern(
                                joined.data(), static_cast<size_t>(length)) +
                            1;
                function_state.local_labels.append(d);
            }
        return;
    }
    if (s.is(SyntaxKind::LabeledStatement) && s.size() &&
        first_element(s.elements()).is_token() &&
        first_element(s.elements()).is_identifier()) {
        LabelRecord l;
        l.name = label_name(first_element(s.elements()).token());
        l.point.at = first_element(s.elements()).token();
        function_state.labels.append(l);
    }
    for (auto child : s.elements())
        collect_labels(child);
}

/* the label a name at a token is: the innermost block's __label__
   declaration of it around the token, else the name itself */
uint32_t SemanticAnalysis::label_name(TokenIndex at)
{
    uint32_t name = tokens.identifier(at);
    uint32_t found = name;
    TokenIndex smallest_begin = {};
    bool any = false;
    for (const LocalLabel &d : function_state.local_labels)
        if (d.name == name && d.begin <= at && at < d.end &&
            (!any || smallest_begin < d.begin)) {
            found = d.renamed;
            smallest_begin = d.begin;
            any = true;
        }
    return found;
}

/* [ext:gnu_local_labels] the declaration itself: the block's labels were
   collected before its statements; no code */
AnalysisResult
SemanticAnalysis::gnu_local_label_declaration(GnuLocalLabelDeclaration n,
                                              SemanticIndex &built)
{
    if (!function_state.active)
        return not_supported_because(n, "ext.gnu",
                                     "a local label outside a function body");
    /* (GCC and clang: declared first in the block, once, and defined) */
    for (const LocalLabel &d : function_state.local_labels) {
        if (d.at != n.first_token().index())
            continue;
        if (d.misplaced)
            return ill_formed(n,
                              "a local label is declared before the block's "
                              "other statements",
                              "ext.gnu");
        if (d.duplicate)
            return ill_formed(n, "a local label is declared once in a block",
                              "ext.gnu");
        bool defined = false;
        for (const LabelRecord &l : function_state.labels)
            if (l.name == d.renamed)
                defined = true;
        if (!defined)
            return ill_formed(n, "a local label is defined in its block",
                              "ext.gnu");
    }
    built = statement_node(SemanticNode::Kind::NullStatement, n.first_token());
    return AnalysisResult::WellFormed;
}

/*
 * [stmt.label]/1:
 *
 *     labeled-statement:
 *         attribute-specifier-seq_opt identifier : statement
 *         attribute-specifier-seq_opt case constant-expression : statement
 *         attribute-specifier-seq_opt default : statement
 */
AnalysisResult SemanticAnalysis::labeled_statement(LabeledStatement n,
                                                   SemanticIndex &built)
{
    /* [stmt.label]/1: the optional attribute-specifier-seq appertains to
       the label; [dcl.attr.grammar]/6, [dcl.attr.likelihood]/1: ones that
       change nothing vcc generates, and those clang does not know, are
       passed over [impl.clang] */
    uint32_t lead = 0;
    for (SyntaxElement part : n.elements()) {
        if (part.is_token())
            break;
        if (!part.is(SyntaxKind::AttributeSpecifier,
                     SyntaxKind::AttributeSpecifierSeq) ||
            !attributes_without_effect(part))
            return not_supported_because(
                n, "dcl.attr", "attributes of a label that change something");
        lead++;
    }
    if (lead >= n.size())
        return not_supported_because(n, "stmt.label",
                                     "a label with no statement parts");
    SyntaxTail m(n, lead);
    TokenIndex first = m[0].token();
    const Token &t = tokens[first];
    SyntaxElement last = last_element(n.elements());
    if (t.kind == TokenKind::Identifier) {
        if (m.size() != 3)
            return not_supported_because(
                n, "stmt.label", "an identifier label of unexpected shape");
        for (LabelRecord &l : function_state.labels)
            if (l.point.at == first) {
                l.point.scope = current_scope;
                l.point.region = function_state.jump_region;
                l.analysed = true;
            }
        SemanticIndex labelled = {};
        AnalysisResult r = statement(last, labelled);
        const NodeOperands label = {.value = label_name(first)};
        built = statement_node(SemanticNode::Kind::IdentifierLabel, first,
                               labelled, 0, 0, 0, &label);
        return r;
    }
    StandardKeyword k = syntax_parser.keyword_of(t);
    if (k != StandardKeyword::Case && k != StandardKeyword::Default)
        return not_supported_because(
            n, "stmt.label", "a label that is no identifier, case or default");
    JumpPoint here;
    here.scope = current_scope;
    here.at = first;
    AnalysisResult result = AnalysisResult::WellFormed;
    /* [stmt.label]/2: "Case labels and default labels shall occur only in
       switch statements." */
    if (function_state.switches.empty()) {
        result = ill_formed(n,
                            "case labels and default labels shall occur only "
                            "in switch statements",
                            "stmt.label");
        SemanticIndex ignored = {};
        return worse(result, statement(last, ignored));
    }
    size_t innermost = function_state.switches.size() - 1;
    SemanticNode::Kind kind = SemanticNode::Kind::DefaultLabel;
    uint64_t lo = 0, hi = 0;
    bool is_range = false;
    if (k == StandardKeyword::Default) {
        if (m.size() != 3)
            return not_supported_because(n, "stmt.label",
                                         "a default label of unexpected shape");
        /* [stmt.switch]/3: "There shall be at most one label of the form
           default : within a switch statement." */
        if (function_state.switches[innermost].has_default)
            result = ill_formed(n,
                                "there shall be at most one label of the form "
                                "default : within a switch statement",
                                "stmt.switch");
        function_state.switches[innermost].has_default = true;
    } else {
        /* case constant-expression : statement, or GNU case lo ... hi :
           statement */
        SyntaxElement high;
        if (m.size() == 6 && m[2].is(PreprocessingOpOrPunc::Ellipsis)) {
            high = m[3];
            is_range = true;
        } else if (m.size() != 4) {
            return not_supported_because(n, "stmt.switch",
                                         "a case label of unexpected shape");
        }
        result = case_label(n, m[1], high, innermost, lo, hi);
        kind = SemanticNode::Kind::CaseLabel;
    }
    if (result != AnalysisResult::IllFormed &&
        jump_bypasses(function_state.switches[innermost].point, here))
        result = ill_formed(n,
                            "it is possible to transfer into a block, but not "
                            "in a way that bypasses declarations with "
                            "initialization",
                            "stmt.dcl");
    SemanticIndex labelled = {};
    result = worse(result, statement(last, labelled));
    SemanticIndex hi_node = {};
    if (is_range && result == AnalysisResult::WellFormed) {
        ExpressionMeaning hi_m = integer_constant(
            function_state.switches[innermost].type, hi, first);
        hi_node = hi_m.node;
    }
    const NodeOperands low = {.value = lo};
    built = statement_node(kind, first, labelled, hi_node, 0, 0, &low);
    return result;
}

/*
 * [stmt.switch]/2: "case constant-expression : where the
 * constant-expression shall be a converted constant expression of the
 * adjusted type of the switch condition."
 */
AnalysisResult SemanticAnalysis::case_value(SyntaxRef n, SyntaxElement value,
                                            size_t innermost, uint64_t &out)
{
    ExpressionMeaning m;
    VTRY(r, expression(value, m));
    FundamentalType adjusted = function_state.switches[innermost].type;
    if (adjusted == FundamentalType::None)
        return not_supported_because(
            n, "stmt.switch", "a case in a switch with no condition type");
    const char *rule = "the constant-expression shall be a converted "
                       "constant expression of the adjusted type of the "
                       "switch condition";
    if (type_table[m.type.unqualified()].kind == Type::Kind::ClassType) {
        /* [expr.const]/10: the conversion sequence may be user-defined, a
           conversion function to the condition's type */
        QualifiedType to = function_state.switches[innermost].enumeration;
        if (!to.unqualified())
            to = QualifiedType::make(type_table.fundamental(adjusted), cv_none);
        VTRY_VALUE(converted, conversion_function_call(n, m, to, false));
        if (!converted)
            return ill_formed(n, rule, "stmt.switch");
    }
    VTRY_SET(r, operand_value(n, m));
    /* (a scoped enumeration's switch is on its underlying type: the
       condition's) */
    if (!promote_enumeration(m))
        enumeration_as_underlying(m);
    if (!is_integral(m.type)) {
        if (fundamental_of(m.type) == FundamentalType::None &&
            !is_pointer(m.type))
            return not_supported_because(n, "stmt.switch",
                                         "a case value of non-integral type");
        return ill_formed(n, rule, "stmt.switch");
    }
    bool constant = false;
    VTRY_SET(r, integral_constant_expression(n, m, constant));
    if (!constant)
        return ill_formed(n, rule, "stmt.switch");
    VTRY_SET(r, converted_constant_expression(n, m, adjusted, constant));
    if (!constant)
        return not_supported_because(
            n, "expr.const", "a case value not converted as a constant");
    out = m.value;
    return AnalysisResult::WellFormed;
}

/*
 * [stmt.switch]/2: "No two of the case constants in the same switch shall
 * have the same value after conversion."  For a GNU case range lo ... hi,
 * neither endpoint may overlap an earlier case value or range.
 */
AnalysisResult SemanticAnalysis::case_label(SyntaxRef n, SyntaxElement low,
                                            SyntaxElement high,
                                            size_t innermost, uint64_t &lo,
                                            uint64_t &hi)
{
    VTRY(r, case_value(n, low, innermost, lo));
    hi = lo;
    if (high)
        VTRY_SET(r, case_value(n, high, innermost, hi));
    FundamentalType adjusted = function_state.switches[innermost].type;
    bool is_signed =
        fundamental_type_is_signed(tokens.files.behavior, adjusted);
    auto less = [is_signed](uint64_t a, uint64_t b) {
        if (is_signed)
            return static_cast<int64_t>(a) < static_cast<int64_t>(b);
        return a < b;
    };
    if (high && less(hi, lo))
        return AnalysisResult::WellFormed;
    for (size_t i = function_state.switches[innermost].first_value;
         i < function_state.case_values.size(); i++) {
        const auto &prev = function_state.case_values[i];
        if (!less(hi, prev.lo) && !less(prev.hi, lo))
            return ill_formed(n,
                              "no two of the case constants in the same switch "
                              "shall have the same value after conversion",
                              "stmt.switch");
    }
    function_state.case_values.append({.lo = lo, .hi = hi});
    return AnalysisResult::WellFormed;
}

} // namespace cplusplus
