/* psabi.cpp: where -Wpsabi's sites are written, for the code generator's
   check (emit-internal.h; frontend/c/ast-builder.h) */
#include <array>
#include "emit-internal.h"
#include <ctype.h>

namespace cplusplus::emission
{

/* the first token from at that is no function or storage specifier and no
   GNU attribute */
TokenIndex CEmitter::type_specifier_token(TokenIndex at) const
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
TokenIndex CEmitter::parameter_token(Optional<sema::Declared> e,
                                     TokenIndex first, TokenIndex end) const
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
void CEmitter::psabi_definition(sema::Declared e, uint32_t s,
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
        declared = analysis.specialized_template(e).value();
    /* the declaration that is the definition: the last one that starts at
       or before the body */
    TokenIndex first{};
    SyntaxElement definition;
    for (DeclarationIndex d = analysis.entity_table[declared].first_declaration;
         d; d = analysis.entity_table.declaration(d).next) {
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
        TokenIndex at =
            parameter_token(analysis.declared_in_field(items[i]), first, end);
        cc::ast_builder_psabi_site(c, cc::AstBuilderPsabiParameter,
                                   parameters[i], tokens.location(at));
    }
}

/* [impl.clang] a call is reported where the callee is named: one note for
   the type t of an argument or of the result that needs a feature */
bool CEmitter::psabi_call(codegen::SymbolIndex caller,
                          codegen::SymbolIndex callee, TokenIndex at,
                          QualifiedType value_type, bool result)
{
    if (analysis.token_in_system_header(at))
        return false;
    cc::AstQualifiedType t = type(value_type, at);
    if (!cc::ast_builder_psabi_wanted(c, t))
        return false;
    cc::ast_builder_psabi_call(c, caller.index, callee.index,
                               tokens.location(at), t, result);
    return true;
}

void CEmitter::psabi_reference(codegen::SymbolIndex caller,
                               codegen::SymbolIndex callee)
{
    cc::ast_builder_psabi_call(c, caller.index, callee.index, 0, 0, false);
}

} // namespace cplusplus::emission
