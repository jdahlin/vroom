/*
 * syntax-tree.cpp: the syntax tree of a translation unit.
 *
 * A node is a nonterminal of the grammar and the alternative that matched:
 * its children are that alternative's nonterminals and tokens in order
 * (doc/PLAN-cxx-parse.md).  The nodes and the child lists are two arrays;
 * a node refers to its children as a range of the second, so the tree is
 * two blocks of memory with no pointers in them.
 */
#include "../cplusplus-internal.h"
#include "common/span.h"
#include "frontend/cplusplus/print.h"

namespace cplusplus
{

namespace
{

struct SyntaxKindDescription {
    const char *nonterminal, *subclause;
};

constexpr EnumArray<SyntaxKind, SyntaxKindDescription> syntax_kinds = {{
#define SYNTAX_NODE(name, nonterminal, subclause) {nonterminal, subclause},
#include "frontend/cplusplus/syntax-kinds.inc"
#undef SYNTAX_NODE
}};

} // namespace

/* (a reference to no node has kind count) */
const char *syntax_kind_name(SyntaxKind kind)
{
    if (kind >= SyntaxKind::Count)
        return "no node";
    return syntax_kinds[kind].nonterminal;
}

const char *syntax_kind_subclause(SyntaxKind kind)
{
    if (kind >= SyntaxKind::Count)
        return "dcl.pre";
    return syntax_kinds[kind].subclause;
}

bool syntax_kind_is_expression(SyntaxKind kind)
{
    switch (kind) {
    case SyntaxKind::PrimaryExpression:
    case SyntaxKind::FoldExpression:
    case SyntaxKind::RequiresExpression:
    case SyntaxKind::QualifiedId:
    case SyntaxKind::PostfixExpression:
    case SyntaxKind::UnaryExpression:
    case SyntaxKind::NoexceptExpression:
    case SyntaxKind::NewExpression:
    case SyntaxKind::DeleteExpression:
    case SyntaxKind::CastExpression:
    case SyntaxKind::PmExpression:
    case SyntaxKind::MultiplicativeExpression:
    case SyntaxKind::AdditiveExpression:
    case SyntaxKind::ShiftExpression:
    case SyntaxKind::CompareExpression:
    case SyntaxKind::RelationalExpression:
    case SyntaxKind::EqualityExpression:
    case SyntaxKind::AndExpression:
    case SyntaxKind::ExclusiveOrExpression:
    case SyntaxKind::InclusiveOrExpression:
    case SyntaxKind::LogicalAndExpression:
    case SyntaxKind::LogicalOrExpression:
    case SyntaxKind::ConditionalExpression:
    case SyntaxKind::AssignmentExpression:
    case SyntaxKind::Expression:
    case SyntaxKind::GnuExtensionExpression:
    case SyntaxKind::GnuCompoundLiteral:
    case SyntaxKind::GnuLabelAddress:
    case SyntaxKind::ClangTypeTraitExpression:
    case SyntaxKind::GnuOffsetofExpression:
    case SyntaxKind::GnuVaArgExpression:
    case SyntaxKind::ClangBitCastExpression:
    case SyntaxKind::ClangConvertvectorExpression:
    case SyntaxKind::ClangGenericSelection:
    case SyntaxKind::ClangSourceLocationExpression:
    case SyntaxKind::MicrosoftUuidofExpression:
        return true;
    default:
        return false;
    }
}

SyntaxTree::SyntaxTree()
{
    kind_counts = {};
    /* node 0 is no node */
    nodes.append({.kind = SyntaxKind::Count,
                  .facts = {},
                  .first_child = 0,
                  .child_count = 0,
                  .first_token = 0,
                  .end_token = 0});
}

NodeIndex SyntaxTree::make(SyntaxKind kind,
                           CheckedSpan<const SyntaxChild> children,
                           TokenIndex first_token, TokenIndex end_token,
                           SyntaxFacts facts)
{
    SyntaxNode n = {.kind = kind,
                    .facts = facts,
                    .first_child = child_lists.size(),
                    .child_count = children.size(),
                    .first_token = first_token,
                    .end_token = end_token};
    for (const SyntaxChild &child : children)
        child_lists.append(child);
    nodes.append(n);
    kind_counts[kind]++;
    auto made = static_cast<NodeIndex>((nodes.size() - 1));
    if (kind == SyntaxKind::Unparsed)
        unparsed_nodes.append(made);
    return made;
}

/* the Unparsed node of `at`, itself or its child, is out of the tree: no
   kind's node any more, so that truncate does not count it again */
void SyntaxTree::retire_unparsed(NodeIndex at)
{
    SyntaxNode &n = nodes[at.index()];
    NodeIndex gone = at;
    for (uint32_t k = 0; n.kind != SyntaxKind::Unparsed && k < n.child_count;
         k++) {
        const SyntaxChild c = child_lists[n.first_child + k];
        if (!c.is_token() && nodes[c.index()].kind == SyntaxKind::Unparsed)
            gone = c.node();
    }
    kind_counts[SyntaxKind::Unparsed]--;
    nodes[gone.index()].kind = SyntaxKind::Count;
    /* (dropped a few at a time: retiring one costs no pass over the rest) */
    if (unparsed_nodes.size() <= 2 * count(SyntaxKind::Unparsed) + 32)
        return;
    size_t kept = 0;
    for (NodeIndex node : unparsed_nodes)
        if (nodes[node.index()].kind == SyntaxKind::Unparsed)
            unparsed_nodes[kept++] = node;
    unparsed_nodes.resize(kept);
}

void SyntaxTree::replace_unparsed(NodeIndex at, SyntaxChild with)
{
    for (size_t i = at.index() + 1; i < nodes.size(); i++)
        for (uint32_t k = 0; k < nodes[i].child_count; k++) {
            SyntaxChild &c = child_lists[nodes[i].first_child + k];
            if (c.bits != SyntaxChild::node(at).bits)
                continue;
            c = with;
            retire_unparsed(at);
            return;
        }
}

bool SyntaxTree::is_split(TokenIndex t) const
{
    for (TokenIndex s : split_tokens)
        if (s == t)
            return true;
    return false;
}

void SyntaxTree::truncate(size_t node_count)
{
    if (node_count >= nodes.size())
        return;
    for (size_t i = node_count; i < nodes.size(); i++)
        if (nodes[i].kind != SyntaxKind::Count)
            kind_counts[nodes[i].kind]--;
    while (!unparsed_nodes.empty() &&
           unparsed_nodes.back().index() >= node_count)
        unparsed_nodes.resize(unparsed_nodes.size() - 1);
    /* a node's children come before the next node's */
    child_lists.resize(nodes[node_count].first_child);
    nodes.resize(node_count);
}

/*
 *     translation-unit 1:1
 *       declaration-seq 1:1
 *         (unparsed) 1:1 'int' 'x' ';'
 *
 * A nonterminal and the line and column of its first token; a token child
 * as its spelling in quotes on a line of its own; the tokens of a
 * scaffolding node, which has no children, after it on its line.
 */
void SyntaxTree::dump(NodeIndex n, TokenStream &tokens,
                      common::Buffer *out) const
{
    struct Level {
        NodeIndex node;
        uint32_t next_child;
    };
    OwnedArray<Level> path;
    path.append({.node = n, .next_child = 0});
    auto write_spelling = [&](TokenIndex t) {
        common::buffer_append(out, "'", 1);
        tokens.spelling(t, out);
        common::buffer_append(out, "'", 1);
    };
    /* a split token ([temp.names]/3) is written as what each child is: the
       first '>', then the rest */
    TokenIndex last_split = 0;
    bool in_split = false;
    auto write_child_token = [&](TokenIndex t) {
        if (!is_split(t)) {
            write_spelling(t);
            return;
        }
        if (!in_split || last_split != t) {
            common::buffer_string_append(out, "'>'");
            in_split = true;
            last_split = t;
            return;
        }
        OwnedBuffer spelling;
        tokens.spelling(t, spelling.get());
        common::buffer_append(out, "'", 1);
        common::buffer_append(out, spelling.data() + 1, spelling.size() - 1);
        common::buffer_append(out, "'", 1);
        in_split = false;
    };
    auto write_line = [&](NodeIndex node, size_t depth) {
        const SyntaxNode &s = nodes[node.index()];
        for (size_t i = 0; i < depth; i++)
            common::buffer_append(out, "  ", 2);
        common::buffer_string_append(out, syntax_kind_name(s.kind));
        if (s.first_token < s.end_token) {
            SourcePosition p = tokens.position(s.first_token);
            print(out, " ", p.line, ":", p.column);
        }
        if (s.kind == SyntaxKind::Unparsed || s.kind == SyntaxKind::Erroneous)
            for (TokenIndex t = s.first_token; t < s.end_token; t++) {
                common::buffer_append(out, " ", 1);
                write_spelling(t);
            }
        common::buffer_append(out, "\n", 1);
    };
    if (!n)
        return;
    write_line(n, 0);
    while (!path.empty()) {
        Level &top = path.back();
        const SyntaxNode &s = nodes[top.node.index()];
        if (top.next_child == s.child_count) {
            path.resize(path.size() - 1);
            continue;
        }
        SyntaxChild c = child_lists[s.first_child + top.next_child++];
        if (c.is_token()) {
            for (size_t i = 0; i < path.size(); i++)
                common::buffer_append(out, "  ", 2);
            write_child_token(TokenIndex{c.index()});
            common::buffer_append(out, "\n", 1);
        } else {
            write_line(c.node(), path.size());
            path.append({.node = c.node(), .next_child = 0});
        }
    }
}

void SyntaxTree::declarations(OwnedArray<NodeIndex> *out) const
{
    auto add_seq = [&](NodeIndex seq) {
        for (uint32_t i = 0; i < nodes[seq.index()].child_count; i++) {
            SyntaxChild c = children(seq)[i];
            if (!c.is_token())
                out->append(c.node());
        }
    };
    const SyntaxNode &unit = nodes[root.index()];
    for (uint32_t u = 0; u < unit.child_count; u++) {
        SyntaxChild part = children(root)[u];
        if (part.is_token())
            continue;
        const SyntaxNode &x = nodes[part.index()];
        if (x.kind == SyntaxKind::DeclarationSeq) {
            add_seq(part.node());
        } else if (x.kind == SyntaxKind::GlobalModuleFragment ||
                   x.kind == SyntaxKind::PrivateModuleFragment) {
            for (uint32_t k = 0; k < x.child_count; k++) {
                SyntaxChild y = children(part.node())[k];
                if (y.is_token())
                    continue;
                if (nodes[y.index()].kind == SyntaxKind::DeclarationSeq)
                    add_seq(y.node());
                else
                    out->append(y.node());
            }
        } else {
            out->append(part.node());
        }
    }
}

} // namespace cplusplus
