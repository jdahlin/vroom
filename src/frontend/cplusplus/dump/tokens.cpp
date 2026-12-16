/*
 * tokens.cpp: the developer outputs of phases 1 to 7 (dump.h):
 * raw-tokens, definitions, preprocessed, tokens, literal-claims and
 * parser-tokens, which print what clang -cc1 prints for the same file so
 * that src/scripts/cxx-lex.py, cxx-pp.py and cxx-parse.py can compare the two.
 */
#include <string.h>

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
        else if (c < 0x20 || c >= 0x7f)
            common::buffer_format_append(out, "\\%03o", c);
        else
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

/*
 * A literal's type and value as static_asserts clang can check:
 *   _Static_assert(__is_same(__decltype(LIT), T), "");
 *   _Static_assert(LIT == (T)V, "");       integer and character literals
 *   _Static_assert(LIT[k] == (T)V_k, "");  each code unit of a string literal
 * with #line so that a failed claim names the literal's place (clang's
 * spellings, which every edition has).
 */
static void dump_literal_claim(common::Buffer *out, const Lexer &l,
                               const Token &t, const char *spelling, size_t n,
                               SourcePosition p)
{
    if (t.kind != TokenKind::Literal || !t.value_known ||
        t.literal == LiteralKind::UserDefinedLiteral ||
        t.type == FundamentalType::BitPreciseInt ||
        t.type == FundamentalType::UnsignedBitPreciseInt)
        return;
    const char *type = fundamental_type_name(t.type);
    const LiteralValue &v = l.value_of(t);
    print(out, "#line ", p.line, " \"", p.file_name, "\"\n");
    if (t.literal == LiteralKind::FloatingPointLiteral) {
        /* the bits of the value: __builtin_bit_cast to an unsigned integer
           of the format's width */
        const char *bits = "unsigned __int128";
        if (t.type == FundamentalType::Float16)
            bits = "unsigned short";
        else if (t.type == FundamentalType::Float)
            bits = "unsigned int";
        else if (t.type == FundamentalType::Double)
            bits = "unsigned long long";
        common::buffer_format_append(
            out,
            "_Static_assert(__is_same(__decltype(%.*s), %s), \"\"); "
            "_Static_assert(__builtin_bit_cast(%s, %.*s) == "
            "(((unsigned __int128)0x%llxull << 64) | 0x%llxull), \"\");\n",
            static_cast<int>(n), spelling, type, bits, static_cast<int>(n),
            spelling, static_cast<unsigned long long>(v.floating_bits_high),
            static_cast<unsigned long long>(v.floating_bits_low));
        return;
    }
    if (t.literal == LiteralKind::StringLiteral) {
        print(out, "_Static_assert(__is_same(__decltype(",
              Text{.data = spelling, .length = n}, "), const ", type, "(&)[",
              v.string_length + 1, "]), \"\");");
        for (uint32_t k = 0; k < v.string_length && k < 64; k++)
            common::buffer_format_append(
                out, " _Static_assert(%.*s[%u] == (%s)0x%xu, \"\");",
                static_cast<int>(n), spelling, k, type,
                l.string_code_units()[v.string_offset + k]);
        common::buffer_string_append(out, "\n");
        return;
    }
    common::buffer_format_append(
        out,
        "_Static_assert(__is_same(__decltype(%.*s), %s), \"\"); "
        "_Static_assert(%.*s == (%s)0x%llxull, \"\");\n",
        static_cast<int>(n), spelling, type, static_cast<int>(n), spelling,
        type, static_cast<unsigned long long>(v.value));
}

static bool dump_is_string(const PreprocessingToken &pp)
{
    return pp.kind == PreprocessingTokenKind::StringLiteral ||
           pp.kind == PreprocessingTokenKind::UserDefinedStringLiteral;
}

bool dump_raw_tokens(const char *path,
                     const ImplementationDefinedBehavior &behavior,
                     DiagnosticConsumer &diagnostics, common::Buffer *out,
                     common::Buffer *messages)
{
    SourceFile file;
    if (!file.open(path))
        return false;
    diagnostics.file = file;
    LexerOptions options;
    options.retain_white_space = options.retain_comments = true;
    Lexer l(file, behavior, diagnostics, options);
    OwnedBuffer spelling;
    for (PreprocessingToken pp = l.next();
         pp.kind != PreprocessingTokenKind::EndOfFile; pp = l.next()) {
        spelling.clear();
        l.spelling(pp, spelling.get());
        dump_token(out, clang_token_name(l, pp), spelling.data(),
                   spelling.size(), file.position(pp.location), {}, pp, true,
                   {file.physical_characters + pp.location, pp.extent});
    }
    /* the diagnostics are rendered while the file is open */
    for (const DiagnosticMessage &m : diagnostics.messages)
        diagnostics.render(m, messages);
    diagnostics.file = none_value;
    return true;
}

