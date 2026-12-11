/*
 * asm-statement.cpp: [ext:gnu_asm_statements] (GCC manual 6.47, Using
 * Assembly Language with C): "The asm keyword allows you to embed
 * assembler instructions within C code."  Basic asm has a template alone,
 * extended asm gives the operands the template names:
 *
 *     statement:
 *         gnu-asm-statement
 *
 *     gnu-asm-statement:
 *         asm gnu-asm-qualifier-seq_opt ( string-literal ) ;
 *         asm gnu-asm-qualifier-seq_opt ( string-literal : gnu-asm-operand-list_opt ) ;
 *         asm gnu-asm-qualifier-seq_opt ( string-literal : gnu-asm-operand-list_opt : gnu-asm-operand-list_opt ) ;
 *         asm gnu-asm-qualifier-seq_opt ( string-literal : gnu-asm-operand-list_opt : gnu-asm-operand-list_opt : gnu-asm-clobber-list_opt ) ;
 *         asm gnu-asm-qualifier-seq_opt ( string-literal : gnu-asm-operand-list_opt : gnu-asm-operand-list_opt : gnu-asm-clobber-list_opt : gnu-asm-label-list_opt ) ;
 *
 *     gnu-asm-qualifier-seq:
 *         gnu-asm-qualifier-seq_opt gnu-asm-qualifier
 *
 *     gnu-asm-qualifier:
 *         volatile
 *         inline
 *         goto
 *
 *     gnu-asm-operand-list:
 *         gnu-asm-operand
 *         gnu-asm-operand-list , gnu-asm-operand
 *
 *     gnu-asm-operand:
 *         string-literal ( expression )
 *         [ identifier ] string-literal ( expression )
 *
 *     gnu-asm-clobber-list:
 *         string-literal
 *         gnu-asm-clobber-list , string-literal
 *
 *     gnu-asm-label-list:
 *         identifier
 *         gnu-asm-label-list , identifier
 *
 * The tree is flat: the tokens of the statement, with a gnu-asm-operand
 * node for each operand; the sections are told apart by their ':' tokens
 * ("::" is two, an empty section between them).  The string literals are
 * ordinary ones: clang rejects a wide or unicode one ("cannot use wide
 * string literal in 'asm'").  A qualifier given twice is GCC's "duplicate
 * asm qualifier".  The label section is asm goto's, and asm goto has one
 * with a label in it (clang: "expected ':'", "expected identifier").
 */
#include "../../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"

