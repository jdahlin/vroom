/*
 * tokens.cpp: the developer outputs of phases 4 to 7 (dump.h): preprocessed
 * (the C preprocessor's tokens) and parser-tokens.
 */
#include <stdlib.h>
#include <string.h>

#include "frontend/pp/cxx.h"

#include "../cplusplus-internal.h"
#include "dump.h"
#include "common/span.h"
#include "frontend/cplusplus/print.h"

namespace cplusplus
{

static void dump_escaped(common::Buffer *out, const char *s, size_t n)
{
    for (auto entry : common::vspan(s, n)) {
        auto c = static_cast<unsigned char>(entry);
        if (c == '\\' || c == '"') {
            common::buffer_string_append(out, "\\");
            common::buffer_append(out, &c, 1);
        } else if (c == '\n')
            common::buffer_string_append(out, "\\n");
        else if (c == '\t')
            common::buffer_string_append(out, "\\t");
        else if (c < 0x20 || c >= 0x7f) {
            /* three octal digits */
            common::buffer_string_append(out, "\\");
            for (int shift = 6; shift >= 0; shift -= 3) {
                const char digit = static_cast<char>('0' + (c >> shift & 7));
                common::buffer_append(out, &digit, 1);
            }
        } else
            common::buffer_append(out, &c, 1);
    }
}

void dump_token(common::Buffer *out, const char *name, const char *spelling,
                size_t n, SourcePosition p, Optional<const SourceFiles &> files,
                const PreprocessingToken &pp, bool raw,
                CheckedSpan<const unsigned char> physical)
{
    print(out, name, " '");
    dump_escaped(out, spelling, n);
    print(out, "'\tLoc=<", p.file_name, ":", p.line, ":", p.column);
    if (files && pp.expansion) {
        SourcePosition s = files->position(pp.location);
        print(out, " <Spelling=", s.file_name, ":", s.line, ":", s.column, ">");
    }
    common::buffer_string_append(out, ">");
    if (pp.at_start_of_line)
        common::buffer_string_append(out, " [StartOfLine]");
    if (pp.after_white_space && !raw)
        common::buffer_string_append(out, " [LeadingSpace]");
    if (pp.spelling_differs && !physical.empty()) {
        common::buffer_string_append(out, " [UnClean='");
        dump_escaped(out, chars_of(physical.data()), physical.size());
        common::buffer_string_append(out, "']");
    }
    common::buffer_string_append(out, "\n");
}

/* #embed's bytes ([ext.clang]): a scratch file named <embed> */
static bool dump_embedded(const SourceFiles &files, const PreprocessingToken &t)
{
    Optional<const SourceFiles::Entry &> e = files.find(t.location);
    return e && e->scratch && !strcmp(e->name.c_str(), "<embed>");
}

void dump_preprocessed(TokenStream &tokens, common::Buffer *out)
{
    /* the preprocessing tokens, a new line where a line started, a space
       where white space was (clang -E -P without its spacing heuristics) */
    bool first = true;
    for (;;) {
        pp::CxxToken t = tokens.next_preprocessing_token();

        if (t.token.kind == lex::LexTokenEof)
            break;
        if (!first && (t.token.flags & lex::LexTokenFlagLineStart))
            common::buffer_append(out, "\n", 1);
        else if (!first && (t.token.flags & lex::LexTokenFlagSpaceBefore))
            common::buffer_append(out, " ", 1);
        first = false;
        size_t length = t.token.len;
        if (t.token.flags & lex::LexTokenFlagSpliced) {
            /* the spelling without its line splices */
            OwnedArray<char> own;
            own.resize_zeroed(length);
            size_t kept = length;
            const char *text = pp::cxx_token_spell(&t, own.data(), &kept);
            common::buffer_append(out, text, kept);
        } else {
            common::buffer_append(out, t.token.s, length);
        }
    }
    if (!first)
        common::buffer_append(out, "\n", 1);
}

void dump_parser_tokens(const DumpRequest &r, SourceFiles &files,
                        TokenStream &tokens, DiagnosticConsumer &diagnostics,
                        common::Buffer *out)
{
    /* the same lines from the same tokens as tokens: how src/scripts/cxx-parse.py
       knows the token stream adds and loses nothing */
    const Lexer &l = files.phase7();
    if (r.phase4_diagnostics_only)
        diagnostics.suppressed++;
    OwnedBuffer spelling;
    for (TokenIndex i = 0;; i++) {
        const Token t = tokens[i];
        size_t count = 0;
        const PreprocessingToken *piece = tokens.pieces(i, &count);
        /* #embed's bytes: one line, as clang's annot_embed */
        if (dump_embedded(files, piece[0])) {
            while (dump_embedded(files, tokens.preprocessing(i + 1)))
                i++;
            common::buffer_string_append(out, "annot_embed ''\tLoc=<embed>\n");
            continue;
        }
        for (size_t k = 0; k < count; k++) {
            /* pieces() is the stream's own storage, which a later token may
               move: a copy */
            const PreprocessingToken p = tokens.pieces(i, &count)[k];
            const char *name = clang_token_name(l, t);
            if (count > 1)
                name = clang_token_name(l, p);
            spelling.clear();
            if (p.kind != PreprocessingTokenKind::EndOfFile)
                files.spelling(p, spelling.get());
            Optional<const SourceFiles::Entry &> e = files.find(p.location);
            SourceLocation place = p.location;
            CheckedSpan<const unsigned char> physical;
            if (p.expansion)
                place = p.expansion;
            else if (e)
                physical = {e->file.physical_characters + p.location - e->base,
                            p.extent};
            dump_token(out, name, spelling.data(), spelling.size(),
                       files.position(place), files, p, false, physical);
        }
        if (tokens.at_end(i))
            break;
    }
}

} // namespace cplusplus
