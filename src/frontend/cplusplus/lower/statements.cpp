/* statements.cpp: statements: blocks, declarations, selection, iteration, jumps (lower-internal.h) */
#include <array>
#include "lower-internal.h"

namespace cplusplus::lowering
{

/* ---- statements ----------------------------------------------------- */

uint32_t CLowering::block(const uint32_t *items, uint32_t count)
{
    return cc::ast_builder_node(c, cc::AstNodeBlock, void_type, 0,
                                cc::ast_builder_list(c, items, count), count, 0,
                                0);
}

/* [stmt.dcl]/4: control never passes through this declaration, so a
   dynamically initialized static is defined with no guard and no
   initialization ([impl.clang] as clang's -O0) */
bool CLowering::unreached_static(const SemanticNode &n)
{
    const Entity &x = analysis.entity_table[n.entity_a()];
    if (x.automatic ||
        !n.as<SemanticNode::Kind::DeclarationStatement>().initializer() ||
        constants.constant_initializer(
            n.as<SemanticNode::Kind::DeclarationStatement>().initializer()))
        return false;
    uint32_t s = symbol(n.entity_a(), n.at);
    if (s) {
        cc::ast_builder_symbol_flags_add(c, s, cc::AstSymbolFlagDefined);
        cc::ast_builder_symbol_keep(c, s);
    }
    return true;
}

/* whether evaluating n reads or does something only the running program
   has: a call, a constructor, an assignment, a variable's value.  An
   initializer without any that analysis could not fold (clang folds an
   out-of-range shift, say) is not lowered as dynamic initialization */
bool CLowering::needs_run_time(SemanticIndex n) const
{
    if (!n)
        return false;
    const SemanticNode &x = node(n);
    switch (x.kind) {
    case SemanticNode::Kind::Call:
    case SemanticNode::Kind::Construct:
    case SemanticNode::Kind::Assignment:
    case SemanticNode::Kind::Increment:
        return true;
    case SemanticNode::Kind::BindReference:
        /* [class.temporary]/6: a temporary of static storage, made and
           its destructor registered when the program starts */
        if (!is_glvalue(
                node(x.as<SemanticNode::Kind::BindReference>().operand())))
            return true;
        /* [basic.start.dynamic]: a reference variable whose object is not
           known statically (it is bound by a call) is read when the
           initialization runs */
        if (node(x.as<SemanticNode::Kind::BindReference>().operand()).kind ==
                SemanticNode::Kind::Entity &&
            is_reference(
                analysis
                    .entity_table[node(x.as<SemanticNode::Kind::BindReference>()
                                           .operand())
                                      .entity_a()]
                    .type) &&
            !constants.static_lvalue(
                x.as<SemanticNode::Kind::BindReference>().operand()))
            return true;
        break;
    case SemanticNode::Kind::Conversion:
        if (x.conversion() == ConversionKind::LvalueToRvalue &&
            !constants.constant_initializer(n))
            return true;
        break;
    default:
        break;
    }
    if (x.kind == SemanticNode::Kind::Address ||
        x.kind == SemanticNode::Kind::BindReference) {
        /* [basic.stc.thread]: a thread's object (or a member of it) has its
           address at run time */
        SemanticIndex object = x.children()[0];
        while (node(object).kind == SemanticNode::Kind::Member)
            object = node(object).as<SemanticNode::Kind::Member>().object();
        if (node(object).kind == SemanticNode::Kind::Entity &&
            analysis.entity_table[node(object).entity_a()].c11_thread_local)
            return true;
    }
    if (x.kind == SemanticNode::Kind::Entity ||
        x.kind == SemanticNode::Kind::Member ||
        x.kind == SemanticNode::Kind::MemberPointer)
        return false;
    if (needs_run_time(x.children()[0]) || needs_run_time(x.children()[1]) ||
        needs_run_time(x.children()[2]) || needs_run_time(x.children()[3]))
        return true;
    NodeList items = analysis.semantics.nodes(x.list_first());
    for (uint32_t i = 0; i < x.list_count(); i++)
        if (needs_run_time(items[i]))
            return true;
    return false;
}

uint32_t CLowering::label(uint32_t identifier)
{
    for (const LabelRecord &l : labels)
        if (l.identifier == identifier)
            return l.label;
    size_t length = 0;
    const char *s = tokens.pp.identifier_spelling(identifier - 1, &length);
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
uint32_t CLowering::asm_statement(const SemanticNode &n)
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
        made.expr = c_variable(c, c_local(c, t), t);
        if (!made.expr)
            return 0;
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

} // namespace cplusplus::lowering
