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
#include <array>
#include "../cplusplus-internal.h"

namespace cplusplus
{

TokenStream::TokenStream(Preprocessor &pp) : pp(pp), files(pp.files)
{
}

uint8_t TokenStream::layout_pragma_at(TokenIndex i)
{
    make_through(i);
    uint8_t in_effect = 0;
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

void TokenStream::resume()
{
    make_through(TokenIndex{UINT32_MAX - 1});
    if (!kept.empty() && kept.back().at.index() == tokens.size() - 1) {
        preprocessing_tokens.resize(kept.back().first);
        kept.resize(kept.size() - 1);
    }
    tokens.truncate(tokens.size() - 1);
    /* the end's spelling goes with it: the next token is in its place */
    c_spelling_end.resize(c_spelling_end.size() - 1);
    if (!c_multi.empty() && c_multi.back().at.index() == tokens.size()) {
        c_multi_piece_end.resize(c_multi.back().first);
        c_multi.resize(c_multi.size() - 1);
    }
    /* (a prefix of no tokens leaves nothing) */
    size_t bytes = 0;
    if (!c_spelling_end.empty())
        bytes = c_spelling_end.back();
    c_spellings.resize(bytes);
    if (!expansion_runs.empty() &&
        expansion_runs.back().first.index() == tokens.size())
        expansion_runs.resize(expansion_runs.size() - 1);
    last_expansion = 0;
    if (!expansion_runs.empty())
        last_expansion = expansion_runs.back().expansion;
    complete = false;
}

/* the token's own fields are first's (token::take), its expansion the
   run's: rebuild() gives first back unless one of the others differs */
bool TokenStream::rebuilds_as(const PreprocessingToken &first,
                              const Token &t) const
{
    /* a length token::extent cannot hold is read from the kept one */
    if (first.not_replaceable || first.extent != t.extent)
        return false;
    if (first.kind == PreprocessingTokenKind::PreprocessingOpOrPunc)
        return first.op_or_punc == t.op_or_punc;
    if (first.kind == PreprocessingTokenKind::Identifier)
        return true;
    uint32_t ud = 0;
    if (t.literal == LiteralKind::UserDefinedLiteral)
        ud = files.value_of(t).ud_suffix_offset;
    return first.ud_suffix_offset == ud && first.op_or_punc == t.op_or_punc;
}

/* the next token, the pragmas before it acted on */
pp::CxxToken TokenStream::read_c()
{
    pp::CxxToken t = {};

    if (c_has_ahead) {
        c_has_ahead = false;
        return c_ahead;
    }
    for (;;) {
        pp::cxx_token_next(&*c_source, &t);
        if (t.token.kind != pp::PpTokenKindDirectiveLine)
            return t;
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
        }
    }
}

void TokenStream::add_c_spelling(const pp::CxxToken *pieces, size_t count)
{
    if (count > 1)
        c_multi.append({.at = TokenIndex{tokens.size()},
                        .first = c_multi_piece_end.size()});
    /* (a heap buffer only for a long spelling: this runs per token) */
    std::array<char, 256> stack{};
    OwnedArray<char> heap;

    for (size_t k = 0; k < count; k++) {
        size_t length = 0;

        if (k)
            c_spellings.append(' ');
        if (pieces[k].token.kind != lex::LexTokenEof) {
            char *room = stack.data();
            if (pieces[k].token.len > stack.size()) {
                heap.resize(pieces[k].token.len);
                room = heap.data();
            }
            const char *s = pp::cxx_token_spell(&pieces[k], room, &length);
            memcpy(c_spellings.extend(length), s, length);
        }
        if (count > 1)
            c_multi_piece_end.append(c_spellings.size());
    }
    c_spelling_end.append(c_spellings.size());
}

void TokenStream::piece_spelling(TokenIndex i, size_t k, common::Buffer *out)
{
    make_through(i);
    if (i.index() >= tokens.size())
        i = TokenIndex{(tokens.size() - 1)};
    size_t begin = 0;
    if (i.index())
        begin = c_spelling_end[i.index() - 1];
    size_t end = c_spelling_end[i.index()];
    /* (a token of more than one piece: binary search, they are rare) */
    size_t low = 0, high = c_multi.size();
    while (low < high) {
        size_t middle = (low + high) / 2;
        if (c_multi[middle].at < i)
            low = middle + 1;
        else
            high = middle;
    }
    if (low < c_multi.size() && c_multi[low].at == i) {
        const uint32_t *ends = c_multi_piece_end.data() + c_multi[low].first;
        if (k) /* (a later piece follows a space) */
            begin = ends[k - 1] + 1;
        end = ends[k];
    }
    common::buffer_append(out, c_spellings.data() + begin, end - begin);
}

/* the pragmas that ran before the token to be appended */
void TokenStream::note_pragma_changes()
{
    pp.diagnostics.stamp_mapping_events(tokens.size());
    if (files.layout_pragma != layout_pragma_before) {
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
    if (files.target_pragma != target_pragma_before) {
        target_pragma_before = files.target_pragma;
        target_change_at.append(TokenIndex{tokens.size()});
        target_change_to.append(target_pragma_before);
    }
}

void TokenStream::make_more_c(TokenIndex i)
{
    /* (kept from one call to the next: this runs per token) */
    OwnedArray<pp::CxxToken> &pieces = c_pieces;

    pp::temporary_hold(&*c_source, 1); /* the spellings of this step stay */
    while (!complete && tokens.size() <= i.index()) {
        pieces.clear();
        pieces.append(read_c());
        note_pragma_changes();
        uint8_t kind = pieces[0].token.kind;
        if (kind == lex::LexTokenLeftParen) {
            uint32_t spelled =
                pp::cxx_spelling_location(&*c_source, &pieces[0]);
            if (spelled &&
                pp::location_is_in_system_header(&*c_source, spelled))
                system_spelled_parentheses.append(TokenIndex{tokens.size()});
        }
        if (kind >= lex::LexTokenString && kind <= lex::LexTokenUtf32String) {
            /* [lex.phases]/1.6 */
            for (;;) {
                pp::CxxToken next = read_c();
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
        size_t issued = files.diagnostics.messages.size();
        tokens.append(Token());
        Token &made = tokens.back();
        files.convert_into(made, pieces.data(), pieces.size());
        if (made.kind == TokenKind::Invalid && kind == lex::LexTokenNumber)
            files.diagnostics.discard_since(issued);
        /* a macro's token is at its invocation (expansion()) */
        SourceLocation made_by = pieces[0].expansion;
        if (made_by != last_expansion) {
            expansion_runs.append({.first = TokenIndex{(tokens.size() - 1)},
                                   .expansion = made_by});
            last_expansion = made_by;
        }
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
        if (made.kind == TokenKind::Keyword && made.keyword >= 0 &&
            static_cast<size_t>(made.keyword) < revertible_keywords.size() &&
            revertible_keywords[static_cast<size_t>(made.keyword)]) {
            /* [ext:clang_type_trait_names] */
            c_ahead = read_c();
            c_has_ahead = true;
            if (c_ahead.token.kind != lex::LexTokenLeftParen)
                made.kind = TokenKind::Identifier;
        }
        if (kind == lex::LexTokenEof)
            complete = true;
    }
    pp::temporary_hold(&*c_source, 0);
}

void TokenStream::make_more(TokenIndex i)
{
    make_more_c(i);
}

const Token &TokenStream::token_made(TokenIndex i)
{
    make_through(i);
    if (i.index() < tokens.size())
        return tokens[i];
    return tokens.back();
}

bool TokenStream::at_end(TokenIndex i)
{
    make_through(i);
    return i.index() + 1 >= tokens.size() && complete;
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
    if (p.kind == PreprocessingTokenKind::Identifier) {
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

bool TokenStream::spelled_in_system_header(TokenIndex i)
{
    make_through(i);
    if (c_source) {
        /* (in token order) */
        size_t first = 0, last = system_spelled_parentheses.size();
        while (first < last) {
            size_t middle = first + (last - first) / 2;
            if (system_spelled_parentheses[middle] < i)
                first = middle + 1;
            else
                last = middle;
        }
        return first < system_spelled_parentheses.size() &&
               system_spelled_parentheses[first] == i;
    }
    return files.in_system_header((*this)[i].location);
}

SourceLocation TokenStream::expansion(TokenIndex i)
{
    make_through(i);
    if (i.index() >= tokens.size())
        i = TokenIndex{(tokens.size() - 1)};
    size_t runs = expansion_runs.size();
    if (!runs || i < expansion_runs[0].first)
        return 0;
    size_t k = last_run;
    if (k < runs && expansion_runs[k].first <= i &&
        (k + 1 == runs || i < expansion_runs[k + 1].first))
        return expansion_runs[k].expansion;
    size_t low = 0, high = runs;
    while (low < high) {
        size_t middle = low + (high - low) / 2;
        if (expansion_runs[middle].first <= i)
            low = middle + 1;
        else
            high = middle;
    }
    last_run = low - 1;
    return expansion_runs[low - 1].expansion;
}

SourceLocation TokenStream::location(TokenIndex i)
{
    if (SourceLocation e = expansion(i))
        return e;
    return (*this)[i].location;
}

SourcePosition TokenStream::position(TokenIndex i)
{
    return files.position(location(i));
}

size_t TokenStream::spelling(TokenIndex i, common::Buffer *out)
{
    make_through(i);
    size_t at = i.index();
    if (at >= tokens.size())
        at = tokens.size() - 1;
    size_t begin = 0;
    if (at)
        begin = c_spelling_end[at - 1];
    size_t written = c_spelling_end[at] - begin;
    common::buffer_append(out, c_spellings.data() + begin, written);
    return written;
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

void TokenStream::share_from(const TokenStream &base)
{
    tokens.share_base(base.tokens);
    revertible_keywords.clone_from(base.revertible_keywords);
    layout_change_at.clone_from(base.layout_change_at);
    layout_change_to.clone_from(base.layout_change_to);
    layout_pragma_before = base.layout_pragma_before;
    target_change_at.clone_from(base.target_change_at);
    target_change_to.clone_from(base.target_change_to);
    target_pragma_before = base.target_pragma_before;
    floating_change_at.clone_from(base.floating_change_at);
    floating_change_to.clone_from(base.floating_change_to);
    floating_pragma_before = base.floating_pragma_before;
    system_spelled_parentheses.clone_from(base.system_spelled_parentheses);
    c_spellings.clone_from(base.c_spellings);
    c_spelling_end.clone_from(base.c_spelling_end);
    c_multi.clone_from(base.c_multi);
    c_multi_piece_end.clone_from(base.c_multi_piece_end);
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
