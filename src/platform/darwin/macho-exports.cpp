/* macho-exports.cpp: the exports trie.  A node is
 *
 *   uleb128 size of the terminal part, 0 when no name ends here
 *     uleb128 flags, uleb128 address
 *   byte    number of children
 *   each:   the characters on the edge, NUL-terminated, then uleb128 offset of the child's node
 *
 * An offset's length depends on the offsets of the nodes after it, so the nodes are measured until none
 * moves: an offset only grows.  The format: "exports trie" in <mach-o/loader.h>. */
#include "macho-exports.h"
#include "common/leb128.h"

#include <array>
#include <string.h>

namespace ld
{

namespace
{

/* the names [first, end) share their first DEPTH characters, which lead here */
struct Node {
    uint32_t first, end;
    uint32_t depth;
    uint32_t children, child_count; /* their nodes, one after another */
    uint32_t edge;                  /* the depth of the node above */
    uint64_t offset;
};

void uleb_append(common::Buffer *out, uint64_t value)
{
    std::array<uint8_t, 10> bytes{};
    size_t n =
        static_cast<size_t>(common::leb128_unsigned_store(bytes.data(), value));
    common::buffer_append(out, bytes.data(), n);
}

size_t uleb_length(uint64_t value)
{
    return static_cast<size_t>(common::leb128_unsigned_length(value));
}

class Trie
{
  public:
    explicit Trie(const common::vector<MachoExport> &exports) : exports(exports)
    {
    }
    ~Trie()
    {
        nodes.release();
    }
    Trie(const Trie &) = delete;
    Trie &operator=(const Trie &) = delete;

    void build();
    void append(common::Buffer *out) const;

  private:
    const common::vector<MachoExport> &exports;
    common::vector<Node> nodes; /* a node before those below it */

    bool is_terminal(const Node &node) const
    {
        return node.first < node.end && !exports[node.first].name[node.depth];
    }
    size_t terminal_size(const Node &node) const
    {
        if (!is_terminal(node))
            return 0;
        const MachoExport &e = exports[node.first];
        return uleb_length(e.flags) + uleb_length(e.address);
    }
    size_t size(const Node &node) const;
    void children_add(uint32_t index);
};

/* the node's children: its names cut where their next character changes, each run's
   edge as long as its names agree */
void Trie::children_add(uint32_t index)
{
    const Node node = nodes[index];
    uint32_t at = node.first;
    if (is_terminal(node))
        at++;
    uint32_t children = nodes.size();
    while (at < node.end) {
        const char *first = exports[at].name;
        uint32_t end = at + 1;
        while (end < node.end &&
               exports[end].name[node.depth] == first[node.depth])
            end++;
        /* (sorted: what the first and the last agree on, all do) */
        const char *last = exports[end - 1].name;
        uint32_t depth = node.depth;
        while (first[depth] && first[depth] == last[depth])
            depth++;
        nodes.push_back({.first = at,
                         .end = end,
                         .depth = depth,
                         .children = 0,
                         .child_count = 0,
                         .edge = node.depth,
                         .offset = 0});
        at = end;
    }
    nodes[index].children = children;
    nodes[index].child_count = nodes.size() - children;
}

size_t Trie::size(const Node &node) const
{
    size_t terminal = terminal_size(node);
    size_t bytes = uleb_length(terminal) + terminal + 1;
    for (uint32_t i = 0; i < node.child_count; i++) {
        const Node &child = nodes[node.children + i];
        bytes += child.depth - child.edge + 1 + uleb_length(child.offset);
    }
    return bytes;
}

void Trie::build()
{
    nodes.push_back({.first = 0,
                     .end = exports.size(),
                     .depth = 0,
                     .children = 0,
                     .child_count = 0,
                     .edge = 0,
                     .offset = 0});
    for (uint32_t i = 0; i < nodes.size(); i++)
        children_add(i);
    for (bool moved = true; moved;) {
        moved = false;
        uint64_t offset = 0;
        for (Node &node : nodes) {
            moved = moved || node.offset != offset;
            node.offset = offset;
            offset += size(node);
        }
    }
}

void Trie::append(common::Buffer *out) const
{
    for (const Node &node : nodes) {
        uleb_append(out, terminal_size(node));
        if (is_terminal(node)) {
            uleb_append(out, exports[node.first].flags);
            uleb_append(out, exports[node.first].address);
        }
        /* (at most 255: the next characters differ, and none is NUL) */
        common::buffer_value_append(out,
                                    static_cast<uint8_t>(node.child_count));
        for (uint32_t i = 0; i < node.child_count; i++) {
            const Node &child = nodes[node.children + i];
            common::buffer_append(out, exports[child.first].name + child.edge,
                                  child.depth - child.edge);
            common::buffer_append(out, "", 1);
            uleb_append(out, child.offset);
        }
    }
}

} // namespace

void exports_trie_append(common::Buffer *out,
                         const common::vector<MachoExport> &exports)
{
    if (exports.empty())
        return;
    Trie trie(exports);
    trie.build();
    trie.append(out);
}

} // namespace ld
