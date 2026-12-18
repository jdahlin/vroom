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

#include <array>

namespace cplusplus
{

/* [ext:gnu_asm_labels] (GCC manual 6.48.5.2, Specifying Registers for
   Local Variables) the register a local register variable names, by the
   names clang takes for the target: a general register's number (x86-64:
   rax 0, rcx 1, rdx 2, rbx 3, rsi 6, rdi 7, r8-r15, their 32-bit names
   too; arm64: x0-x30, w0-w30), gnu_register_other for another register
   of the target, gnu_register_foreign for the other target's general
   register (clang's "unknown register name"), gnu_register_unknown for
   any other name */
VPRIV int gnu_register_variable_number(bool x64, const char *name,
                                       size_t length)
{
    auto is = [&](const char *spelled) {
        return strlen(spelled) == length && !memcmp(spelled, name, length);
    };
    /* the prefix and then a decimal number of at most last, no leading
       zero, and the suffix (or nothing) after it: the number, -1 if not */
    auto numbered = [&](const char *prefix, int last, char suffix) {
        size_t p = strlen(prefix);
        size_t end = length;
        if (suffix && length > p && name[length - 1] == suffix)
            end = length - 1;
        else if (suffix)
            return -1;
        if (length <= p || memcmp(name, prefix, p) || end <= p ||
            (name[p] == '0' && end > p + 1))
            return -1;
        int value = 0;
        for (size_t i = p; i < end; i++) {
            if (name[i] < '0' || name[i] > '9' || value > last)
                return -1;
            value = value * 10 + (name[i] - '0');
        }
        if (value > last)
            return -1;
        return value;
    };
    static constexpr std::array<const char *, 8> wide = {
        "rax", "rcx", "rdx", "rbx", "rsp", "rbp", "rsi", "rdi"};
    static constexpr std::array<const char *, 8> narrow = {
        "eax", "ecx", "edx", "ebx", "esp", "ebp", "esi", "edi"};
    int x86_general = -1;
    for (size_t i = 0; i < wide.size(); i++)
        if (is(wide[i]) || is(narrow[i]))
            x86_general = static_cast<int>(i);
    for (char suffix : {'\0', 'd'}) {
        int r = numbered("r", 15, suffix);
        if (r >= 8)
            x86_general = r;
    }
    int arm_general = numbered("x", 30, '\0');
    if (arm_general < 0)
        arm_general = numbered("w", 30, '\0');
    if (!x64) {
        if (arm_general >= 0)
            return arm_general;
        static constexpr std::array<const char *, 8> others = {
            "sp", "wsp", "fp", "lr", "x31", "w31", "za", "zt0"};
        for (const char *o : others)
            if (is(o))
                return gnu_register_other;
        if (numbered("r", 30, '\0') >= 0 || numbered("v", 31, '\0') >= 0 ||
            numbered("q", 31, '\0') >= 0 || numbered("d", 31, '\0') >= 0 ||
            numbered("h", 31, '\0') >= 0 || numbered("b", 31, '\0') >= 0 ||
            numbered("s", 31, '\0') >= 0 || numbered("z", 31, '\0') >= 0 ||
            numbered("p", 15, '\0') >= 0 || numbered("pn", 15, '\0') >= 0)
            return gnu_register_other;
        if (x86_general >= 0)
            return gnu_register_foreign;
        return gnu_register_unknown;
    }
    if (x86_general >= 0) {
        if (x86_general == 4 || x86_general == 5)
            return gnu_register_other;
        return x86_general;
    }
    static constexpr std::array<const char *, 32> others = {
        "ax",    "bx",   "cx",   "dx",      "si",  "di",  "sp",  "bp",
        "al",    "bl",   "cl",   "dl",      "ah",  "bh",  "ch",  "dh",
        "flags", "fpcr", "fpsr", "dirflag", "st",  "cr0", "cr2", "cr3",
        "cr4",   "cr8",  "dr0",  "dr1",     "dr2", "dr3", "dr6", "dr7"};
    for (const char *o : others)
        if (is(o))
            return gnu_register_other;
    for (char suffix : {'\0', 'b', 'w', 'd'})
        if (numbered("r", 31, suffix) >= 8)
            return gnu_register_other;
    if (numbered("k", 7, '\0') >= 0 || numbered("mm", 7, '\0') >= 0 ||
        numbered("xmm", 31, '\0') >= 0 || numbered("ymm", 31, '\0') >= 0 ||
        numbered("zmm", 31, '\0') >= 0)
        return gnu_register_other;
    if (arm_general >= 0)
        return gnu_register_foreign;
    return gnu_register_unknown;
}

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
AnalysisResult SemanticAnalysis::gnu_asm_operand(GnuAsmOperand n, bool output,
                                                 SemanticIndex &built)
{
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
        return ill_formed(n, "an asm output constraint begins with '=' or '+'",
                          "ext.gnu");
    if (!output && modifier)
        return ill_formed(n,
                          "an asm input constraint begins with neither '=' "
                          "nor '+'",
                          "ext.gnu");
    ExpressionMeaning m;
    VTRY(r, expression(first_element(n.elements(i + 2)), m));
    if (!m.node || m.overload_name)
        return not_supported_because(
            n, "ext.gnu",
            "an asm operand that has no value or names an overload set");
    if (depends_on_template_parameter(m.type))
        return not_supported_because(n, "temp.dep.constexpr",
                                     "an asm operand of dependent type");
    if (output) {
        /* [basic.lval]/10: an lvalue is modifiable unless its type is
           const-qualified or is a function type; clang: "invalid lvalue in
           asm output" */
        if (m.category != ValueCategory::Lvalue || m.type.cv().has(cv_const) ||
            type_table[m.type.unqualified()].kind == Type::Kind::Function)
            return ill_formed(n, "an asm output shall be a modifiable lvalue",
                              "ext.gnu");
        /* the write back into a bit-field is not generated */
        if (m.bit_field_width)
            return not_supported_because(
                n, "ext.gnu", "a bit-field as an asm output operand");
    } else {
        Type::Kind k = type_table[m.type.unqualified()].kind;
        /* ("Ws", x86's symbol address: the value of a constexpr pointer
           variable, which the code generator folds as a read) */
        bool symbol_address = false;
        bool memory = false;
        for (size_t c = 0; c < written.size(); c++) {
            if (c + 1 < written.size() && written.data()[c] == 'W' &&
                written.data()[c + 1] == 's')
                symbol_address = true;
            if (strchr("mgo", written.data()[c]))
                memory = true;
        }
        /* (a constraint that allows memory keeps the lvalue) */
        symbol_address = symbol_address && !memory;
        if (k == Type::Kind::Array || k == Type::Kind::Function ||
            (symbol_address && k == Type::Kind::Pointer))
            VTRY_SET(r, operand_value(n, m));
    }
    ExpressionMeaning operand = m;
    operand.value = output;
    built = expression_node(SemanticNode::Kind::GnuAsmOperand, operand,
                            constraint, m.node, name.index());
    return AnalysisResult::WellFormed;
}

/*
 * [ext:gnu_asm_statements]: a statement, which names its operands to the
 * code generator.  Two symbolic names of one statement are one error (clang:
 * "duplicate symbolic operand name").  asm goto's labels are recorded as
 * their identifiers' numbers, as a goto_statement's.
 */
AnalysisResult SemanticAnalysis::gnu_asm_statement(GnuAsmStatement n,
                                                   SemanticIndex &built)
{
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
        return not_supported_because(
            n, "ext.gnu",
            "an asm statement that ends before its template string");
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
                gnu_asm_operand(GnuAsmOperand(c), section == 1, operand);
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
            labels.append(label_name(c.token()));
            /* [stmt.dcl]/3: each label is a jump's target, checked with the
               gotos' at the function's end */
            GotoRecord g;
            g.name = label_name(c.token());
            g.point.scope = current_scope;
            g.point.at = c.token();
            g.point.region = function_state.jump_region;
            g.node = n;
            function_state.gotos.append(g);
        }
    }
    if (result != AnalysisResult::WellFormed)
        return result;
    if (!labels.empty())
        flags |= 4;
    if (section)
        flags |= 8;
    /* symbolic names are unique among the operands */
    for (size_t a = 0; a < operands.size(); a++) {
        TokenIndex name{semantics[operands[a]]
                            .as<SemanticNode::Kind::GnuAsmOperand>()
                            .symbolic_name()};
        for (size_t b = 0; name && b < a; b++) {
            TokenIndex other{semantics[operands[b]]
                                 .as<SemanticNode::Kind::GnuAsmOperand>()
                                 .symbolic_name()};
            if (other && tokens.identifier(other) == tokens.identifier(name))
                return ill_formed(n, "duplicate symbolic operand name",
                                  "ext.gnu");
        }
    }
    /* (the node counts them in 16 bits) */
    if (outputs > UINT16_MAX || clobbers.size() > UINT16_MAX)
        return not_supported_because(
            n, "ext.gnu",
            "an asm statement with more than 65535 outputs or clobbers");
    built = statement_node(SemanticNode::Kind::GnuAsmStatement, tmpl);
    semantics.set_list(built, {operands.data(), operands.size()});
    built = semantics.with(built, [&](SemanticNode &made) {
        auto edited = made.edit<SemanticNode::Kind::GnuAsmStatement>();
        edited.set_flags(static_cast<uint32_t>(
            flags | static_cast<uint64_t>(labels.size()) << 8));
        edited.set_outputs(outputs);
        if (!clobbers.empty()) {
            edited.set_clobbers_first(
                semantics.list({clobbers.data(), clobbers.size()}));
            edited.set_clobbers_count(clobbers.size());
        }
        if (!labels.empty())
            edited.set_labels_first(
                semantics.list({labels.data(), labels.size()}));
    });
    return AnalysisResult::WellFormed;
}

} // namespace cplusplus
