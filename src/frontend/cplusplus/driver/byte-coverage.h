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
                                 TokenStream &tokens)
{
    auto &coverage = *tokens.coverage;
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
        uint32_t first, end, token;
        uint8_t flags;
    };
    OwnedArray<Span> spans;
    uint32_t offset = 0;
    if (auto *main = pp::physical_source(p, pp::main_file_end(p), &offset);
        main && main->path)
        spans.append({main, 0, 0, 0, 0});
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
        spans.append({file, offset, offset + piece.extent, piece.token, flags});
    }
    if (spans.empty())
        return;
    std::sort(spans.begin(), spans.end(), [](const Span &a, const Span &b) {
        int order = strcmp(a.file->path, b.file->path);
        return order ? order < 0 : a.first < b.first;
    });
    /* A repeated include or split token can cover the same bytes more
       than once. Take the union separately for each category. */
    OwnedArray<uint8_t> bytes;
    for (size_t i = 0; i < spans.size();) {
        const auto *file = spans[i].file;
        bytes.resize(file->size);
        if (file->size)
            memset(bytes.data(), 0, file->size);
        size_t start = i;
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
        if (uncovered && !strpbrk(file->path, "\t\r\n")) {
            /* Attribute heads and builtins are more specific than the
               enclosing declaration's keyword. Never suggest arbitrary
               user names or literals. Keep error anchors as possible
               heads but charge only uncovered bytes. */
            const Span *head = nullptr;
            int priority = 0;
            size_t first = start;
            bool attribute = false;
            auto emit = [&](size_t end) {
                if (head) {
                    for (size_t j = first; j < end; ++j) {
                        const Span &part = spans[j];
                        if (part.first >= file->size ||
                            bytes[part.first] != Active ||
                            (j > first && part.first == spans[j - 1].first))
                            continue;
                        dprintf(fd, "sema2-gap:\t%.*s\t%u\t%u\t%u\t%s\n",
                                static_cast<int>(head->end - head->first),
                                file->src + head->first, head->first,
                                part.first, part.end, file->path);
                    }
                }
                head = nullptr;
                priority = 0;
                attribute = false;
                first = end;
            };
            for (size_t j = start; j < i; ++j) {
                const auto &part = spans[j];
                if (part.first == part.end || part.end > file->size ||
                    (j > start && part.first == spans[j - 1].first))
                    continue;
                if (bytes[part.first] & Parsed) {
                    emit(j);
                    first = j + 1;
                    continue;
                }
                const char *word = file->src + part.first;
                uint32_t n = part.end - part.first;
                auto is = [&](const char *name) {
                    return n == strlen(name) && !memcmp(word, name, n);
                };
                if (is(";")) {
                    emit(j + 1);
                    continue;
                }
                bool brackets =
                    is("[") &&
                    ((j > start && spans[j - 1].end == spans[j - 1].first + 1 &&
                      file->src[spans[j - 1].first] == '[') ||
                     (j + 1 < i && spans[j + 1].end == spans[j + 1].first + 1 &&
                      file->src[spans[j + 1].first] == '['));
                if (brackets || is("__attribute__") || is("__attribute") ||
                    is("__declspec")) {
                    if (head)
                        emit(j);
                    attribute = true;
                    continue;
                }
                auto kind = tokens[TokenIndex(part.token)].kind;
                if ((kind != TokenKind::Identifier &&
                     kind != TokenKind::Keyword) ||
                    n > 128 || memchr(word, '\t', n) || memchr(word, '\r', n) ||
                    memchr(word, '\n', n))
                    continue;
                bool qualifier =
                    j + 1 < i && spans[j + 1].end - spans[j + 1].first == 2 &&
                    !memcmp(file->src + spans[j + 1].first, "::", 2);
                if (qualifier)
                    continue;
                int score = attribute                                    ? 4
                            : n >= 10 && !memcmp(word, "__builtin_", 10) ? 3
                            : n > 2 && word[0] == '_' && word[1] == '_'  ? 2
                            : n > 1 && word[0] == '_' && word[1] >= 'A' &&
                                    word[1] <= 'Z'
                                ? 1
                                : 0;
                if (score > priority) {
                    head = &part;
                    priority = score;
                }
                attribute = false;
            }
            emit(i);
        }
        if (!strpbrk(file->path, "\t\r\n"))
            dprintf(fd, "sema2-bytes:\t%u\t%u\t%u\t%u\t%u\t%u\t%s\n",
                    file->size, active, represented, errors, uncovered,
                    file->size - active, file->path);
    }
}
} // namespace cplusplus