/* #embed's bytes ([ext.clang]): a scratch file named <embed> */
static bool dump_embedded(const SourceFiles &files, const PreprocessingToken &t)
{
    Optional<const SourceFiles::Entry &> e = files.find(t.location);
    return e && e->scratch && !strcmp(e->name.c_str(), "<embed>");
}

void dump_preprocessing(const DumpRequest &r, SourceFiles &files,
                        Preprocessor &pp, DiagnosticConsumer &diagnostics,
                        common::Buffer *out)
{
    OwnedArray<PreprocessingToken> tokens;
    for (;;) {
        PreprocessingToken t = pp.next();
        tokens.append(t);
        if (t.kind == PreprocessingTokenKind::EndOfFile)
            break;
    }
    if (r.has(DumpOutput::Definitions))
        pp.write_definitions(out);
    if (r.has(DumpOutput::Preprocessed)) {
        /* the preprocessing tokens, a new line where a line started, a
           space where white space was (clang -E -P without its spacing
           heuristics) */
        bool first = true;
        for (const PreprocessingToken &t : tokens) {
            if (t.kind == PreprocessingTokenKind::EndOfFile)
                break;
            if (!first && t.at_start_of_line)
                common::buffer_append(out, "\n", 1);
            else if (!first && t.after_white_space)
                common::buffer_append(out, " ", 1);
            first = false;
            files.spelling(t, out);
        }
        if (!first)
            common::buffer_append(out, "\n", 1);
    }
    bool dump_tokens = r.has(DumpOutput::Tokens);
    bool claims = r.has(DumpOutput::LiteralClaims);
    if (!dump_tokens && !claims)
        return;

    /* phases 5 to 7 */
    const Lexer &l = files.phase7();
    if (r.phase4_diagnostics_only)
        diagnostics.suppressed++;
    OwnedBuffer spelling;
    for (size_t i = 0; i < tokens.size(); i++) {
        const PreprocessingToken &p = tokens[i];
        /* #embed's bytes: one line, as clang's annot_embed */
        if (dump_tokens && dump_embedded(files, p)) {
            while (i + 1 < tokens.size() && dump_embedded(files, tokens[i + 1]))
                i++;
            common::buffer_string_append(out, "annot_embed ''\tLoc=<embed>\n");
            continue;
        }
        /* [lex.phases]/1.6: adjacent string literals become one token; each
           piece is still printed as clang prints it */
        size_t pieces = 1;
        Token t;
        if (dump_is_string(p)) {
            while (i + pieces < tokens.size() &&
                   dump_is_string(tokens[i + pieces]))
                pieces++;
            t = files.convert_string_literals(&tokens[i], pieces);
        } else
            t = files.convert(p);
        if (claims) {
            if (p.kind != PreprocessingTokenKind::EndOfFile) {
                /* the claim is about the concatenation, spelled as its
                   pieces */
                spelling.clear();
                for (size_t k = 0; k < pieces; k++) {
                    if (k)
                        common::buffer_append(spelling.get(), " ", 1);
                    files.spelling(tokens[i + k], spelling.get());
                }
                dump_literal_claim(out, l, t, spelling.data(), spelling.size(),
                                   files.position(p.location));
            }
            i += pieces - 1;
            continue;
        }
        for (size_t k = 0; k < pieces; k++) {
            const PreprocessingToken &piece = tokens[i + k];
            const char *name = clang_token_name(l, t);
            if (pieces > 1)
                name = clang_token_name(l, piece);
            spelling.clear();
            if (piece.kind != PreprocessingTokenKind::EndOfFile)
                files.spelling(piece, spelling.get());
            Optional<const SourceFiles::Entry &> e = files.find(piece.location);
            /* a replaced token is where its invocation is; its physical
               characters only when it is not */
            SourceLocation place = piece.location;
            CheckedSpan<const unsigned char> physical;
            if (piece.expansion)
                place = piece.expansion;
            else if (e)
                physical = {e->file.physical_characters + piece.location -
                                e->base,
                            piece.extent};
            dump_token(out, name, spelling.data(), spelling.size(),
                       files.position(place), files, piece, false, physical);
        }
        i += pieces - 1;
    }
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
