/*
 * syntax.cpp: the developer outputs of the parser (dump.h): syntax,
 * expression-claims, declarator-claims, declarations and parser-stats,
 * which bench/cxx-parse.py checks with clang; and the parser's selftest.
 */
#include <array>
#include <string.h>

#include "../cplusplus-internal.h"
#include "dump.h"
#include "../lexer/simd-search.h"
#include "common/span.h"

namespace cplusplus
{

#include "declarator-claims.h"

static bool parsing_check(common::Buffer *out, bool condition, const char *what)
{
    if (!condition)
        common::buffer_format_append(out, "selftest: FAILED: %s\n", what);
    return condition;
}

/*
 * declared_names and the tree's truncation have no grammar that uses them
 * before step P1: what they promise is checked here.
 */
bool dump_parsing_selftest(common::Buffer *out)
{
    bool ok = true;
    {
        /* OPTIMIZATION: simd-search.h's searches are their scalar
           definitions, on generated text with NULs inside and 64 after */
        static const char alphabet[] = "aZ_09 \t\n\r\\?*/x$#\x80\x01";
        std::array<unsigned char, 330> text;
        uint32_t state = 1;
        auto random = [&state]() {
            state = state * 1103515245u + 12345u;
            return state >> 8;
        };
        bool same = true;
        for (int round = 0; round < 20000 && same; round++) {
            uint32_t n = random() % 260;
            for (auto &entry : common::vspan(text.data(), n))
                entry = static_cast<unsigned char>(
                    alphabet[random() % (sizeof alphabet - 1)]);
            memset(text.data() + n, 0, 64);
            if (n && !(random() % 8))
                text[random() % n] = 0;
            for (int k = 0; k < 5; k++)
                for (uint32_t at = 0; at <= n; at += 1 + random() % 5)
                    same &=
                        lex_search(static_cast<LexStop>(k), text.data(), at) ==
                        lex_search_scalar(static_cast<LexStop>(k), text.data(),
                                          at);
        }
        ok &= parsing_check(out, same, "simd-search.h searches = scalar");
    }
    {
        DeclaredNames names;
        names.record_lookups = true;
        const uint32_t N = 1, T = 2, x = 3, M = 4;
        ok &= parsing_check(
            out, names.lookup_unqualified(T) == NameKind::NotDeclared,
            "an undeclared name");
        names.declare(T, NameKind::TypeName);
        ScopeIndex n = names.enter_namespace(N, false);
        ok &= parsing_check(out,
                            names.lookup_unqualified(T) == NameKind::TypeName,
                            "[basic.lookup.unqual]/1: the enclosing namespace");
        names.declare(T, NameKind::Other);
        names.declare(x, NameKind::Other);
        ok &= parsing_check(out, names.lookup_unqualified(T) == NameKind::Other,
                            "the innermost declaration is found first");
        ScopeIndex m = names.enter_namespace(M, false);
        names.leave();
        names.enter(ScopeKind::Block);
        names.declare(x, NameKind::TypeName);
        ok &= parsing_check(out,
                            names.lookup_unqualified(x) == NameKind::TypeName,
                            "a block's declaration");
        names.leave();
        ok &= parsing_check(out, names.lookup_unqualified(x) == NameKind::Other,
                            "leaving a block ends its declarations");
        names.leave();
        ok &= parsing_check(out,
                            names.current() == DeclaredNames::global_namespace,
                            "back in the global namespace");
        ok &= parsing_check(out,
                            names.lookup_unqualified(T) == NameKind::TypeName,
                            "the global declaration again");
        ok &= parsing_check(
            out, names.lookup_unqualified(x) == NameKind::NotDeclared,
            "a namespace's member is not found outside it");
        ScopeIndex found = 0;
        ok &= parsing_check(
            out,
            names.lookup_qualified(DeclaredNames::global_namespace, N, found) ==
                    NameKind::NamespaceName &&
                found == n,
            "[basic.lookup.qual]/1: a namespace-name and its region");
        ok &=
            parsing_check(out, names.lookup_qualified(n, x) == NameKind::Other,
                          "a qualified member");
        ok &= parsing_check(out,
                            names.lookup_qualified(n, M, found) ==
                                    NameKind::NamespaceName &&
                                found == m,
                            "a nested namespace");
        ok &= parsing_check(out, names.enter_namespace(N, false) == n,
                            "[namespace.def]/2: the namespace is extended");
        ok &= parsing_check(
            out, names.lookup_unqualified(x) == NameKind::Other,
            "the extended namespace has the first part's members");
        names.leave();
        ok &= parsing_check(out,
                            names.lookups.size() == 11 &&
                                names.lookups[1].found == NameKind::TypeName &&
                                !names.lookups[1].qualified &&
                                names.lookups[8].qualified,
                            "every lookup is recorded");
    }
    {
        SyntaxTree tree;
        NodeIndex a = tree.make(SyntaxKind::Unparsed, {}, 0, TokenIndex{2});
        size_t size = tree.size();
        NodeIndex b =
            tree.make(SyntaxKind::Unparsed, {}, TokenIndex{2}, TokenIndex{3});
        SyntaxChild both[] = {SyntaxChild::node(a), SyntaxChild::node(b),
                              SyntaxChild::token(TokenIndex{3})};
        NodeIndex seq =
            tree.make(SyntaxKind::DeclarationSeq, {both, 3}, 0, TokenIndex{4});
        ok &= parsing_check(out,
                            tree[seq].child_count == 3 &&
                                tree.children(seq)[1].node() == b &&
                                !tree.children(seq)[1].is_token() &&
                                tree.children(seq)[2].is_token() &&
                                tree.children(seq)[2].index() == 3,
                            "a node's children");
        ok &= parsing_check(out, tree.count(SyntaxKind::Unparsed) == 2,
                            "nodes are counted by kind");
        tree.truncate(size);
        ok &= parsing_check(out,
                            tree.size() == size &&
                                tree.count(SyntaxKind::Unparsed) == 1 &&
                                tree.count(SyntaxKind::DeclarationSeq) == 0,
                            "truncate takes back the nodes of a failed parse");
        NodeIndex c =
            tree.make(SyntaxKind::DeclarationSeq, {both, 1}, 0, TokenIndex{2});
        ok &= parsing_check(out,
                            c == b && tree[c].first_child == 0 &&
                                tree.children(c)[0].node() == a,
                            "the tree is built on after a truncation");
    }
    return ok;
}

/* the tokens [first, end) as they are spelled, a space after each */
static void dump_spelled_tokens(TokenStream &tokens, TokenIndex first,
                                TokenIndex end, common::Buffer *out)
{
    for (TokenIndex t = first; t < end; t++) {
        tokens.spelling(t, out);
        common::buffer_append(out, " ", 1);
    }
}

/*
 * The tokens of node n, with parentheses around every expression that has
 * an operator: what the tree says the operands of each operator are.
 * [expr.prim.paren]/1: "The parenthesized expression can be used in exactly
 * the same contexts as those where E can be used, and with the same
 * meaning, except as otherwise indicated."  The exceptions are left as
 * written: the operand of decltype ([dcl.type.decltype]/1: an
 * unparenthesized id-expression or class member access), a qualified-id
 * (the operand of & in [expr.unary.op]/4 forms a pointer to member only
 * when it is not enclosed in parentheses), and a call or a type's
 * ( expression-list_opt ): (T()) before an operand is ( type-id ), a cast
 * ([dcl.ambig.res]/2), and nothing binds more tightly than they do, so
 * their own parentheses would say nothing.
 */
static void dump_parenthesized(const SyntaxTree &tree, TokenStream &tokens,
                               NodeIndex root, common::Buffer *out)
{
    /* the nodes being written, outermost first (a chain of a thousand
       additions is a thousand nodes deep: no recursion) */
    struct Level {
        NodeIndex node;
        uint32_t next_child;
        bool parentheses;
    };
    OwnedArray<Level> path;
    TokenIndex split_written = TokenIndex{UINT32_MAX};
    auto enter = [&](NodeIndex n) {
        const SyntaxNode &s = tree[n];
        if (s.kind == SyntaxKind::DecltypeSpecifier ||
            s.kind == SyntaxKind::Unparsed || s.kind == SyntaxKind::Erroneous) {
            dump_spelled_tokens(tokens, s.first_token, s.end_token, out);
            return;
        }
        bool parentheses = syntax_kind_is_expression(s.kind) &&
                           s.kind != SyntaxKind::QualifiedId &&
                           s.kind != SyntaxKind::PrimaryExpression;
        if (s.kind == SyntaxKind::PostfixExpression && s.child_count) {
            SyntaxChild last = tree.children(n)[s.child_count - 1];
            if (last.is_token() &&
                tokens[TokenIndex{last.index()}].kind ==
                    TokenKind::OperatorOrPunctuator &&
                preprocessing_op_or_punc_primary(
                    tokens[TokenIndex{last.index()}].op_or_punc) ==
                    PreprocessingOpOrPunc::RightParenthesis)
                parentheses = false;
        }
        if (parentheses)
            common::buffer_append(out, "( ", 2);
        path.append({.node = n, .next_child = 0, .parentheses = parentheses});
    };
    enter(root);
    while (!path.empty()) {
        Level &top = path.back();
        const SyntaxNode &s = tree[top.node];
        if (top.next_child == s.child_count) {
            if (top.parentheses)
                common::buffer_append(out, ") ", 2);
            path.resize(path.size() - 1);
            continue;
        }
        SyntaxChild c = tree.children(top.node)[top.next_child++];
        if (c.is_token() && tree.is_split(TokenIndex{c.index()})) {
            /* a split '>>': its first '>', then the rest */
            if (split_written != TokenIndex{c.index()}) {
                common::buffer_append(out, "> ", 2);
                split_written = TokenIndex{c.index()};
            } else {
                OwnedBuffer spelling;
                tokens.spelling(TokenIndex{c.index()}, spelling.get());
                common::buffer_append(out, spelling.data() + 1,
                                      spelling.size() - 1);
                common::buffer_append(out, " ", 1);
                split_written = TokenIndex{UINT32_MAX};
            }
        } else if (c.is_token())
            dump_spelled_tokens(tokens, TokenIndex{c.index()},
                                TokenIndex{c.index() + 1}, out);
        else
            enter(c.node());
    }
}

/*
 * expression-claims: for each expression that is not part of another (and
 * has an operator), a line
 *
 *     FILE <tab> LINE:COLUMN <tab> the expression <tab> it parenthesized
 *
 * where LINE:COLUMN is just after the declaration the expression is in (a
 * declaration of a declaration-seq), a place where a static_assert about
 * the expression can stand.  A declaration with a token a macro made is
 * left out: its tokens are not at one place in the file.  So is an
 * expression that gets no parentheses: there is nothing to check.
 */
static void dump_expression_claims(const SyntaxTree &tree, TokenStream &tokens,
                                   NodeIndex n, NodeIndex declaration,
                                   bool in_sequence, common::Buffer *out)
{
    const SyntaxNode &s = tree[n];
    if (in_sequence) {
        declaration = n;
        for (TokenIndex t = s.first_token; t < s.end_token; t++)
            if (tokens.expansion(t))
                return;
    }
    if (declaration && syntax_kind_is_expression(s.kind) &&
        s.kind != SyntaxKind::QualifiedId) {
        const SyntaxNode &d = tree[declaration];
        SourcePosition end = tokens.position(d.end_token - 1);
        uint32_t extent = tokens[d.end_token - 1].extent;
        OwnedBuffer written, parenthesized;
        dump_spelled_tokens(tokens, s.first_token, s.end_token, written.get());
        dump_parenthesized(tree, tokens, n, parenthesized.get());
        if (written.size() == parenthesized.size() &&
            !memcmp(written.data(), parenthesized.data(), written.size()))
            return;
        common::buffer_format_append(out, "%s\t%u:%u\t", end.file_name,
                                     end.line, end.column + extent);
        common::buffer_append(out, written.data(), written.size());
        common::buffer_append(out, "\t", 1);
        common::buffer_append(out, parenthesized.data(), parenthesized.size());
        common::buffer_append(out, "\n", 1);
        return;
    }
    for (uint32_t i = 0; i < s.child_count; i++) {
        SyntaxChild c = tree.children(n)[i];
        if (!c.is_token())
            dump_expression_claims(tree, tokens, c.node(), declaration,
                                   s.kind == SyntaxKind::DeclarationSeq, out);
    }
}

#define SYNTAX_VIEWS_CONFORMANCE
#include "frontend/cplusplus/syntax-views.inc"
#undef SYNTAX_VIEWS_CONFORMANCE

/* each child node the grammar does not allow where it is (the views read
   the tree as the grammar has it), and a list in a list of its kind (a
   list's range takes its children as the elements) */
static void dump_syntax_conformance(const SyntaxTree &tree, TokenStream &tokens,
                                    const Parser &p, common::Buffer *out)
{
    SyntaxContext context(tree, tokens, p);
    SyntaxScope scope(context);
    OwnedArray<NodeIndex> work;
    if (tree.root)
        work.append(tree.root);
    while (!work.empty()) {
        NodeIndex n = work.back();
        work.resize(work.size() - 1);
        SyntaxKind parent = tree[n].kind;
        /* a node no alternative view of its kind reads */
        if (!syntax_alternative_matches(SyntaxRef(n))) {
            SourcePosition at = tokens.position(tree[n].first_token);
            common::buffer_format_append(out, "no-alternative %s - %s:%u:%u\n",
                                         syntax_kind_name(parent), at.file_name,
                                         at.line, at.column);
        }
        const uint64_t *allowed = syntax_allowed_children[parent];
        for (uint32_t i = 0; i < tree[n].child_count; i++) {
            SyntaxChild c = tree.children(n)[i];
            if (c.is_token() || !c.index())
                continue;
            SyntaxKind kind = tree[c.node()].kind;
            const char *why = "";
            if (!syntax_kind_in(kind, allowed))
                why = "not-allowed";
            else if (kind == parent && syntax_kind_in(kind, syntax_list_kinds))
                why = "nested-list";
            if (*why) {
                SourcePosition at = tokens.position(tree[c.node()].first_token);
                common::buffer_format_append(
                    out, "%s %s %s %s:%u:%u\n", why, syntax_kind_name(parent),
                    syntax_kind_name(kind), at.file_name, at.line, at.column);
            }
            work.append(c.node());
        }
    }
}

void dump_parsing(const DumpRequest &r, const SyntaxTree &tree,
                  TokenStream &tokens, Parser &p, common::Buffer *out)
{
    if (r.has(DumpOutput::Syntax))
        tree.dump(tree.root, tokens, out);
    if (r.has(DumpOutput::ExpressionClaims))
        dump_expression_claims(tree, tokens, tree.root, 0, false, out);
    if (r.has(DumpOutput::DeclaratorClaims))
        DeclaratorClaims(tree, tokens, p, out).write(SyntaxRef(tree.root));
    if (r.has(DumpOutput::Declarations)) {
        /* translation-unit: declaration-seq_opt; per declaration, whether
           it has an erroneous node, and whether a declaration in it was
           kept as tokens because it uses a later step's grammar (an
           unparsed node that is a whole declaration: a child of a
           declaration-seq or a linkage-specification) */
        /* a module unit's declarations: those of its global module
           fragment, its module-declaration, its purview and its private
           module fragment, in order */
        OwnedArray<NodeIndex> declarations;
        tree.declarations(&declarations);
        {
            for (NodeIndex declaration : declarations) {
                SyntaxChild c = SyntaxChild::node(declaration);
                const SyntaxNode &d = tree[c.node()];
                bool erroneous = false, fallback = false;
                OwnedBuffer opaque;
                if (d.kind == SyntaxKind::Unparsed)
                    fallback = true;
                OwnedArray<NodeIndex> work;
                work.append(c.node());
                while (!work.empty()) {
                    NodeIndex n = work.back();
                    work.resize(work.size() - 1);
                    const SyntaxNode &x = tree[n];
                    if (x.kind == SyntaxKind::Erroneous)
                        erroneous = true;
                    if (x.kind == SyntaxKind::Unparsed &&
                        x.end_token > x.first_token) {
                        /* a part kept as tokens: where it starts, and where
                           its last token ends */
                        SourcePosition a = tokens.position(x.first_token);
                        SourcePosition b = tokens.position(x.end_token - 1);
                        uint32_t extent = tokens[x.end_token - 1].extent;
                        if (opaque.size())
                            common::buffer_string_append(opaque.get(), ",");
                        common::buffer_format_append(
                            opaque.get(), "%u:%u-%u:%u", a.line, a.column,
                            b.line, b.column + extent);
                    }
                    for (uint32_t k = 0; k < x.child_count; k++) {
                        SyntaxChild y = tree.children(n)[k];
                        if (y.is_token())
                            continue;
                        if (tree[y.node()].kind == SyntaxKind::Unparsed &&
                            (x.kind == SyntaxKind::DeclarationSeq ||
                             x.kind == SyntaxKind::LinkageSpecification))
                            fallback = true;
                        work.append(y.node());
                    }
                }
                SourcePosition first = tokens.position(d.first_token);
                common::buffer_format_append(
                    out, "%s %s:%u:%u", syntax_kind_name(d.kind),
                    first.file_name, first.line, first.column);
                TokenIndex last = d.first_token;
                if (d.end_token > d.first_token)
                    last = d.end_token - 1;
                SourcePosition end = tokens.position(last);
                common::buffer_format_append(out, " %s:%u:%u", end.file_name,
                                             end.line, end.column);
                if (erroneous)
                    common::buffer_string_append(out, " erroneous");
                if (fallback)
                    common::buffer_string_append(out, " fallback");
                if (opaque.size()) {
                    common::buffer_string_append(out, " opaque=");
                    common::buffer_append(out, opaque.data(), opaque.size());
                }
                common::buffer_string_append(out, "\n");
            }
        }
    }
    if (r.has(DumpOutput::SyntaxConformance))
        dump_syntax_conformance(tree, tokens, p, out);
    if (r.has(DumpOutput::ParserStats)) {
        ParserStatistics s = p.statistics();
        common::buffer_format_append(
            out,
            "tokens %llu\nnodes %llu\ntentative-parses %llu\nrewinds %llu\n"
            "rewound-tokens %llu\nlookups %llu\nunparsed %llu\n"
            "erroneous %llu\n",
            static_cast<unsigned long long>(s.tokens),
            static_cast<unsigned long long>(s.nodes),
            static_cast<unsigned long long>(s.tentative_parses),
            static_cast<unsigned long long>(s.rewinds),
            static_cast<unsigned long long>(s.rewound_tokens),
            static_cast<unsigned long long>(s.lookups),
            static_cast<unsigned long long>(s.unparsed),
            static_cast<unsigned long long>(s.erroneous));
    }
}

} // namespace cplusplus
