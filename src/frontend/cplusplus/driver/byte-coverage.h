/* Physical bytes represented by the final parser tree and error anchors.
   Used only by -fcxx-sema2-byte-coverage. */
#pragma once
#include "frontend/cplusplus/parse.h"
#include "frontend/pp/physical-source.h"
#include "frontend/pp/pp.h"
#include <algorithm>
#include <stdio.h>
#include <string.h>

namespace cplusplus
{
/* Follow child links from the root. Speculative nodes and token ranges
   enclosing a recovery hole do not establish that a token was parsed. */
static void parsed_tokens(const SyntaxTree &tree, OwnedArray<uint8_t> &parsed)
{
    OwnedArray<NodeIndex> pending;
    if (tree.root)
        pending.append(tree.root);
    while (!pending.empty()) {
        NodeIndex index = pending.back();
        pending.resize(pending.size() - 1);
        const SyntaxNode &node = tree[index];
        if (node.kind == SyntaxKind::Unparsed ||
            node.kind == SyntaxKind::Erroneous)
            continue;
        for (uint32_t i = 0; i < node.child_count; ++i) {
            SyntaxChild child = tree.children(index)[i];
            if (child.is_token()) {
                if (child.index() < parsed.size())
                    parsed[child.index()] = 1;
            } else if (child)
                pending.append(child.node());
        }
    }
}

static void report_byte_coverage(int fd, const pp::Context *p,
                                 const SyntaxTree &tree,
                                 const DiagnosticConsumer &diagnostics,
                                 TokenStream::Coverage &coverage)
{
    auto &anchors = coverage.anchors;
    for (const DiagnosticMessage &m : diagnostics.messages)
        if (m.severity == DiagnosticSeverity::Error ||
            m.severity == DiagnosticSeverity::Fatal)
            anchors.append(m.location);
    if (!anchors.empty())
        std::sort(anchors.begin(), anchors.end(),
                  [](uint32_t a, uint32_t b) { return a < b; });

    OwnedArray<uint8_t> parsed;
    if (!coverage.pieces.empty()) {
        parsed.resize(coverage.pieces.back().token + 1);
        memset(parsed.data(), 0, parsed.size());
    }
    parsed_tokens(tree, parsed);

    enum : uint8_t { Active = 1, Parsed = 2, Error = 4 };
    struct Span {
        const lex::File *file;
        uint32_t first, end;
        uint8_t flags;
    };
    OwnedArray<Span> spans;
    uint32_t offset = 0;
    if (auto *main = pp::physical_source(p, pp::main_file_end(p), &offset);
        main && main->path)
        spans.append({main, 0, 0, 0});
    for (const auto &piece : coverage.pieces) {
        const auto *file = pp::physical_source(p, piece.location, &offset);
        if (!file || piece.extent > file->size - offset || !file->path ||
            file->path[0] == '<')
            continue;
        uint8_t flags = parsed[piece.token] ? Active | Parsed : Active;
        if (!anchors.empty()) {
            auto *at = std::lower_bound(anchors.begin(), anchors.end(),
                                        piece.location);
            if (at != anchors.end() && *at - piece.location < piece.extent)
                flags |= Error;
        }
        spans.append({file, offset, offset + piece.extent, flags});
    }
    if (spans.empty())
        return;
    std::sort(spans.begin(), spans.end(), [](const Span &a, const Span &b) {
        return strcmp(a.file->path, b.file->path) < 0;
    });
    /* A repeated include or split token can cover the same bytes more
       than once. Take the union separately for each category. */
    OwnedArray<uint8_t> bytes;
    for (size_t i = 0; i < spans.size();) {
        const auto *file = spans[i].file;
        bytes.resize(file->size);
        if (file->size)
            memset(bytes.data(), 0, file->size);
        do {
            const Span &s = spans[i++];
            for (uint32_t k = s.first; k < s.end && k < file->size; ++k)
                bytes[k] |= s.flags;
        } while (i < spans.size() && !strcmp(file->path, spans[i].file->path));
        uint32_t active = 0, represented = 0, errors = 0, uncovered = 0;
        for (uint8_t flags : bytes) {
            active += flags != 0;
            represented += (flags & Parsed) != 0;
            errors += (flags & Error) != 0;
            uncovered += flags == Active;
        }
        if (!strpbrk(file->path, "\t\r\n"))
            dprintf(fd, "sema2-bytes:\t%u\t%u\t%u\t%u\t%u\t%u\t%s\n",
                    file->size, active, represented, errors, uncovered,
                    file->size - active, file->path);
    }
}
} // namespace cplusplus
