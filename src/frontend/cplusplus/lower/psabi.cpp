/* psabi.cpp: where -Wpsabi's sites are written, for the code generator's
   check (lower-internal.h; frontend/c/ast-builder.h) */
#include <array>
#include "lower-internal.h"
#include <ctype.h>

namespace cplusplus::lowering
{

/* the first token from at that is no function or storage specifier and no
   GNU attribute */
TokenIndex CLowering::type_specifier_token(TokenIndex at) const
{
    static const auto specifiers = std::to_array<const char *const>(
        {"inline", "__inline", "__inline__", "static", "extern", "constexpr",
         "consteval", "virtual", "explicit", "friend", "__extension__"});
    for (;;) {
        OwnedBuffer word;
        analysis.token_spelling(at, word.get());
        common::buffer_append(word.get(), "", 1);
        bool skipped = false;
        for (const char *specifier : specifiers)
            skipped |= !strcmp(word.data(), specifier);
        if (skipped) {
            at++;
            continue;
        }
        if (strcmp(word.data(), "__attribute__"))
            return at;
        unsigned depth = 0;
        do {
            OwnedBuffer next;
            analysis.token_spelling(++at, next.get());
            if (next.size() == 1 && next.data()[0] == '(')
                depth++;
            else if (next.size() == 1 && next.data()[0] == ')')
                depth--;
        } while (depth);
        at++;
    }
}

/* the first token in [first, end) that declares parameter e: its name with
   what may follow a parameter's name; first if none */
TokenIndex CLowering::parameter_token(EntityIndex e, TokenIndex first,
                                      TokenIndex end) const
{
    for (TokenIndex t = first; e && t < end; t++) {
        if (tokens.identifier(t) != analysis.entity_table[e].name)
            continue;
        OwnedBuffer next;
        analysis.token_spelling(t + 1, next.get());
        if (next.size() == 1 && strchr(",)=[", next.data()[0]))
            return t;
    }
    return first;
}

/* [impl.clang] clang reports a result where the return type is written and
   a parameter at its name */
void CLowering::psabi_definition(EntityIndex e, uint32_t s,
                                 const SemanticNode &body,
                                 const OwnedArray<uint32_t> &parameters)
{
    const struct Ast *a = cc::ast_builder_ast(c);
    cc::AstQualifiedType result =
        a->types.ty[AST_QUALIFIED_TYPE_INDEX(a->syms[s].ty)].base;
    bool wanted = cc::ast_builder_psabi_wanted(c, result);
    for (uint32_t p : parameters)
        wanted |= cc::ast_builder_psabi_wanted(c, a->syms[p].ty);
    if (!wanted || analysis.token_in_system_header(body.at))
        return;

    EntityIndex declared = e;
    if (analysis.entity_table[e].instantiation &&
        analysis.specialized_template(e))
        declared = analysis.specialized_template(e);
    /* the declaration that is the definition: the last one that starts at
       or before the body */
    TokenIndex first = 0;
    SyntaxElement definition;
    for (uint32_t d = analysis.entity_table[declared].first_declaration; d;
         d = analysis.entity_table.declaration(d).next) {
        SyntaxElement n = analysis.entity_table.declaration(d).node;
        if (n.first_token() <= body.at && n.first_token() >= first) {
            first = n.first_token();
            definition = n;
        }
    }
    TokenIndex end = body.at, result_at = body.at;
    if (first) {
        result_at = first;
        if (definition.is(SyntaxKind::TemplateDeclaration))
            for (uint32_t i = 0; i < definition.size(); i++)
                if (definition[i].is(SyntaxKind::FunctionDefinition) ||
                    definition[i].is(SyntaxKind::MemberDeclaration))
                    definition = definition[i];
        for (uint32_t i = 0; i < definition.size(); i++)
            if (definition[i].is(SyntaxKind::DeclSpecifierSeq)) {
                result_at = type_specifier_token(definition[i].first_token());
                break;
            }
    } else
        first = body.at;

    cc::ast_builder_psabi_site(c, cc::AstBuilderPsabiResult, s,
                               tokens.location(result_at));
    CheckedSpan<const uint32_t> items = analysis.semantics.items(
        body.as<SemanticNode::Kind::FunctionBody>().parameters_first());
    for (uint32_t i = 0;
         i < body.as<SemanticNode::Kind::FunctionBody>().parameters_count() &&
         i < parameters.size();
         i++) {
        TokenIndex at = parameter_token(entity_index_in(items[i]), first, end);
        cc::ast_builder_psabi_site(c, cc::AstBuilderPsabiParameter,
                                   parameters[i], tokens.location(at));
    }
}

bool CLowering::psabi_call_wanted(uint32_t call) const
{
    const struct Ast *a = cc::ast_builder_ast(c);
    const struct cc::Node &made = a->nodes[call];
    bool wanted = cc::ast_builder_psabi_wanted(c, made.ty);
    for (uint32_t i = 0; i < made.c; i++)
        wanted |=
            cc::ast_builder_psabi_wanted(c, a->nodes[a->lists[made.b + i]].ty);
    return wanted;
}

/* the declared name, where at is its initializer's '(' or '{' */
TokenIndex CLowering::name_before(TokenIndex at) const
{
    OwnedBuffer word;
    analysis.token_spelling(at, word.get());
    if (at && word.size() == 1 && strchr("({", word.data()[0]))
        return at - 1;
    return at;
}

void CLowering::psabi_constructor_call(TokenIndex at, uint32_t call)
{
    if (psabi_call_wanted(call) && !analysis.token_in_system_header(at))
        cc::ast_builder_psabi_site(c, cc::AstBuilderPsabiCall, call,
                                   tokens.location(name_before(at)));
}

/* [impl.clang] at the member's name in a member access, else where the
   (qualified) name starts (an overloaded operator: where vcc's node is).  A call through a pointer is not checked */
void CLowering::psabi_call(const SemanticNode &n, uint32_t call)
{
    if (!psabi_call_wanted(call) ||
        record(node(n.as<SemanticNode::Kind::Call>().callee()).type).kind ==
            Type::Kind::Pointer ||
        analysis.token_in_system_header(n.at))
        return;
    SemanticIndex named = n.as<SemanticNode::Kind::Call>().callee();
    if (node(named).kind == SemanticNode::Kind::Conversion)
        named = node(named).as<SemanticNode::Kind::Conversion>().operand();
    TokenIndex at = n.at;
    if (node(named).at)
        at = node(named).at;
    auto spelled = [&](TokenIndex t, const char *text) {
        OwnedBuffer word;
        analysis.token_spelling(t, word.get());
        return word.size() == strlen(text) &&
               !memcmp(word.data(), text, word.size());
    };
    /* an operator expression: the node is at the operator, which is no name
       and no parenthesis */
    OwnedBuffer word;
    analysis.token_spelling(n.at, word.get());
    if (word.size() && ispunct(static_cast<unsigned char>(word.data()[0])) &&
        word.data()[0] != '_' && !spelled(n.at, "(") && !spelled(n.at, "{") &&
        !spelled(n.at, "::")) {
        at = n.at;
    } else {
        while (spelled(at + 1, ".") || spelled(at + 1, "->"))
            at += 2;
        while (at.index() > 2 && spelled(at - 1, "::"))
            at -= 2;
    }
    cc::ast_builder_psabi_site(c, cc::AstBuilderPsabiCall, call,
                               tokens.location(at));
}

} // namespace cplusplus::lowering
