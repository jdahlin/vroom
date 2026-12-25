/*
 * ptrauth-vtable-pointer.cpp: [ext:clang_ptrauth_vtable_pointer] (clang
 * Attributes, ptrauth_vtable_pointer): [[clang::ptrauth_vtable_pointer(key,
 * address discrimination, extra discrimination[, custom])]] after a
 * class-key sets how the class's virtual table pointer is signed.  Each
 * argument is one of clang's names for it; only custom_discrimination takes
 * the fourth, an integer constant.  [impl.clang] The class shall be
 * polymorphic and none of its bases may be: the policy is the first
 * polymorphic class's.  vcc has no pointer authentication (-fptrauth-calls):
 * the policy changes nothing it generates, and none is the default.
 */
#include "../../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"

namespace cplusplus
{

namespace
{

constexpr std::array<const char *, 4> ptrauth_keys = {
    "default_key", "no_authentication", "process_dependent",
    "process_independent"};
constexpr std::array<const char *, 3> ptrauth_address_modes = {
    "default_address_discrimination", "no_address_discrimination",
    "address_discrimination"};
constexpr std::array<const char *, 4> ptrauth_extra_modes = {
    "default_extra_discrimination", "no_extra_discrimination",
    "type_discrimination", "custom_discrimination"};

bool spelled(const OwnedBuffer &spelling, const char *name)
{
    return spelling.size() == strlen(name) &&
           !memcmp(spelling.data(), name, spelling.size());
}

template <size_t N>
bool one_of(const OwnedBuffer &spelling,
            const std::array<const char *, N> &names)
{
    size_t i = 0;
    while (i < N && !spelled(spelling, names[i]))
        i++;
    return i < N;
}

} // namespace

/* the attributes of c, an attribute-specifier or a seq of them */
void SemanticAnalysis::attributes_of(SyntaxElement c,
                                     OwnedArray<SyntaxElement> &out) const
{
    if (c.is_token())
        return;
    if (c.is(SyntaxKind::Attribute)) {
        out.append(c);
        return;
    }
    if (!c.is(SyntaxKind::AttributeSpecifierSeq, SyntaxKind::AttributeSpecifier,
              SyntaxKind::AttributeList))
        return;
    for (SyntaxElement k : c.elements())
        attributes_of(k, out);
}

/* whether c, after a class-key, is an attribute-specifier or a seq of them
   whose attributes are all clang::ptrauth_vtable_pointer */
bool SemanticAnalysis::ptrauth_vtable_specifier(SyntaxElement c) const
{
    if (c.is_token() || !c.is(SyntaxKind::AttributeSpecifierSeq,
                              SyntaxKind::AttributeSpecifier))
        return false;
    OwnedArray<SyntaxElement> attributes;
    attributes_of(c, attributes);
    size_t i = 0;
    while (i < attributes.size() && ptrauth_vtable_attribute(attributes[i]))
        i++;
    return !attributes.empty() && i == attributes.size();
}

/* c's policies (ptrauth_vtable_specifier), each checked; count gets how
   many */
AnalysisResult SemanticAnalysis::ptrauth_vtable_attributes(SyntaxElement c,
                                                           uint32_t &count)
{
    OwnedArray<SyntaxElement> attributes;
    attributes_of(c, attributes);
    AnalysisResult r = AnalysisResult::WellFormed;
    for (SyntaxElement a : attributes) {
        /* (a specifier mixing policies with other attributes: only the
           policies are checked here) */
        if (!ptrauth_vtable_attribute(a))
            continue;
        count++;
        r = worse(r, ptrauth_vtable_arguments(a));
    }
    return r;
}

/* the arguments of one clang::ptrauth_vtable_pointer attribute a */
AnalysisResult SemanticAnalysis::ptrauth_vtable_arguments(SyntaxElement a)
{
    /* the arguments: the tokens of the attribute-argument-clause between
       its parentheses, split at the commas outside brackets */
    OwnedArray<TokenIndex> first, last;
    bool trailing_comma = false;
    if (a.size() == 2) {
        SyntaxElement clause = last_element(a.elements());
        TokenIndex open = clause.first_token(), close = clause.end_token();
        close--;
        unsigned depth = 0;
        TokenIndex start = open;
        start++;
        for (TokenIndex t = start; t < close; t++) {
            const Token &k = tokens[t];
            if (k.kind == TokenKind::OperatorOrPunctuator) {
                PreprocessingOpOrPunc op =
                    preprocessing_op_or_punc_primary(k.op_or_punc);
                if (op == PreprocessingOpOrPunc::LeftParenthesis ||
                    op == PreprocessingOpOrPunc::LeftBracket ||
                    op == PreprocessingOpOrPunc::LeftBrace)
                    depth++;
                else if (op == PreprocessingOpOrPunc::RightParenthesis ||
                         op == PreprocessingOpOrPunc::RightBracket ||
                         op == PreprocessingOpOrPunc::RightBrace)
                    depth--;
                else if (op == PreprocessingOpOrPunc::Comma && !depth) {
                    first.append(start);
                    last.append(t);
                    start = t;
                    start++;
                }
            }
        }
        if (start < close) {
            first.append(start);
            last.append(close);
        } else if (!first.empty()) {
            /* (a comma and nothing after it: an empty argument) */
            trailing_comma = true;
        }
    }
    TokenIndex at = a.first_token();
    if (trailing_comma)
        return ill_formed_at_token(last[last.size() - 1], "expected expression",
                                   "ext.clang");
    if (first.size() < 3)
        return ill_formed_at_token(at,
                                   "'clang::ptrauth_vtable_pointer' attribute "
                                   "takes at least 3 arguments",
                                   "ext.clang");
    std::array<OwnedBuffer, 3> argument;
    for (size_t i = 0; i < 3; i++) {
        TokenIndex next = first[i];
        next++;
        if (next != last[i] || tokens[first[i]].kind != TokenKind::Identifier)
            return not_supported_because(
                SyntaxRef(a.index()), "ext.clang",
                "a ptrauth_vtable_pointer argument that is not a name");
        tokens.spelling(first[i], argument[i].get());
    }
    if (!one_of(argument[0], ptrauth_keys))
        return ill_formed_at_token(first[0], "invalid authentication key",
                                   "ext.clang");
    if (!one_of(argument[1], ptrauth_address_modes))
        return ill_formed_at_token(
            first[1], "invalid address discrimination mode", "ext.clang");
    if (!one_of(argument[2], ptrauth_extra_modes))
        return ill_formed_at_token(
            first[2], "invalid extra discrimination selection", "ext.clang");
    /* [impl.clang] vcc signs no pointer (no -fptrauth-calls), so there is
       no default policy for default_key, default_address_discrimination or
       default_extra_discrimination to name */
    for (size_t i = 0; i < 3; i++)
        if (argument[i].size() > 8 &&
            !memcmp(argument[i].data(), "default_", 8))
            return ill_formed_at_token(
                first[i],
                "cannot specify a default vtable pointer authentication "
                "policy with no default set",
                "ext.clang");
    bool custom = spelled(argument[2], "custom_discrimination");
    if (!custom) {
        if (first.size() > 3)
            return ill_formed_at_token(
                at,
                "'clang::ptrauth_vtable_pointer' attribute takes no more "
                "than 3 arguments",
                "ext.clang");
        return AnalysisResult::WellFormed;
    }
    if (first.size() < 4)
        return ill_formed_at_token(first[2], "missing custom discrimination",
                                   "ext.clang");
    if (first.size() > 4)
        return ill_formed_at_token(
            at,
            "'clang::ptrauth_vtable_pointer' attribute takes no more than 4 "
            "arguments",
            "ext.clang");
    /* the custom discrimination: an integer literal here; a name that
       declares nothing is no constant */
    TokenIndex next = first[3];
    next++;
    if (next == last[3] &&
        tokens[first[3]].literal == LiteralKind::IntegerLiteral) {
        /* clang reads the discriminator as a 32-bit value */
        if (literal_value(first[3]).value > UINT32_MAX)
            return ill_formed_at_token(
                first[3], "invalid custom discrimination", "ext.clang");
        return AnalysisResult::WellFormed;
    }
    if (next == last[3] && tokens[first[3]].kind == TokenKind::Identifier &&
        !entity_table.find(current_scope, tokens.identifier(first[3])))
        return ill_formed_at_token(first[3], "invalid custom discrimination",
                                   "ext.clang");
    return not_supported_because(
        SyntaxRef(a.index()), "ext.clang",
        "a ptrauth_vtable_pointer custom discrimination that is not an "
        "integer literal");
}

/* [impl.clang] the class c given a policy: polymorphic, with no polymorphic
   base */
AnalysisResult SemanticAnalysis::ptrauth_vtable_class(SyntaxRef n,
                                                      sema::Class c)
{
    for (sema::Class base : c.base_classes())
        if (base.polymorphic())
            return ill_formed(n,
                              "cannot set vtable pointer authentication on a "
                              "subclass of a polymorphic type",
                              "ext.clang");
    if (!c.polymorphic())
        return ill_formed(n,
                          "cannot set vtable pointer authentication on a "
                          "monomorphic type",
                          "ext.clang");
    return AnalysisResult::WellFormed;
}

} // namespace cplusplus
