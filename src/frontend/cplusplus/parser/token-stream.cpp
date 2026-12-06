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
#include "../cplusplus-internal.h"

namespace cplusplus
{

token_stream::token_stream(preprocessor &pp) : pp(pp), files(pp.files)
{
}

preprocessing_token token_stream::read()
{
    if (has_lookahead) {
        has_lookahead = false;
        return lookahead;
    }
    return pp.next();
}

uint8_t token_stream::layout_pragma_at(token_index i)
{
    make_through(i);
    uint8_t in_effect = 0;
    for (size_t k = 0; k < layout_change_at.size() && layout_change_at[k] <= i;
         k++)
        in_effect = layout_change_to[k];
    return in_effect;
}

uint32_t token_stream::target_pragma_at(token_index i)
{
    make_through(i);
    uint32_t in_effect = 0;
    for (size_t k = 0; k < target_change_at.size() && target_change_at[k] <= i;
         k++)
        in_effect = target_change_to[k];
    return in_effect;
}

bool token_stream::floating_pragma_at(token_index i)
{
    make_through(i);
    return i.index() >= floating_pragma_from.index();
}

void token_stream::resume()
{
    make_through(token_index{UINT32_MAX - 1});
    has_lookahead = false;
    if (!kept.empty() && kept.back().at.index() == tokens.size() - 1) {
        preprocessing_tokens.resize(kept.back().first);
        kept.resize(kept.size() - 1);
    }
    tokens.truncate(tokens.size() - 1);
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
bool token_stream::rebuilds_as(const preprocessing_token &first,
                               const token &t) const
{
    if (first.not_replaceable)
        return false;
    if (first.kind == preprocessing_token_kind::preprocessing_op_or_punc)
        return first.op_or_punc == t.op_or_punc;
    if (first.kind == preprocessing_token_kind::identifier)
        return true;
    uint32_t ud = 0;
    if (t.literal == literal_kind::user_defined_literal)
        ud = files.value_of(t).ud_suffix_offset;
    return first.ud_suffix_offset == ud && first.op_or_punc == t.op_or_punc;
}

void token_stream::make_more(token_index i)
{
    while (!complete && tokens.size() <= i.index()) {
        preprocessing_token first = read();
        if (files.layout_pragma != layout_pragma_before) {
            /* a layout pragma ran before this token */
            layout_pragma_before = files.layout_pragma;
            layout_change_at.append(
                token_index{static_cast<uint32_t>(tokens.size())});
            layout_change_to.append(layout_pragma_before);
        }
        if (files.floating_point_pragma &&
            floating_pragma_from.index() == UINT32_MAX)
            floating_pragma_from =
                token_index{static_cast<uint32_t>(tokens.size())};
        if (files.target_pragma != target_pragma_before) {
            target_pragma_before = files.target_pragma;
            target_change_at.append(
                token_index{static_cast<uint32_t>(tokens.size())});
            target_change_to.append(target_pragma_before);
        }
        size_t begin = preprocessing_tokens.size();
        preprocessing_tokens.append(first);
        if (is_string_literal(first)) {
            /* [lex.phases]/1.6: the string literals that follow are part of
               the same token */
            for (;;) {
                preprocessing_token next = read();
                if (!is_string_literal(next)) {
                    lookahead = next;
                    has_lookahead = true;
                    break;
                }
                preprocessing_tokens.append(next);
            }
            tokens.append(files.convert_string_literals(
                preprocessing_tokens.data() + begin,
                preprocessing_tokens.size() - begin));
        } else {
            size_t issued = files.diagnostics.messages.size();
            tokens.append(files.convert(first));
            token &made = tokens.back();
            /* [lex.ppnumber]/2: a pp-number that is no literal is a valid
               preprocessing token that converts to no token: an error
               only where the grammar wants a literal (the parser stops
               there), not where it takes a pp-number, as clang's
               availability takes a version 10.12.1 */
            if (made.kind == token_kind::invalid &&
                first.kind == preprocessing_token_kind::pp_number)
                files.diagnostics.discard_since(issued);
            if (made.kind == token_kind::keyword && made.keyword >= 0 &&
                static_cast<size_t>(made.keyword) <
                    revertible_keywords.size() &&
                revertible_keywords[static_cast<size_t>(made.keyword)]) {
                /* [ext:clang_type_trait_names] */
                lookahead = read();
                has_lookahead = true;
                if (!(lookahead.kind ==
                          preprocessing_token_kind::preprocessing_op_or_punc &&
                      preprocessing_op_or_punc_primary(lookahead.op_or_punc) ==
                          preprocessing_op_or_punc::LEFT_PARENTHESIS))
                    made.kind = token_kind::identifier;
            }
        }
        if (first.expansion != last_expansion) {
            expansion_runs.append(
                {token_index{static_cast<uint32_t>(tokens.size() - 1)},
                 first.expansion});
            last_expansion = first.expansion;
        }
        size_t count = preprocessing_tokens.size() - begin;
        if (count == 1 && rebuilds_as(first, tokens.back()))
            preprocessing_tokens.resize(begin);
        else {
            tokens.back().kept = true;
            kept.append(
                {.at = token_index{static_cast<uint32_t>(tokens.size() - 1)},
                 .first = static_cast<uint32_t>(begin),
                 .count = static_cast<uint32_t>(count)});
        }
        if (first.kind == preprocessing_token_kind::end_of_file)
            complete = true;
    }
}

const token &token_stream::operator[](token_index i)
{
    make_through(i);
    if (i.index() < tokens.size())
        return tokens[i];
    return tokens.back();
}

bool token_stream::at_end(token_index i)
{
    make_through(i);
    return i.index() + 1 >= tokens.size() && complete;
}

const preprocessing_token *token_stream::pieces(token_index i, size_t *count,
                                                bool with_expansion)
{
    make_through(i);
    if (i.index() >= tokens.size())
        i = token_index{static_cast<uint32_t>(tokens.size() - 1)};
    size_t low = 0, high = kept.size();
    if (!tokens[i].kept)
        low = high;
    while (low < high) {
        size_t middle = low + (high - low) / 2;
        if (kept[middle].at < i)
            low = middle + 1;
        else
            high = middle;
    }
    if (low < kept.size() && kept[low].at == i) {
        *count = kept[low].count;
        return preprocessing_tokens.data() + kept[low].first;
    }
    *count = 1;
    preprocessing_token &own = rebuilt[next_rebuilt++ % 4];
    own = rebuild(i, with_expansion);
    return &own;
}

preprocessing_token token_stream::rebuild(token_index i, bool with_expansion)
{
    const token &t = tokens[i];
    preprocessing_token p;
    p.kind = t.preprocessing_kind;
    p.at_start_of_line = t.at_start_of_line;
    p.after_white_space = t.after_white_space;
    p.spelling_differs = t.spelling_differs;
    p.raw = t.raw;
    p.prefix = t.prefix;
    if (p.kind == preprocessing_token_kind::preprocessing_op_or_punc)
        p.op_or_punc = t.op_or_punc;
    p.location = t.location;
    p.extent = t.extent;
    if (with_expansion)
        p.expansion = expansion(i);
    if (p.kind == preprocessing_token_kind::identifier) {
        if (t.kind == token_kind::identifier)
            p.identifier = t.identifier;
    } else if (t.literal == literal_kind::user_defined_literal)
        p.ud_suffix_offset = files.value_of(t).ud_suffix_offset;
    return p;
}

preprocessing_token token_stream::preprocessing(token_index i)
{
    make_through(i);
    if (i.index() >= tokens.size())
        i = token_index{static_cast<uint32_t>(tokens.size() - 1)};
    return rebuild(i);
}

source_location token_stream::expansion(token_index i)
{
    make_through(i);
    if (i.index() >= tokens.size())
        i = token_index{static_cast<uint32_t>(tokens.size() - 1)};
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

source_location token_stream::location(token_index i)
{
    if (source_location e = expansion(i))
        return e;
    return (*this)[i].location;
}

source_position token_stream::position(token_index i)
{
    return files.position(location(i));
}

size_t token_stream::spelling(token_index i, common::Buffer *out)
{
    size_t count, written = 0;
    const preprocessing_token *piece = pieces(i, &count, false);
    for (size_t k = 0; k < count; k++) {
        if (piece[k].kind == preprocessing_token_kind::end_of_file)
            break;
        if (k) {
            common::buffer_append(out, " ", 1);
            written++;
        }
        written += files.spelling(piece[k], out);
    }
    return written;
}

uint32_t token_stream::identifier(token_index i)
{
    const token &t = (*this)[i];
    if (i.index() >= tokens.size())
        return 0;
    if (t.named)
        for (size_t k = named.size(); k-- > 0;)
            if (named[k].at == i)
                return named[k].name;
    if (t.kind != token_kind::identifier)
        return 0;
    /* (an identifier has no ud-suffix: the union holds its number) */
    token &own = tokens[i];
    if (!own.identifier)
        own.identifier = pp.identifier(rebuild(i, false)) + 1;
    return own.identifier;
}

void token_stream::name_token(token_index i, uint32_t id)
{
    if (i.index() >= tokens.size())
        return;
    tokens[i].named = true;
    named.append({i, id});
}

} // namespace cplusplus