namespace cplusplus
{

/* the characters of the ordinary string-literal at t, escape sequences
   decoded (as code generation reads a template, a constraint, a clobber) */
void gnu_asm_string_value(TokenStream &tokens, TokenIndex t, OwnedBuffer &out)
{
    const uint32_t *units = tokens.files.phase7().string_code_units();
    const LiteralValue &v = tokens.files.value_of(tokens[t]);
    for (uint32_t i = 0; i < v.string_length; i++) {
        char c = static_cast<char>(units[v.string_offset + i]);
        common::buffer_append(out.get(), &c, 1);
    }
}

/*
 * [dcl.asm] asm ( string-literal ) ; at namespace scope: its meaning is
 * implementation-defined; GNU's is that the characters are assembled with
 * the translation unit.
 */
AnalysisResult SemanticAnalysis::asm_declaration(AsmDeclaration n)
{
    file_asms.append(n.string_literal().token());
    return AnalysisResult::WellFormed;
}

/*
 * [ext:gnu_asm_statements] one operand: an output is a modifiable lvalue
 * whose constraint begins with = or +; an input is a prvalue (an array or
 * function decays), or an lvalue left as it is, for the code generator to
 * read or to give in memory; its constraint begins with neither.  Which
 * constraints a target has, and whether the operand's type suits one, is
 * the code generator's to say.
 */
Built SemanticAnalysis::gnu_asm_operand(GnuAsmOperand n, bool output)
{
    SemanticIndex built;
    uint32_t i = 0;
    TokenIndex name = 0;
    if (first_element(n.elements(i)).is(PreprocessingOpOrPunc::LeftBracket)) {
        name = first_element(n.elements(i + 1)).token();
        i += 3;
    }
    TokenIndex constraint = first_element(n.elements(i)).token();
    OwnedBuffer written;
    gnu_asm_string_value(tokens, constraint, written);
    bool modifier = written.size() &&
                    (written.data()[0] == '=' || written.data()[0] == '+');
    if (output && !modifier)
        return {ill_formed(n, "an asm output constraint begins with '=' or '+'",
                           "ext.gnu"),
                built};
    if (!output && modifier)
        return {ill_formed(n,
                           "an asm input constraint begins with neither '=' "
                           "nor '+'",
                           "ext.gnu"),
                built};
    ExpressionMeaning m;
    VTRY(r, expression(first_element(n.elements(i + 2)), m));
    if (!m.node || m.overload_name)
        return {
            not_supported_because(
                n, "ext.gnu",
                "an asm operand that has no value or names an overload set"),
            built};
    if (depends_on_template_parameter(m.type))
        return {not_supported_because(n, "temp.dep.constexpr",
                                      "an asm operand of dependent type"),
                built};
    if (output) {
        /* [basic.lval]/10: an lvalue is modifiable unless its type is
           const-qualified or is a function type; clang: "invalid lvalue in
           asm output" */
        if (m.category != ValueCategory::Lvalue || m.type.cv().has(cv_const) ||
            type_table[m.type.unqualified()].kind == Type::Kind::Function)
            return {ill_formed(n, "an asm output shall be a modifiable lvalue",
                               "ext.gnu"),
                    built};
        /* the write back into a bit-field is not generated */
        if (m.bit_field_width)
            return {not_supported_because(
                        n, "ext.gnu", "a bit-field as an asm output operand"),
                    built};
    } else {
        Type::Kind k = type_table[m.type.unqualified()].kind;
        if (k == Type::Kind::Array || k == Type::Kind::Function)
            VTRY_SET(r, operand_value(n, m));
    }
    ExpressionMeaning operand = m;
    operand.value = output;
    built = make<node::GnuAsmOperand>(
        operand, constraint,
        {.expression = m.node, .symbolic_name = name.index()});
    return {AnalysisResult::WellFormed, built};
}

/*
 * [ext:gnu_asm_statements]: a statement, which names its operands to the
 * code generator.  Two symbolic names of one statement are one error (clang:
 * "duplicate symbolic operand name").  asm goto's labels are recorded as
 * their identifiers' numbers, as a goto_statement's.
 */
Built SemanticAnalysis::gnu_asm_statement(GnuAsmStatement n)
{
    SemanticIndex built;
    uint64_t flags = 0;
    uint32_t i = 1;
    for (SyntaxElement qualifier : n.elements(1)) {
        if (qualifier.is(PreprocessingOpOrPunc::LeftParenthesis))
            break;
        i++;
        switch (qualifier.keyword()) {
        case StandardKeyword::Volatile:
            flags |= 1;
            break;
        case StandardKeyword::Inline:
            flags |= 2;
            break;
        default:
            flags |= 4;
            break;
        }
    }
    if (i + 1 >= n.size())
        return {not_supported_because(
                    n, "ext.gnu",
                    "an asm statement that ends before its template string"),
                built};
    TokenIndex tmpl = first_element(n.elements(i + 1)).token();
    OwnedArray<SemanticIndex> operands;
    OwnedArray<uint32_t> clobbers, labels;
    uint32_t outputs = 0;
    unsigned section = 0;
    AnalysisResult result = AnalysisResult::WellFormed;
    for (SyntaxElement c : n.elements(i + 2)) {
        if (c.is(PreprocessingOpOrPunc::Colon)) {
            section += 1;
        } else if (c.is(PreprocessingOpOrPunc::ColonColon)) {
            section += 2;
        } else if (c.is_node()) {
            SemanticIndex operand = {};
            AnalysisResult r =
                gnu_asm_operand(GnuAsmOperand(c), section == 1).into(operand);
            if (r != AnalysisResult::WellFormed) {
                /* the operands after it are analysed: their errors too */
                if (result == AnalysisResult::WellFormed ||
                    r == AnalysisResult::IllFormed)
                    result = r;
                continue;
            }
            operands.append(operand);
            if (section == 1)
                outputs++;
        } else if (section == 3 && c.is_token() &&
                   !c.is(PreprocessingOpOrPunc::Comma) &&
                   !c.is(PreprocessingOpOrPunc::RightParenthesis) &&
                   !c.is(PreprocessingOpOrPunc::Semicolon)) {
            /* (the statement's ';' is no clobber: it was one, empty) */
            clobbers.append(c.token().index());
        } else if (section == 4 && c.is_identifier()) {
            labels.append(tokens.identifier(c.token()));
            /* [stmt.dcl]/3: each label is a jump's target, checked with the
               gotos' at the function's end */
            GotoRecord g;
            g.name = tokens.identifier(c.token());
            g.point.scope = current_scope;
            g.point.at = c.token();
            g.point.region = function_state.jump_region;
            g.node = n;
            function_state.gotos.append(g);
        }
    }
    if (result != AnalysisResult::WellFormed)
        return {result, built};
    if (labels.size())
        flags |= 4;
    if (section)
        flags |= 8;
    /* symbolic names are unique among the operands */
    for (size_t a = 0; a < operands.size(); a++) {
        TokenIndex name{
            semantics[operands[a]].as<node::GnuAsmOperand>().symbolic_name()};
        for (size_t b = 0; name && b < a; b++) {
            TokenIndex other{semantics[operands[b]]
                                 .as<node::GnuAsmOperand>()
                                 .symbolic_name()};
            if (other && tokens.identifier(other) == tokens.identifier(name))
                return {
                    ill_formed(n, "duplicate symbolic operand name", "ext.gnu"),
                    built};
        }
    }
    /* (the node counts them in 16 bits) */
    if (outputs > UINT16_MAX || clobbers.size() > UINT16_MAX)
        return {
            not_supported_because(
                n, "ext.gnu",
                "an asm statement with more than 65535 outputs or clobbers"),
            built};
    built = make<node::GnuAsmStatement>(tmpl, {.operands = operands});
    built = semantics.with(built, [&](SemanticNode &made) {
        auto edited = made.edit<node::GnuAsmStatement>();
        edited.set_flags(static_cast<uint32_t>(
            flags | static_cast<uint64_t>(labels.size()) << 8));
        edited.set_outputs(outputs);
        if (clobbers.size()) {
            edited.set_clobbers_first(
                semantics.list({clobbers.data(), clobbers.size()}));
            edited.set_clobbers_count(clobbers.size());
        }
        if (labels.size())
            edited.set_labels_first(
                semantics.list({labels.data(), labels.size()}));
    });
    return {AnalysisResult::WellFormed, built};
}

} // namespace cplusplus
