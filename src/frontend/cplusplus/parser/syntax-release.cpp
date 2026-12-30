/*
 * syntax-release.cpp: the parsed syntax a reader is past, given back to the
 * host (SyntaxRelease, parse.h).
 */
module;

#include <bit>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

module cplusplus;

import :internal;

extern "C++" {

namespace cplusplus
{

namespace
{
/* the bytes of the array at `base` before its first whole page */
size_t lead_bytes(const void *base, size_t page_bytes)
{
    return static_cast<size_t>(-std::bit_cast<uintptr_t>(base) &
                               (page_bytes - 1));
}

bool is_body(SyntaxKind kind)
{
    return kind == SyntaxKind::FunctionBody ||
           kind == SyntaxKind::CompoundStatement;
}
} // namespace

/* `kept_bytes`: the array's first bytes, which stay */
void SyntaxRelease::start(const void *base, Released &of, size_t kept_bytes)
{
    of.first_page = lead_bytes(base, page_bytes);
    while (of.first_page < kept_bytes)
        of.first_page += page_bytes;
    of.pages = of.first_page;
    of.filled = kept_bytes;
}

/* (the host's page, not 4096: where a page is 16 or 64 KB, giving back a
   part of one gives back all of it, with the nodes not yet analysed; no
   test on a host of 4 KB pages can show that) */
SyntaxRelease::Kept SyntaxRelease::so_far(const SyntaxTree &tree)
{
    return {.nodes = tree.nodes.size(), .child_lists = tree.child_lists.size()};
}

SyntaxRelease::SyntaxRelease(SyntaxTree &tree) : SyntaxRelease(tree, Kept{})
{
}

SyntaxRelease::SyntaxRelease(SyntaxTree &tree, Kept kept)
    : tree(tree), page_bytes(port::page_size())
{
    if (getenv("VCC_SYNTAX_RELEASE_CHECK"))
        check_reads();
    /* room for the copies, half of what there is again: the arrays are
       that long from here on (what no copy fills is never touched), so
       that they do not move, which the readers of the tree count on
       (SyntaxContext) */
    size_t node_room = tree.nodes.size() / 2;
    size_t child_room = tree.child_lists.size() / 2;
    free = {.nodes = tree.nodes.extend(node_room),
            .children = tree.child_lists.extend(child_room)};
    limit = {.nodes = free.nodes + node_room,
             .children = free.children + child_room};
    nodes_at = tree.nodes.data();
    child_lists_at = tree.child_lists.data();
    /* node 0 is no node: what a view of an absent child reads */
    if (!kept.nodes)
        kept.nodes = 1;
    start(nodes_at, nodes, kept.nodes * sizeof(SyntaxNode));
    start(child_lists_at, child_lists, kept.child_lists * sizeof(SyntaxChild));
}

SyntaxRelease::~SyntaxRelease()
{
    if (!check || moved())
        return;
    restore(tree.nodes.data(), nodes);
    restore(tree.child_lists.data(), child_lists);
}

void SyntaxRelease::restore(void *base, const Released &of)
{
    port::memory_accessible(static_cast<uint8_t *>(base) + of.first_page,
                            of.pages - of.first_page, true);
}

/* the copy of the tree under n, written at `free`: a node after those
   under it, its list before theirs; 0: no room.  `declaration`: a body
   among n's children is copied as a node without children */
NodeIndex SyntaxRelease::copy(NodeIndex n, bool declaration)
{
    SyntaxNode made = nodes_at[n.index()];
    const SyntaxChild *from = child_lists_at + made.first_child;
    SyntaxChild *list = free.children;
    if (made.child_count > static_cast<size_t>(limit.children - list))
        return 0;
    free.children += made.child_count;
    made.first_child = static_cast<uint32_t>(list - child_lists_at);
    for (uint32_t k = 0; k < made.child_count; k++) {
        SyntaxChild child = from[k];
        if (!child.is_token() && child.index()) {
            NodeIndex under = 0;
            if (declaration && is_body(nodes_at[child.index()].kind)) {
                SyntaxNode body = nodes_at[child.index()];
                body.first_child =
                    static_cast<uint32_t>(free.children - child_lists_at);
                body.child_count = 0;
                under = append(body);
            } else {
                under = copy(child.node(), false);
            }
            if (!under.index())
                return 0;
            child = SyntaxChild::node(under);
        }
        list[k] = child;
    }
    return append(made);
}

NodeIndex SyntaxRelease::append(const SyntaxNode &made)
{
    if (free.nodes == limit.nodes)
        return 0;
    *free.nodes = made;
    return NodeIndex(static_cast<uint32_t>(free.nodes++ - nodes_at));
}

bool SyntaxRelease::moved() const
{
    return tree.nodes.data() != nodes_at ||
           tree.child_lists.data() != child_lists_at;
}

NodeIndex SyntaxRelease::keep(NodeIndex n, bool declaration)
{
    if (!full && !moved())
        if (NodeIndex made = copy(n, declaration); made.index())
            return made;
    full = true;
    return n;
}

void SyntaxRelease::release(void *base, Released &of, size_t end)
{
    auto *bytes = static_cast<uint8_t *>(base);
    if (check && end > of.filled) {
        memset(bytes + of.filled, 0xa5, end - of.filled);
        of.filled = end;
    }
    size_t to = of.first_page;
    if (end > of.first_page)
        to += (end - of.first_page) / page_bytes * page_bytes;
    /* OPTIMIZATION: (a call to the host per page costs more than the page) */
    constexpr size_t worth_a_call = size_t{1} << 20;
    if (to < of.pages + (check ? 1 : worth_a_call))
        return;
    if (check)
        port::memory_accessible(bytes + of.pages, to - of.pages, false);
    else
        port::memory_forget(bytes + of.pages, to - of.pages);
    of.pages = to;
}

void SyntaxRelease::release_through(NodeIndex last)
{
    if (full || moved())
        return;
    const SyntaxNode node = tree.nodes[last.index()];
    release(tree.child_lists.data(), child_lists,
            (size_t{node.first_child} + node.child_count) *
                sizeof(SyntaxChild));
    release(tree.nodes.data(), nodes,
            (size_t{last.index()} + 1) * sizeof(SyntaxNode));
}

} // namespace cplusplus

} // extern "C++"
