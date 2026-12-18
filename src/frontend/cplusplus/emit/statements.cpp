/* statements.cpp: statements: blocks, declarations, selection, iteration, jumps (emit-internal.h) */
#include <array>
#include "emit-internal.h"

namespace cplusplus::emission
{

/* ---- statements ----------------------------------------------------- */

/* [stmt.dcl]/4: control never passes through this declaration, so a
   dynamically initialized static is defined with no guard and no
   initialization ([impl.clang] as clang's -O0) */
bool CEmitter::unreached_static(const SemanticNode &n)
{
    const Entity &x = analysis.entity_table[n.entity_a()];
    if (x.automatic ||
        !n.as<SemanticNode::Kind::DeclarationStatement>().initializer() ||
        constants.static_initialized(
            n.entity_a(),
            n.as<SemanticNode::Kind::DeclarationStatement>().initializer()))
        return false;
    uint32_t s = symbol(analysis.declared_of(n.entity_a()), n.at);
    if (s) {
        cc::ast_builder_symbol_flags_add(c, s, cc::AstSymbolFlagDefined);
        cc::ast_builder_symbol_keep(c, s);
    }
    return true;
}

uint32_t CEmitter::label(uint32_t identifier)
{
    for (const LabelRecord &l : labels)
        if (l.identifier == identifier)
            return l.label;
    size_t length = 0;
    const char *s = tokens.files.identifiers.spelling(identifier - 1, &length);
    LabelRecord made;
    made.identifier = identifier;
    made.label = cc::ast_builder_label(c, s, length);
    labels.append(made);
    return made.label;
}

/*
 * [ext:gnu_asm_statements] asm (...) as C's AST_NODE_ASM: the template,
 * the constraints and the clobbers as the strings they spell, an output
 * as the lvalue it designates, an input read (a variable usable in a
 * constant expression as its value, as `read` gives it).  The temporaries
 * of the operands are the statement's own, destroyed after it.  What the
 * C front end's asm record has no room for is refused: an
 * operand that is not a scalar (a class or union object, which C's code
 * generator cannot put in a register).
 */
uint32_t CEmitter::asm_statement(const SemanticNode &n)
{
    auto gnu_asm_statement_node = n.as<SemanticNode::Kind::GnuAsmStatement>();
    /* the labels of asm goto, which destroys nothing on its way out
       (clang: "cannot jump from this asm goto statement to one of its
       possible targets") */
    OwnedArray<uint32_t> targets;
    auto label_count = gnu_asm_statement_node.flags() >> 8;
    while (targets.size() < label_count) {
        uint32_t identifier = analysis.semantics.items(
            gnu_asm_statement_node.labels_first())[targets.size()];
        targets.append(label(identifier));
    }
    NodeList items =
        analysis.semantics.nodes(gnu_asm_statement_node.operands_first());
    CheckedSpan<const uint32_t> clobbers =
        analysis.semantics.items(gnu_asm_statement_node.clobbers_first());
    /* the strings, in one buffer: the template, then each operand's name
       and constraint, then the clobbers */
    OwnedBuffer pool;
    OwnedArray<size_t> ends; /* where each string ends, from 0 */
    ends.append(0);
    auto written = [&](TokenIndex t, bool characters) {
        if (characters)
            gnu_asm_string_value(tokens, t, pool);
        else if (t)
            tokens.spelling(t, pool.get());
        ends.append(pool.size());
    };
    written(n.at, true);
    for (uint32_t i = 0; i < gnu_asm_statement_node.operands_count(); i++) {
        const SemanticNode &o = node(items[i]);
        written(static_cast<TokenIndex>(
                    o.as<SemanticNode::Kind::GnuAsmOperand>().symbolic_name()),
                false);
        written(o.at, true);
        const struct Type &t = record(o.type);
        /* ([ext:gnu_asm_statements] a class or vector operand, as C's: in a register
           when its size is one, memory otherwise, the code generator's
           rules; hwy::float16_t in PreventElision's "+r") */
        if (t.kind != Type::Kind::Fundamental &&
            t.kind != Type::Kind::Pointer &&
            t.kind != Type::Kind::Enumeration &&
            t.kind != Type::Kind::ClassType && !is_vector_kind(t.kind))
            return fail("an asm operand that is not of a scalar, class or "
                        "vector type",
                        o.at);
    }
    for (uint32_t i = 0; i < gnu_asm_statement_node.clobbers_count(); i++) {
        size_t from = pool.size();
        written(TokenIndex{clobbers[i]}, true);
        /* ([ext:gnu_asm_statements] "unwind": the asm may throw, which needs
           an unwind edge the code generator does not give an asm) */
        size_t length = pool.size() - from;
        if (cc::ast_builder_exceptions_enabled(c) && length >= 6 &&
            !memcmp(pool.data() + from, "unwind", 6) &&
            (length == 6 || !pool.data()[from + 6]))
            return fail("an asm that may unwind", n.at);
    }
    auto text = [&](size_t index) {
        cc::AstBuilderAsmText t;
        t.text = pool.data() + ends[index];
        t.length = ends[index + 1] - ends[index];
        return t;
    };
    OwnedArray<cc::AstBuilderAsmOperand> operands;
    for (uint32_t i = 0; i < gnu_asm_statement_node.operands_count(); i++) {
        const SemanticNode &o = node(items[i]);
        cc::AstBuilderAsmOperand made;
        if (o.as<SemanticNode::Kind::GnuAsmOperand>().symbolic_name())
            made.name = text(1 + 2 * i);
        made.constraint = text(2 + 2 * i);
        /* (a stand-in of the operand's type: the code generator names a
           register by its size) */
        cc::AstQualifiedType t = type(o.type, o.at);
        made.type = t;
        operands.append(made);
    }
    OwnedArray<cc::AstBuilderAsmText> clobber_text;
    for (uint32_t i = 0; i < gnu_asm_statement_node.clobbers_count(); i++)
        clobber_text.append(
            text(1 + 2 * gnu_asm_statement_node.operands_count() + i));
    uint32_t made = cc::ast_builder_asm(
        c, text(0), gnu_asm_statement_node.flags() & 1,
        gnu_asm_statement_node.flags() & 2, gnu_asm_statement_node.flags() & 8,
        operands.data(), gnu_asm_statement_node.outputs(),
        gnu_asm_statement_node.operands_count(), clobber_text.data(),
        gnu_asm_statement_node.clobbers_count(), targets.data(), label_count);
    asm_records.append(
        {.node = n, .index = cc::ast_builder_ast(c)->nodes[made].a});
    return made;
}

} // namespace cplusplus::emission
