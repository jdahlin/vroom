/*
 * token-stream.cpp: translation phases 5 to 7 over the preprocessor, as the
 * indexed sequence of tokens the parser reads.
 *
 * [lex.phases]/1.5: "Each basic source character set member in a
 * character-literal or a string-literal, as well as each escape sequence and
 * universal-character-name in a character-literal or a non-raw string
 * literal, is converted to the corresponding member of the execution
 * character set".
 * [lex.phases]/1.6: "Adjacent string literal tokens are concatenated."
 * [lex.phases]/1.7: "White-space characters separating tokens are no longer
 * significant.  Each preprocessing token is converted into a token."
 *
 * The conversions themselves are the lexer's (lexer/token.cpp,
 * lexer/string-literal.cpp); this file is their order and the buffer.  Tokens
 * are made when first asked for, so what the parser does can still reach the
 * preprocessor before a later token is read.
 */
module;

#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <string_view>

module cplusplus;

import :internal;

extern "C++" {

namespace cplusplus
{

TokenStream::TokenStream(Preprocessor &pp) : pp(pp), files(pp.files)
{
}

LayoutPragmas TokenStream::layout_pragma_at(TokenIndex i)
{
    make_through(i);
    LayoutPragmas in_effect;
    for (size_t k = 0; k < layout_change_at.size() && layout_change_at[k] <= i;
         k++)
        in_effect = layout_change_to[k];
    return in_effect;
}

uint32_t TokenStream::target_pragma_at(TokenIndex i)
{
    make_through(i);
    uint32_t in_effect = 0;
    for (size_t k = 0; k < target_change_at.size() && target_change_at[k] <= i;
         k++)
        in_effect = target_change_to[k];
    return in_effect;
}

PragmaVisibility TokenStream::visibility_pragma_at(TokenIndex i)
{
    make_through(i);
    /* (a library's headers have hundreds of regions: halved) */
    size_t low = 0;
    size_t high = visibility_change_at.size();
    while (low < high) {
        size_t middle = (low + high) / 2;
        if (visibility_change_at[middle] <= i)
            low = middle + 1;
        else
            high = middle;
    }
    if (!low)
        return PragmaVisibility::None;
    VisibilityPragma in_effect = visibility_change_to[low - 1];
    if (in_effect.value == PragmaVisibility::None)
        return PragmaVisibility::None;
    TokenIndex begins = visibility_pushed_at[in_effect.push - 1];
    for (const AttributedNamespace &n : attributed_namespaces)
        if (n.first <= i && i < n.end && begins <= n.first)
            return PragmaVisibility::None;
    return in_effect.value;
}

void TokenStream::attributed_namespace(TokenIndex first, TokenIndex end)
{
    attributed_namespaces.append({.first = first, .end = end});
}

size_t TokenStream::symbol_pragmas_before(TokenIndex i)
{
    make_through(i);
    size_t count = 0;
    while (count < symbol_pragma_at.size() && symbol_pragma_at[count] <= i)
        count++;
    return count;
}

SourceFiles::FloatingRoundingMode TokenStream::floating_pragma_at(TokenIndex i)
{
    make_through(i);
    SourceFiles::FloatingRoundingMode in_effect =
        SourceFiles::FloatingRoundingMode::Default;
    for (size_t k = 0;
         k < floating_change_at.size() && floating_change_at[k] <= i; k++)
        in_effect = floating_change_to[k];
    return in_effect;
}

SourceFiles::Contraction TokenStream::contraction_at(TokenIndex i)
{
    make_through(i);
    for (uint32_t k = contraction_changes.size(); k-- > 0;) {
        ContractionChange &change = contraction_changes[k];
        if (change.at > i)
            continue;
        /* (to the '}' of the block it is in, looked for once) */
        while (!change.ended && change.read <= i) {
            const PreprocessingOpOrPunc what = tokens[change.read].op_or_punc;
            if (what == PreprocessingOpOrPunc::LeftBrace)
                change.open++;
            else if (what == PreprocessingOpOrPunc::RightBrace &&
                     !change.open--)
                change.ended = true;
            if (!change.ended)
                change.read = TokenIndex{change.read.index() + 1};
        }
        if (!change.ended || i < change.read)
            return change.to;
    }
    return SourceFiles::Contraction::Default;
}

void TokenStream::resume()
{
    make_through(TokenIndex{UINT32_MAX - 1});
    if (!kept.empty() && kept.back().at.index() == tokens.size() - 1) {
        preprocessing_tokens.resize(kept.back().first);
        c_piece_end.resize(kept.back().first);
        kept.resize(kept.size() - 1);
    }
    tokens.truncate(tokens.size() - 1);
    /* the end's spelling goes with it: the next token is in its place */
    c_token_end.resize(c_token_end.size() - 1);
    /* (a prefix of no tokens leaves nothing) */
    size_t bytes = 0;

    if (!c_token_end.empty())
        bytes = c_token_end.back();
    c_spellings.resize(bytes);
    if (!expansion_runs.empty() &&
        expansion_runs.back().first.index() == tokens.size())
        expansion_runs.resize(expansion_runs.size() - 1);
    last_expansion = 0;
    if (!expansion_runs.empty())
        last_expansion = expansion_runs.back().expansion;
    complete = false;
}

/* the next token, the pragmas before it acted on.  (OPTIMIZATION: into the
   caller's place: a copy of a token just written, its fields read two at a
   time, waits for their stores) */
void TokenStream::read_c(pp::CxxToken &t)
{
    if (!embedded_bytes.empty()) [[unlikely]] {
        t = {};
        t.token = pp::embed_token(embedded_bytes.data(), next_embedded++,
                                  embedded_at);
        t.expansion = t.expansion_end = embedded_at;
        if (next_embedded == 2 * uint64_t{embedded_bytes.size()} - 1)
            embedded_bytes.clear();
        return;
    }
    if (c_has_ahead) {
        c_has_ahead = false;
        t = c_ahead;
        return;
    }
    t = {};
    for (;;) {
        pp::cxx_token_next(&*c_source, &t);
        if (t.token.kind != pp::PpTokenKindDirectiveLine)
            return;
        size_t length = 0;
        const char *text = pp::cxx_pragma_text(&t, &length);
        if (text) {
            /* (a directive's text is the source's, at t's location; a
               _Pragma's is made, and placed at it) */
            bool exact = (t.token.flags & pp::PpTokenFlagSourceText) != 0;
            uint32_t offset = 0;

            if (exact)
                offset = static_cast<uint32_t>(text - t.token.s);
            pp.pragma_text(text, length, t.token.loc + offset, exact);
            pragma_ran = true;
        }
    }
}

/* OPTIMIZATION: names and punctuators are a few bytes: copied without the call
   of memcpy, eight bytes that may overlap at a time */
static inline void copy_short(char *to, const char *from, size_t n)
{
    if (n > 16) {
        memcpy(to, from, n);
    } else if (n >= 8) {
        memcpy(to, from, 8);
        memcpy(to + n - 8, from + n - 8, 8);
    } else if (n >= 4) {
        memcpy(to, from, 4);
        memcpy(to + n - 4, from + n - 4, 4);
    } else {
        for (size_t i = 0; i < n; i++)
            to[i] = from[i];
    }
}

void TokenStream::add_c_spelling(const pp::CxxToken *pieces, size_t count)
{
    /* OPTIMIZATION: nearly every token is one piece, spelled as written */
    const pp::Ptok &only = pieces[0].token;
    if (count == 1 && only.kind != lex::LexTokenEof &&
        !(only.flags & lex::LexTokenFlagSpliced)) [[likely]] {
        copy_short(c_spellings.extend(only.len), only.s, only.len);
        c_token_end.append(c_spellings.size());
        return;
    }
    for (size_t k = 0; k < count; k++) {
        if (k)
            c_spellings.append(' ');
        if (pieces[k].token.kind != lex::LexTokenEof) {
            /* (spelled in place: never longer than it is written) */
            uint32_t before = c_spellings.size();
            size_t length = 0;
            char *at = c_spellings.extend(pieces[k].token.len);
            const char *s = pp::cxx_token_spell(&pieces[k], at, &length);
            if (s != at)
                memcpy(at, s, length);
            c_spellings.truncate(before + length);
        }
        if (count > 1)
            c_piece_end.append(c_spellings.size());
    }
    c_token_end.append(c_spellings.size());
}

void TokenStream::piece_spelling(TokenIndex i, size_t k, common::Buffer *out)
{
    CheckedSpan<const char> whole = kept_spelling(i);
    if (i.index() >= tokens.size())
        i = TokenIndex{(tokens.size() - 1)};
    auto several = kept_of(i);
    if (several.empty()) {
        common::buffer_append(out, whole.data(), whole.size());
        return;
    }
    size_t piece = several[0].first + k;
    auto begin = static_cast<size_t>(whole.data() - c_spellings.data());
    if (k) /* (a later piece of a token follows a space) */
        begin = c_piece_end[piece - 1] + 1;
    common::buffer_append(out, c_spellings.data() + begin,
                          c_piece_end[piece] - begin);
}

/* the pragmas that ran before the token to be appended */
void TokenStream::note_pragma_changes()
{
    pragma_ran = false;
    pp.diagnostics.stamp_mapping_events(tokens.size());
    if (!(files.layout_pragma == layout_pragma_before)) {
        /* a layout pragma ran before this token */
        layout_pragma_before = files.layout_pragma;
        layout_change_at.append(TokenIndex{tokens.size()});
        layout_change_to.append(layout_pragma_before);
    }
    if (files.floating_point_pragma != floating_pragma_before) {
        floating_pragma_before = files.floating_point_pragma;
        floating_change_at.append(TokenIndex{tokens.size()});
        floating_change_to.append(floating_pragma_before);
    }
    if (files.contraction_pragmas != contraction_pragmas_before) {
        contraction_pragmas_before = files.contraction_pragmas;
        TokenIndex next{tokens.size()};
        contraction_changes.append(
            {.at = next, .to = files.contraction_pragma, .read = next});
    }
    if (files.target_pragma != target_pragma_before) {
        target_pragma_before = files.target_pragma;
        target_change_at.append(TokenIndex{tokens.size()});
        target_change_to.append(target_pragma_before);
    }
    while (visibility_pushed_at.size() < files.visibility_pushes)
        visibility_pushed_at.append(TokenIndex{tokens.size()});
    if (files.visibility_pragma.push != visibility_push_before) {
        visibility_push_before = files.visibility_pragma.push;
        visibility_change_at.append(TokenIndex{tokens.size()});
        visibility_change_to.append(files.visibility_pragma);
    }
    while (symbol_pragma_at.size() < files.symbol_pragmas.size())
        symbol_pragma_at.append(TokenIndex{tokens.size()});
}

/* OPTIMIZATION: the next token, where it is a name, a keyword or a punctuator
   that stands in a file as it is: most are, and none of what make_more_c does
   for the others concerns them */
bool TokenStream::add_file_token()
{
    if (c_has_ahead || pragma_ran || !embedded_bytes.empty() ||
        (follows_modules && modules.in_declaration()))
        return false;
    pp::CxxFileToken next = pp::cxx_file_token(&*c_source);
    if (!next.token)
        return false;
    Token made = files.convert_plain(next);
    if (made.kind == TokenKind::EndOfFile ||
        (made.kind == TokenKind::Keyword && is_revertible(made.keyword)))
        return false;
    pp::cxx_file_token_take(&*c_source);
    if (next.token->kind == lex::LexTokenLeftParen &&
        pp::location_is_in_system_header(&*c_source, next.location))
        system_spelled.append(TokenIndex{tokens.size()});
    size_t length = next.token->len;
    char *to = c_spellings.extend(length);
    copy_short(to, next.spelling, length);
    c_token_end.append(c_spellings.size());
    tokens.append(made);
    note_expansion(0, 0);
    return true;
}

/* whether what comes after the last token, up to `next`, is one or more whole
   initializer-clauses of a braced-init-list: a '{' or ',' is before it, a ','
   or '}' after it, and the innermost bracket around it is a brace */
bool TokenStream::is_clause_of_braces(const pp::CxxToken &next) const
{
    if (next.token.kind != lex::LexTokenComma &&
        next.token.kind != lex::LexTokenRightBrace)
        return false;
    unsigned depth = 0;
    for (uint32_t i = tokens.size(); i-- > 0;) {
        const Token &t = tokens[TokenIndex{i}];
        if (t.kind != TokenKind::OperatorOrPunctuator) {
            if (i + 1 == tokens.size())
                return false;
            continue;
        }
        switch (t.op_or_punc) {
        case PreprocessingOpOrPunc::RightBrace:
        case PreprocessingOpOrPunc::RightParenthesis:
        case PreprocessingOpOrPunc::RightBracket:
            depth++;
            break;
        case PreprocessingOpOrPunc::LeftBrace:
            if (!depth)
                return true;
            depth--;
            break;
        case PreprocessingOpOrPunc::LeftParenthesis:
        case PreprocessingOpOrPunc::LeftBracket:
            if (!depth)
                return false;
            depth--;
            break;
        case PreprocessingOpOrPunc::Less: /* (template arguments, maybe) */
        case PreprocessingOpOrPunc::Semicolon:
            if (!depth)
                return false;
            break;
        case PreprocessingOpOrPunc::Comma:
            break;
        default:
            if (i + 1 == tokens.size())
                return false;
        }
        if (depth && i + 1 == tokens.size())
            return false;
    }
    return false;
}

/* OPTIMIZATION: #embed's bytes are one token where they are clauses of a
   braced-init-list, which is what they are for; elsewhere the tokens that
   P1967R14 (C++26) says */
void TokenStream::add_embedded(const pp::CxxToken &run)
{
    pp::Ptok bytes = run.token;
    uint32_t expansion = run.expansion, end = run.expansion_end;
    pp::CxxToken next = {};

    read_c(next);
    c_ahead = next;
    c_has_ahead = true;
    if (!is_clause_of_braces(next)) {
        embedded_bytes.resize(bytes.len);
        memcpy(embedded_bytes.data(), bytes.s, bytes.len);
        next_embedded = 0;
        embedded_at = bytes.loc;
        return;
    }
    memcpy(c_spellings.extend(bytes.len), bytes.s, bytes.len);
    c_token_end.append(c_spellings.size());
    tokens.append(files.convert_embedded(bytes));
    note_expansion(expansion, end);
}

void TokenStream::make_more_c(TokenIndex i)
{
    OwnedArray<pp::CxxToken> &pieces = c_pieces;

    while (!complete && tokens.size() <= i.index()) {
        pieces.clear();
        /* (nothing before this token refers to the preprocessor's temporary
           text any more: it may be emptied here, and only here) */
        pp::temporary_hold(&*c_source, 0);
        read_c(*pieces.extend(1));
        pp::temporary_hold(&*c_source, 1); /* this step's spellings stay */
        if (pragma_ran) [[unlikely]]
            note_pragma_changes();
        uint8_t kind = pieces[0].token.kind;
        if (kind == pp::PpTokenKindEmbedRun) [[unlikely]] {
            add_embedded(pieces[0]);
            continue;
        }
        /* (what a diagnostic asks spelled_in_system_header of) */
        if (kind == lex::LexTokenLeftParen ||
            (kind == lex::LexTokenIdentifier && pieces[0].expansion &&
             pieces[0].token.len == strlen("register") &&
             memcmp(pieces[0].token.s, "register", strlen("register")) == 0)) {
            uint32_t spelled =
                pp::cxx_spelling_location(&*c_source, &pieces[0]);
            if (spelled &&
                pp::location_is_in_system_header(&*c_source, spelled))
                system_spelled.append(TokenIndex{tokens.size()});
        }
        if (pieces[0].expansion)
            note_argument(pieces[0]);
        /* OPTIMIZATION: most tokens are names, keywords and punctuators, one
           piece each, which none of what follows concerns */
        if (!(follows_modules && modules.follows(pieces[0]))) {
            Token plain = files.convert_plain(pieces[0]);
            if (plain.kind != TokenKind::EndOfFile &&
                !(plain.kind == TokenKind::Keyword &&
                  is_revertible(plain.keyword))) {
                add_c_spelling(pieces.data(), 1);
                tokens.append(plain);
                note_expansion(pieces[0].expansion, pieces[0].expansion_end);
                continue;
            }
        }
        if (kind >= lex::LexTokenString && kind <= lex::LexTokenUtf32String) {
            /* [lex.phases]/1.6 */
            for (;;) {
                pp::CxxToken next = {};
                read_c(next);
                if (next.token.kind < lex::LexTokenString ||
                    next.token.kind > lex::LexTokenUtf32String) {
                    c_ahead = next;
                    c_has_ahead = true;
                    break;
                }
                pieces.append(next);
            }
        }
        add_c_spelling(pieces.data(), pieces.size());
        /* (a number that is none may be nobody's: diagnose_number) */
        size_t issued = files.diagnostics.messages.size();
        tokens.append(Token());
        Token &made = tokens.back();
        files.convert_into(made, pieces.data(), pieces.size());
        if (made.kind == TokenKind::Invalid && kind == lex::LexTokenNumber)
            files.diagnostics.discard_since(issued);
        note_expansion(pieces[0].expansion, pieces[0].expansion_end);
        if (pieces.size() > 1) {
            /* pieces() counts them; their text is piece_spelling's */
            PreprocessingToken piece = rebuild(TokenIndex{tokens.size() - 1});
            made.kept = true;
            kept.append({.at = TokenIndex{(tokens.size() - 1)},
                         .first = preprocessing_tokens.size(),
                         .count = pieces.size()});
            for (size_t k = 0; k < pieces.size(); k++)
                preprocessing_tokens.append(piece);
        }
        if (made.kind == TokenKind::Keyword && is_revertible(made.keyword)) {
            /* [ext:clang_type_trait_names] */
            read_c(c_ahead);
            c_has_ahead = true;
            if (c_ahead.token.kind != lex::LexTokenLeftParen)
                made.kind = TokenKind::Identifier;
        }
        if (kind == lex::LexTokenEof) {
            if (modules.in_imported_unit()) {
                /* the source goes on after the import */
                unit_ends++;
                modules.leave(*c_source);
            } else {
                complete = true;
            }
        } else if (modules.follows(pieces[0]) && follows_modules) [[unlikely]] {
            uint32_t index = tokens.size() - 1;
            bool after_export = false;
            if (index) {
                CheckedSpan<const char> before =
                    kept_spelling(TokenIndex{index - 1});
                after_export =
                    std::string_view(before.data(), before.size()) == "export";
            }
            modules.follow(*c_source, pieces[0], index, after_export);
        }
    }
    pp::temporary_hold(&*c_source, 0);
}

void TokenStream::make_more(TokenIndex i)
{
    if (add_file_token() && tokens.size() > i.index()) [[likely]]
        return;
    make_more_c(i);
}

TokenIndex TokenStream::next_of(TokenIndex i, OperatorSet any)
{
    for (;; i++) {
        make_through(i);
        const Token *made = tokens.data();
        const uint32_t count = tokens.size();
        uint32_t k = i.index();
        while (k < count && made[k].kind != TokenKind::EndOfFile &&
               !(any >> static_cast<unsigned>(made[k].op_or_punc) & 1))
            k++;
        i = TokenIndex{k};
        if (k < count) {
            if (made[k].kind == TokenKind::OperatorOrPunctuator || at_end(i))
                return i;
        } else if (complete) {
            return i;
        } else {
            i = TokenIndex{k - 1};
        }
    }
}

const Token &TokenStream::made_through(TokenIndex i)
{
    make_through(i);
    if (i.index() < tokens.size())
        return tokens[i];
    return tokens.back();
}

CheckedSpan<const TokenStream::KeptPieces>
TokenStream::kept_of(TokenIndex i) const
{
    if (!tokens[i].kept)
        return {};
    size_t low = 0, high = kept.size();
    while (low < high) {
        size_t middle = low + (high - low) / 2;
        if (kept[middle].at < i)
            low = middle + 1;
        else
            high = middle;
    }
    if (low < kept.size() && kept[low].at == i)
        return {&kept[low], 1};
    return {};
}

const PreprocessingToken *TokenStream::pieces(TokenIndex i, size_t *count,
                                              bool with_expansion)
{
    make_through(i);
    if (i.index() >= tokens.size())
        i = TokenIndex{(tokens.size() - 1)};
    if (auto k = kept_of(i); !k.empty()) {
        *count = k[0].count;
        return preprocessing_tokens.data() + k[0].first;
    }
    *count = 1;
    PreprocessingToken &own = rebuilt[next_rebuilt++ % 4];
    own = rebuild(i, with_expansion);
    return &own;
}

PreprocessingToken TokenStream::rebuild(TokenIndex i, bool with_expansion)
{
    const Token &t = tokens[i];
    PreprocessingToken p;
    p.kind = t.preprocessing_kind;
    p.at_start_of_line = t.at_start_of_line;
    p.after_white_space = t.after_white_space;
    p.spelling_differs = t.spelling_differs;
    p.raw = t.raw;
    p.prefix = t.prefix;
    if (p.kind == PreprocessingTokenKind::PreprocessingOpOrPunc)
        p.op_or_punc = t.op_or_punc;
    p.location = t.location;
    p.extent = t.extent;
    if (auto k = kept_of(i); !k.empty())
        p.extent = preprocessing_tokens[k[0].first].extent;
    if (with_expansion)
        p.expansion = expansion(i);
    if (p.kind == PreprocessingTokenKind::Identifier ||
        p.kind == PreprocessingTokenKind::ModuleKeyword ||
        p.kind == PreprocessingTokenKind::ImportKeyword) {
        if (t.kind == TokenKind::Identifier)
            p.identifier = t.identifier;
    } else if (t.literal == LiteralKind::UserDefinedLiteral)
        p.ud_suffix_offset = files.value_of(t).ud_suffix_offset;
    return p;
}

PreprocessingToken TokenStream::preprocessing(TokenIndex i)
{
    make_through(i);
    if (i.index() >= tokens.size())
        i = TokenIndex{(tokens.size() - 1)};
    return rebuild(i);
}

bool TokenStream::in_order(const OwnedArray<TokenIndex> &listed,
                           TokenIndex i) const
{
    size_t first = 0, last = listed.size();
    while (first < last) {
        size_t middle = first + (last - first) / 2;
        if (listed[middle] < i)
            first = middle + 1;
        else
            last = middle;
    }
    return first < listed.size() && listed[first] == i;
}

/* the token about to be appended, of a macro's invocation: at the macro's
   name, or where it is written among the arguments (as clang) */
void TokenStream::note_argument(pp::CxxToken &t)
{
    t.token.loc = t.expansion;
    /* (an invocation's tokens come one after another) */
    if (t.expansion != last_invocation.at)
        last_invocation = {.at = t.expansion,
                           .in_system_header =
                               files.in_system_header(t.expansion)};
    if (last_invocation.in_system_header)
        return;
    /* (an argument is written after the macro's name, in its file) */
    uint32_t spelled = pp::cxx_spelling_location(&*c_source, &t);
    if (spelled > t.expansion &&
        pp::locations_share_file(&*c_source, spelled, t.expansion)) {
        argument_tokens.append(TokenIndex{tokens.size()});
        t.token.loc = spelled;
    }
}

bool TokenStream::spelled_in_system_header(TokenIndex i)
{
    make_through(i);
    if (c_source)
        return in_order(system_spelled, i);
    return files.in_system_header((*this)[i].location);
}

bool TokenStream::in_macro_body(TokenIndex i)
{
    return expansion(i) && !in_order(argument_tokens, i);
}

Optional<const TokenStream::ExpansionRun &>
TokenStream::expansion_run(TokenIndex i)
{
    make_through(i);
    if (i.index() >= tokens.size())
        i = TokenIndex{(tokens.size() - 1)};
    size_t runs = expansion_runs.size();
    if (!runs || i < expansion_runs[0].first)
        return none_value;
    size_t k = last_run;
    if (k < runs && expansion_runs[k].first <= i &&
        (k + 1 == runs || i < expansion_runs[k + 1].first))
        return expansion_runs[k];
    size_t low = 0, high = runs;
    while (low < high) {
        size_t middle = low + (high - low) / 2;
        if (expansion_runs[middle].first <= i)
            low = middle + 1;
        else
            high = middle;
    }
    last_run = low - 1;
    return expansion_runs[low - 1];
}

SourceLocation TokenStream::expansion(TokenIndex i)
{
    auto run = expansion_run(i);
    return run ? run->expansion : 0;
}

SourceLocation TokenStream::invocation_end(TokenIndex i)
{
    auto run = expansion_run(i);
    return run && run->end ? run->end : location(i);
}

SourceLocation TokenStream::location(TokenIndex i)
{
    /* (an argument's is where it is written) */
    SourceLocation invocation = expansion(i);
    if (invocation && !in_order(argument_tokens, i))
        return invocation;
    const Token &t = (*this)[i];
    /* the end has no place of its own: the last token's */
    if (t.kind == TokenKind::EndOfFile && tokens.size() > 1)
        return location(TokenIndex{(tokens.size() - 2)});
    return t.location;
}

SourcePosition TokenStream::position(TokenIndex i)
{
    return files.position(location(i));
}

CheckedSpan<const char> TokenStream::kept_spelling(TokenIndex i)
{
    make_through(i);
    size_t at = i.index();
    if (at >= tokens.size())
        at = tokens.size() - 1;
    size_t begin = 0;
    if (at)
        begin = c_token_end[at - 1];
    return {c_spellings.data() + begin, c_token_end[at] - begin};
}

size_t TokenStream::spelling(TokenIndex i, common::Buffer *out)
{
    CheckedSpan<const char> characters = kept_spelling(i);
    common::buffer_append(out, characters.data(), characters.size());
    return characters.size();
}

bool TokenStream::diagnose_number(TokenIndex i)
{
    const Token &t = (*this)[i];
    if (t.kind != TokenKind::Invalid ||
        t.preprocessing_kind != PreprocessingTokenKind::PpNumber)
        return false;
    OwnedBuffer text;
    size_t n = spelling(i, text.get());
    common::buffer_append(text.get(), "", 1);
    lex::NumberSpelling number;
    lex::LiteralFindings findings;
    if (lex::read_number(text.data(), n, literal_dialect(files.behavior),
                         number, findings))
        return false;
    /* (the place of a macro's token is the invocation) */
    if (expansion(i))
        for (uint32_t k = 0; k < findings.count; k++)
            findings.list[k].at = 0;
    files.report(findings, location(i));
    return true;
}

bool TokenStream::spells(TokenIndex i, const char *text)
{
    CheckedSpan<const char> characters = kept_spelling(i);
    return characters.size() == strlen(text) &&
           !memcmp(characters.data(), text, characters.size());
}

bool TokenStream::same_spelling(TokenIndex a, TokenIndex b)
{
    CheckedSpan<const char> x = kept_spelling(a), y = kept_spelling(b);
    return x.size() == y.size() && !memcmp(x.data(), y.data(), x.size());
}

uint32_t TokenStream::identifier(TokenIndex i)
{
    const Token &t = (*this)[i];
    if (i.index() >= tokens.size())
        return 0;
    /* a frozen token cannot be marked named: of the names given since the
       freeze, one may be its own, so only those are searched for it */
    size_t searched_from = named.size();
    if (t.named)
        searched_from = 0;
    else if (i.index() < frozen_tokens)
        searched_from = frozen_named;
    for (size_t k = named.size(); k-- > searched_from;)
        if (named[k].at == i)
            return named[k].name;
    if (t.kind != TokenKind::Identifier)
        return 0;
    /* (an identifier has no ud-suffix: the union holds its number) */
    if (t.identifier)
        return t.identifier;
    Token &own = tokens[i];
    OwnedBuffer text;
    spelling(i, text.get());
    own.identifier =
        files.identifiers.intern_written(text.data(), text.size()) + 1;
    return own.identifier;
}

void TokenStream::name_token(TokenIndex i, uint32_t id)
{
    if (i.index() >= tokens.size())
        return;
    if (!frozen_tokens || i.index() >= frozen_tokens)
        tokens[i].named = true;
    named.append({.at = i, .name = id});
}

bool TokenStream::read_as_scope(TokenIndex i)
{
    if (i.index() >= tokens.size() || i.index() < frozen_tokens)
        return false;
    tokens[i].op_or_punc = PreprocessingOpOrPunc::ColonColon;
    return true;
}

void TokenStream::freeze(bool protect)
{
    for (uint32_t k = 0; k < tokens.size(); k++) {
        TokenIndex i{k};
        if (tokens[i].kind == TokenKind::Identifier && !tokens[i].identifier)
            tokens[i].identifier = pp.identifier(rebuild(i, false)) + 1;
    }
    frozen_tokens = tokens.size();
    frozen_named = named.size();
    if (protect)
        tokens.protect_read_only();
}

// TODO: #2061 nothing calls this
void TokenStream::share_from(const TokenStream &base)
{
    tokens.share_base(base.tokens);
    pragma_ran = true;
    revertible_keywords.clone_from(base.revertible_keywords);
    layout_change_at.clone_from(base.layout_change_at);
    layout_change_to.clone_from(base.layout_change_to);
    layout_pragma_before = base.layout_pragma_before;
    target_change_at.clone_from(base.target_change_at);
    target_change_to.clone_from(base.target_change_to);
    target_pragma_before = base.target_pragma_before;
    visibility_change_at.clone_from(base.visibility_change_at);
    visibility_change_to.clone_from(base.visibility_change_to);
    visibility_push_before = base.visibility_push_before;
    visibility_pushed_at.clone_from(base.visibility_pushed_at);
    attributed_namespaces.clone_from(base.attributed_namespaces);
    symbol_pragma_at.clone_from(base.symbol_pragma_at);
    floating_change_at.clone_from(base.floating_change_at);
    floating_change_to.clone_from(base.floating_change_to);
    floating_pragma_before = base.floating_pragma_before;
    contraction_changes.clone_from(base.contraction_changes);
    contraction_pragmas_before = base.contraction_pragmas_before;
    system_spelled.clone_from(base.system_spelled);
    argument_tokens.clone_from(base.argument_tokens);
    c_spellings.clone_from(base.c_spellings);
    c_piece_end.clone_from(base.c_piece_end);
    c_token_end.clone_from(base.c_token_end);
    c_ahead = base.c_ahead;
    c_has_ahead = base.c_has_ahead;
    kept.clone_from(base.kept);
    preprocessing_tokens.clone_from(base.preprocessing_tokens);
    named.clone_from(base.named);
    expansion_runs.clone_from(base.expansion_runs);
    last_expansion = base.last_expansion;
    rebuilt = base.rebuilt;
    next_rebuilt = base.next_rebuilt;
    last_run = base.last_run;
    complete = base.complete;
    frozen_tokens = base.tokens.size();
    frozen_named = base.named.size();
}

} // namespace cplusplus

} // extern "C++"
