/* vcc front end: declaration specifiers, tags and typeof */
#include "common/int128.h"
#include <algorithm>
#include "common/keep-extremum.h"
#include <bit>
#include "common/attributes.h"
#include "common/literal.h"
#include <ctype.h>

#include "cc-internal.h"

namespace cc
{

/* const, volatile, restrict in any spelling */
static bool token_kind_is_qualifier(int k)
{
    return k == cc::KW_const || k == cc::KW___const__ || k == cc::KW___const ||
           k == cc::KW_volatile || k == cc::KW___volatile__ ||
           k == cc::KW___volatile || k == cc::KW_restrict ||
           k == cc::KW___restrict__ || k == cc::KW___restrict;
}

/* an identifier where a type name must be: clang's "unknown type name" (with typo
   correction among the typedefs and the type keywords), then on as if it were the
   correction (or int); a keyword is parsed as written so (allow_sc: storage classes) */
CC_PRIVATE void declaration_specifiers_unknown_type_report(
    cc::Context *c, cc::DeclarationSpecifiers *ds, bool allow_sc)
{
    bool ud = c->undecl_ty;
    uint32_t kw = 0, loc = cc::tok(c)->loc, s = 0;

    c->undecl_ty = 0;
    s = cc::undeclared_report(
        c, ud ? "use of undeclared identifier" : "unknown type name",
        cc::tok(c)->id, loc, true, ud ? 0 : cc::CcTypoKeywordsType,
        ud ? nullptr : &kw);
    if (ud)
        kw = 0;

    if (kw) {
        cc::tok(c)->id = kw;
        if (cc::declaration_specifiers_parse(c, ds, allow_sc))
            return;
    }
    cc::next(c);
    memset(ds, 0, sizeof(*ds));
    if (s) {
        ds->ty = c->syms[s].ty;
    } else {
        ds->ty = cc::type_basic(cc::AstTypeInt);
    }
    ds->loc = loc;
    ds->has_type = true;
    ds->invalid = !s;
}

CC_PRIVATE bool token_is_type_start(cc::Context *c, const pp::Ptok *t)
{
    if (t->kind != lex::LexTokenIdentifier)
        return false;
    if (t->id < cc::KwEnd && cc::keyword_map[t->id])
        return cc::keyword_class[cc::keyword_map[t->id]] &
               cc::CcKeywordClassStartsType;
    return cc::symbol_is_typedef_identifier(c, t->id);
}

CC_PRIVATE bool token_is_declaration_start(cc::Context *c, const pp::Ptok *t)
{
    if (t->kind != lex::LexTokenIdentifier)
        return false;
    if (t->id < cc::KwEnd && cc::keyword_map[t->id])
        return cc::keyword_class[cc::keyword_map[t->id]] &
               cc::CcKeywordClassStartsDeclaration;
    return cc::symbol_is_typedef_identifier(c, t->id);
}

CC_PRIVATE uint32_t tag_new(cc::Context *c, int kind, uint32_t name,
                            uint32_t loc)
{
    uint32_t ti = c->types.ntag++, t = 0;
    cc::Tag *r = &c->types.tags[ti];

    memset(r, 0, sizeof(*r));
    r->name = name;
    r->loc = loc;
    t = cc::type_new(c, kind);
    c->types.ty[t].aux = ti;
    c->types.ty[t].align = 1;
    if (kind == cc::AstTypeEnum) {
        c->types.ty[t].base = cc::type_basic(cc::AstTypeUnsignedInt);
        c->types.ty[t].size = 4;
        c->types.ty[t].align = 4;
        r->flags |= cc::AstRecordFlagEnum;
    }
    if (kind == cc::AstTypeUnion)
        r->flags |= cc::AstRecordFlagUnion;
    r->ty = t;
    return ti;
}

/* the body of tag ti is being parsed */
static bool tag_is_open(const cc::Context *c, uint32_t ti)
{
    for (const cc::OpenTag *open = c->open_tags; open; open = open->outer)
        if (open->tag == ti)
            return true;
    return false;
}

/* tag binding for "struct S" (define: in the current scope only) */
static uint32_t tag_lookup_or_new(cc::Context *c, int kind, uint32_t name,
                                  uint32_t loc, bool define, bool bare_decl)
{
    uint32_t s = 0;
    if (name) {
        s = cc::tag_lookup(c, name);
    } else {
        s = 0;
    }

    if (s) {
        cc::Sym *y = &c->syms[s];
        auto ti = static_cast<uint32_t>(y->val);
        int k = c->types.ty[c->types.tags[ti].ty].kind;

        if ((define || bare_decl) && y->depth != c->depth)
            s = 0; /* a new tag in this scope shadows the outer one */
        else {
            if (k != kind)
                cc::report_error(c, loc,
                                 "use of '%.*s' with tag type that does not "
                                 "match previous declaration",
                                 cc::identifier_length(name),
                                 cc::identifier_string(name));
            return ti;
        }
    }
    {
        uint32_t ti = cc::tag_new(c, kind, name, loc);

        if (kind == cc::AstTypeEnum && !define) /* (clang -pedantic) */
            cc::report_extension(
                c, "pedantic", nullptr, loc,
                "ISO C forbids forward references to 'enum' types");
        if (name && c->in_proto)
            cc::report_warning(
                c, "visibility", true, nullptr, loc, nullptr, 0, nullptr, 0,
                "declaration of '%s %.*s' will not be visible "
                "outside of this function",
                kind == cc::AstTypeStruct  ? "struct"
                : kind == cc::AstTypeUnion ? "union"
                                           : "enum",
                cc::identifier_length(name), cc::identifier_string(name));
        if (name) {
            uint32_t ns = cc::symbol_new(
                c, cc::CcSymbolNamespaceTag, name,
                cc::ast_qualified_type(c->types.tags[ti].ty, 0), loc);

            c->syms[ns].val = ti;
            cc::symbol_bind(c, ns);
            cc::scope_prototype_bindings_save(c, ns);
        }
        return ti;
    }
}

static cc::AstQualifiedType
declaration_specifiers_integer_type(cc::Context *c, int nlong, int sgn,
                                    int base, uint32_t loc)
{
    (void)c;
    switch (base) {
    case cc::KW_char: {
        int selected = 0;
        if (sgn == 0) {
            selected = cc::AstTypeChar;
        } else if (sgn > 0) {
            selected = cc::AstTypeSignedChar;
        } else {
            selected = cc::AstTypeUnsignedChar;
        }
        return cc::type_basic(selected);
    }
    case cc::KW_short: {
        int selected_2 = 0;
        if (sgn < 0) {
            selected_2 = cc::AstTypeUnsignedShort;
        } else {
            selected_2 = cc::AstTypeShort;
        }
        return cc::type_basic(selected_2);
    }
    case cc::KW___int128: {
        int selected_3 = 0;
        if (sgn < 0) {
            selected_3 = cc::AstTypeUint128;
        } else {
            selected_3 = cc::AstTypeInt128;
        }
        return cc::type_basic(selected_3);
    }
    default:
        if (nlong == 1) {
            int selected_4 = 0;
            if (sgn < 0) {
                selected_4 = cc::AstTypeUnsignedLong;
            } else {
                selected_4 = cc::AstTypeLong;
            }
            return cc::type_basic(selected_4);
        }
        if (nlong >= 2) {
            if (nlong > 2)
                cc::report_error(c, loc, "'long long long' is invalid");
            int selected_5 = 0;
            if (sgn < 0) {
                selected_5 = cc::AstTypeUnsignedLongLong;
            } else {
                selected_5 = cc::AstTypeLongLong;
            }
            return cc::type_basic(selected_5);
        }
        int selected_6 = 0;
        if (sgn < 0) {
            selected_6 = cc::AstTypeUnsignedInt;
        } else {
            selected_6 = cc::AstTypeInt;
        }
        return cc::type_basic(selected_6);
    }
}

/* A variably modified typeof expression is evaluated once. Fresh capture
   nodes read the original dimensions' saved values after that evaluation,
   even when the operand changes their bound variables. */
static cc::AstQualifiedType
declaration_specifiers_typeof_evaluated(cc::Context *c, cc::AstQualifiedType ty,
                                        uint32_t *operand, uint32_t loc)
{
    cc::Ctype t = *cc::type_at(c, ty);
    bool changed = false;

    if (t.kind != cc::AstTypePointer && t.kind != cc::AstTypeArray)
        return ty;
    if (t.kind == cc::AstTypeArray && (t.flags & cc::AstTypeFlagVla) && t.n) {
        cc::AstQualifiedType dimension =
            cc::type_vla(c, cc::type_basic(cc::AstTypeChar), t.n);

        t.n = cc::node_new_operands(c, cc::AstNodeSizeofVla, c->t_size, loc,
                                    *operand, dimension);
        *operand = 0;
        changed = true;
    }
    cc::AstQualifiedType base =
        cc::declaration_specifiers_typeof_evaluated(c, t.base, operand, loc);

    if (!changed && base == t.base)
        return ty;
    t.base = base;
    return cc::ast_qualified_type(cc::type_intern(c, &t),
                                  cc::ast_type_qualifiers(ty));
}

static cc::AstQualifiedType declaration_specifiers_typeof_parse(cc::Context *c,
                                                                bool unqual)
{
    cc::AstQualifiedType t = 0;
    uint32_t open = 0;

    cc::next(c);
    uint32_t loc = cc::tok(c)->loc; /* clang: at the '(' */

    open = cc::token_expect_left_paren(c);
    if (cc::token_is_type_start(c, cc::tok(c))) {
        t = cc::type_name_parse(c);
    } else {
        uint32_t n = 0;

        c->unevaluated++;
        n = cc::expr(c);
        c->unevaluated--;
        if (cc::node_bitfield(c, n))
            cc::report_error(c, loc,
                             "invalid application of 'typeof' to bit-field");
        t = cc::declaration_specifiers_typeof_evaluated(
            c, cc::node_at(c, n)->ty, &n, loc);
    }
    cc::token_expect_match(c, lex::LexTokenRightParen, open);
    if (unqual) {
        return cc::ast_type_unqualified(t);
    }
    return t;
}

/* a token that may follow the name in a declarator (clang's
   isValidAfterIdentifierInDeclarator): "static x = 4" is implicit int, not a typo */
static bool token_is_valid_after_declarator_identifier(const pp::Ptok *t)
{
    int kw = cc::token_keyword(t);

    switch (t->kind) {
    case lex::LexTokenLeftSquare:
    case lex::LexTokenLeftParen:
    case lex::LexTokenRightParen:
    case lex::LexTokenSemicolon:
    case lex::LexTokenComma:
    case lex::LexTokenEqual:
    case lex::LexTokenLeftBrace:
    case lex::LexTokenColon:
        return true;
    default:
        return kw == cc::KW_asm || kw == cc::KW___asm__ || kw == cc::KW___asm;
    }
}

/* clang: signed/unsigned or long on a type that has none: "'void' cannot be signed or
   unsigned", "'long struct' is invalid"; returns CC_WIDTH_SIGN_DROP_SIGN / CC_WIDTH_SIGN_DROP_LONG for what to drop
   (on as the type without them).  No pointers: sgn and nlong stay in registers */
enum { CcWidthSignDropSign = 1, CcWidthSignDropLong = 2 };
static VNOINLINE VCOLD int
declaration_specifiers_width_sign_report(cc::Context *c, int sgn, int nlong,
                                         int kw, cc::DeclarationSpecifiers *ds)
{
    int r = 0;

    if (sgn && kw != cc::KW_int && kw != cc::KW_char && kw != cc::KW_short &&
        kw != cc::KW___int128) {
        cc::report_error(c, ds->sgnloc, "'%.*s' cannot be signed or unsigned",
                         cc::identifier_length(kw), cc::identifier_string(kw));
        r |= cc::CcWidthSignDropSign;
    }
    if (nlong && kw != cc::KW_int && !(kw == cc::KW_double && nlong == 1)) {
        cc::report_error(c, ds->longloc, "'%s%.*s' is invalid",
                         nlong > 1 ? "long long " : "long ",
                         cc::identifier_length(kw), cc::identifier_string(kw));
        r |= cc::CcWidthSignDropLong;
    }
    ds->invalid |=
        r != 0; /* clang: an invalid type, the declaration is invalid */
    return r;
}

/* signed/unsigned or long (lng) after the base type specifier base: clang's errors;
   true if it is dropped */
static VNOINLINE VCOLD bool
declaration_specifiers_late_width_sign(cc::Context *c, int base, int nlong,
                                       bool lng, uint32_t loc,
                                       cc::DeclarationSpecifiers *ds)
{
    if (lng) {
        if (base == cc::KW_int || (base == cc::KW_double && !nlong))
            return false;
        if (base == cc::KW_short)
            cc::report_error(
                c, loc,
                "cannot combine with previous 'short' declaration specifier");
        else
            cc::report_error(c, loc, "'long %.*s' is invalid",
                             cc::identifier_length(base),
                             cc::identifier_string(base)),
                ds->invalid = true;
        return true;
    }
    if (base == cc::KW_int || base == cc::KW_char || base == cc::KW_short ||
        base == cc::KW___int128 || base == cc::KW__BitInt)
        return false;
    cc::report_error(c, loc, "'%.*s' cannot be signed or unsigned",
                     cc::identifier_length(base), cc::identifier_string(base));
    ds->invalid = true;
    return true;
}

/* long/short/signed/unsigned after a struct, union or enum specifier: clang's error,
   the word dropped, the declaration invalid */
static void declaration_specifiers_tag_semicolon_recover(cc::Context *c,
                                                         int kind);

/* "struct S" ending its line and a type specifier starting the next: clang's
   missing ';' (a forward declaration), checked here, where vcc's own error would
   be, so that the many "struct S" of a valid TU pay nothing for it */
static bool
declaration_specifiers_tag_ends_line(cc::Context *c,
                                     const cc::DeclarationSpecifiers *ds)
{
    if (!ds->tag_bare || !(cc::tok(c)->flags & lex::LexTokenFlagLineStart) ||
        c->in_tyname)
        return false;
    cc::declaration_specifiers_tag_semicolon_recover(
        c, cc::type_kind(
               c, cc::ast_qualified_type(c->types.tags[ds->tagdecl].ty, 0)));
    return true;
}

static VNOINLINE VCOLD void
declaration_specifiers_tag_width_report(cc::Context *c,
                                        cc::DeclarationSpecifiers *ds, int kw)
{
    int k = cc::type_kind(
        c, cc::ast_qualified_type(c->types.tags[ds->tagdecl].ty, 0));
    const char *tn = nullptr;
    if (k == cc::AstTypeEnum) {
        tn = "enum";
    } else if (k == cc::AstTypeUnion) {
        tn = "union";
    } else {
        tn = "struct";
    }

    if (cc::declaration_specifiers_tag_ends_line(c, ds))
        return;
    if (kw == cc::KW_long || kw == cc::KW_short)
        cc::report_error(c, cc::tok(c)->loc, "'%.*s %s' is invalid",
                         cc::identifier_length(kw), cc::identifier_string(kw),
                         tn);
    else
        cc::report_error(c, cc::tok(c)->loc,
                         "'%s' cannot be signed or unsigned", tn);
    ds->invalid = true;
    cc::next(c);
}

/* a second base type specifier kw after base (or short after long): clang's errors;
   true to go on without kw ("short int" too, which is fine) */
static VNOINLINE bool
declaration_specifiers_base_clash(cc::Context *c, int base, int kw, int nlong,
                                  uint32_t baseloc, uint32_t loc)
{
    if (kw == cc::KW_short && nlong) {
        cc::report_error(
            c, loc,
            "cannot combine with previous 'long' declaration specifier");
        return true;
    }
    if (base == cc::KW_short && kw != cc::KW_int && kw != cc::KW_short) {
        /* clang: short is a width, "short double" one invalid type */
        cc::report_error(c, baseloc, "'short %.*s' is invalid",
                         cc::identifier_length(kw), cc::identifier_string(kw));
        return false;
    }
    if (kw == cc::KW_short && base != cc::KW_int) {
        cc::report_error(c, loc, "'short %.*s' is invalid",
                         cc::identifier_length(base),
                         cc::identifier_string(base));
        return true;
    }
    if (!(base == cc::KW_int && kw == cc::KW_short) &&
        !(kw == cc::KW_int && base == cc::KW_short) &&
        !(base == cc::KW_double && kw == cc::KW_double)) {
        cc::report_error(
            c, loc, "cannot combine with previous '%.*s' declaration specifier",
            cc::identifier_length(base), cc::identifier_string(base));
        return true; /* clang: on with the first */
    }
    return kw == cc::KW_int;
}

/* clang's isValidAfterTypeSpecifier (C): what may follow "struct S { ... }" */
static VNOINLINE VCOLD bool
declaration_specifiers_is_valid_after_tag(cc::Context *c)
{
    const pp::Ptok *t = cc::tok(c);
    int kw = 0;

    switch (t->kind) {
    case lex::LexTokenSemicolon:
    case lex::LexTokenStar:
    case lex::LexTokenAmpersand:
    case lex::LexTokenAmpersandAmpersand:
    case lex::LexTokenRightParen:
    case lex::LexTokenLeftParen:
    case lex::LexTokenComma:
    case lex::LexTokenLeftSquare:
    case lex::LexTokenEllipsis:
    case lex::LexTokenRightBrace:
        return true;
    case lex::LexTokenColon:
        return c->in_struct;
    case lex::LexTokenIdentifier:
        break;
    default:
        return false;
    }
    kw = cc::token_keyword(t);
    switch (kw) {
    case 0:
    case cc::KW___attribute__:
    case cc::KW___attribute:
        return true;
    case cc::KW_const:
    case cc::KW___const__:
    case cc::KW___const:
    case cc::KW_volatile:
    case cc::KW___volatile__:
    case cc::KW___volatile:
    case cc::KW_restrict:
    case cc::KW___restrict__:
    case cc::KW___restrict:
    case cc::KW__Atomic:
    case cc::KW_inline:
    case cc::KW___inline__:
    case cc::KW___inline:
    case cc::KW_static:
    case cc::KW_extern:
    case cc::KW_typedef:
    case cc::KW_register:
    case cc::KW_auto:
    case cc::KW__Thread_local:
    case cc::KW_constexpr: {
        /* likely the next declaration's, unless a type specifier follows (isKnownToBeTypeSpecifier) */
        const pp::Ptok *n = cc::token_peek(c, 1);
        int k = 0;
        if (n->kind == lex::LexTokenIdentifier) {
            k = cc::token_keyword(n);
        } else {
            k = 0;
        }

        return !(k && (cc::keyword_class[k] & cc::CcKeywordClassStartsType) &&
                 !(k == cc::KW_const || k == cc::KW___const__ ||
                   k == cc::KW___const || k == cc::KW_volatile ||
                   k == cc::KW___volatile__ || k == cc::KW___volatile ||
                   k == cc::KW_restrict || k == cc::KW___restrict__ ||
                   k == cc::KW___restrict || k == cc::KW__Atomic ||
                   k == cc::KW__Alignas || k == cc::KW___attribute__ ||
                   k == cc::KW___attribute));
    }
    default:
        return false;
    }
}

/* clang: "struct S { ... }" (or "struct S" at the end of a line) followed by what
   cannot follow a type specifier is a missing ';': reported at the end of the
   previous token, with the insertion, and parsing goes on as if it were there */
static VNOINLINE VCOLD void
declaration_specifiers_tag_semicolon_recover(cc::Context *c, int kind)
{
    uint32_t e = 0;
    if (c->prevflags & pp::PpTokenFlagFromMacro) {
        e = cc::tok(c)->loc;
    } else {
        e = pp::token_end_find(c->p, c->prevloc);
    }
    diag::Fixit fx = {
        .b = e,
        .e = e,
        .s = ";",
        .app =
            diag::ApplicabilityMaybe}; /* (a guess: often two names in a row) */
    pp::Ptok *t = c->tk;

    const char *selected = nullptr;
    if (kind == cc::AstTypeEnum) {
        selected = "enum";
    } else if (kind == cc::AstTypeUnion) {
        selected = "union";
    } else {
        selected = "struct";
    }
    cc::report(c, "error", e, nullptr, 0, &fx,
               !(c->prevflags & pp::PpTokenFlagFromMacro),
               "expected ';' after %s", selected);
    cc::token_peek(c, 0);
    if (c->ntk >= 4)
        return;
    common::keep_max(c->ntk, 1);
    memmove(t + 1, t, static_cast<size_t>(c->ntk) * sizeof(*t));
    c->ntk++;
    t[0] = VCC_LITERAL(pp::Ptok, .s = ";", .len = 1, .loc = e,
                       .kind = lex::LexTokenSemicolon);
}

/* after a struct, union or enum body: clang's missing ';' when what follows cannot
   follow a type specifier (out of cc_declaration_specifiers_parse' loop, which it would cost registers) */
static VNOINLINE void declaration_specifiers_tag_body_end(cc::Context *c,
                                                          int kind)
{
    if (cc::token_is(c, lex::LexTokenSemicolon) || c->in_tyname ||
        cc::declaration_specifiers_is_valid_after_tag(c)) [[likely]]
        return;
    cc::declaration_specifiers_tag_semicolon_recover(c, kind);
}

/* "int struct S x", "struct S int x": clang's error at the second one, which is
   skipped (a tag's name and body too); the declaration goes on with the first */
static VNOINLINE VCOLD void declaration_specifiers_clash_report(
    cc::Context *c, const cc::DeclarationSpecifiers *ds, int base)
{
    const pp::Ptok *t = cc::tok(c);
    int kw = cc::token_keyword(t);

    if (!base && cc::declaration_specifiers_tag_ends_line(c, ds))
        return;
    if (base)
        cc::report_error(
            c, t->loc,
            "cannot combine with previous '%.*s' declaration specifier",
            cc::identifier_length(base), cc::identifier_string(base));
    else
        cc::report_error(
            c, t->loc,
            "cannot combine with previous '%s' declaration specifier",
            cc::type_kind(
                c, cc::ast_qualified_type(c->types.tags[ds->tagdecl].ty, 0)) ==
                    cc::AstTypeEnum
                ? "enum"
            : cc::type_kind(c, cc::ast_qualified_type(
                                   c->types.tags[ds->tagdecl].ty, 0)) ==
                    cc::AstTypeUnion
                ? "union"
                : "struct");
    cc::next(c);
    if (kw == cc::KW_struct || kw == cc::KW_union || kw == cc::KW_enum) {
        Attrs a = {};

        cc::attribute_list_parse(c, &a);
        if (cc::token_is(c, lex::LexTokenIdentifier) &&
            !cc::token_keyword(cc::tok(c)))
            cc::next(c);
        if (cc::token_is(c, lex::LexTokenLeftBrace))
            cc::token_skip_balanced(c);
    }
}

/* clang's ParseImplicitInt: "static in f(void)", "const unsigne long *p": after
   specifiers without a type, an unknown name where only a type fits is an unknown
   type name.  0: not one; CC_DECLARATION_SPECIFIERS_KEYWORD_ONLY: a keyword typo, rewritten; else the type */
#define CC_DECLARATION_SPECIFIERS_KEYWORD_ONLY ((cc::AstQualifiedType)~0u)
static VNOINLINE VCOLD cc::AstQualifiedType
declaration_specifiers_implicit_int_name(cc::Context *c,
                                         cc::DeclarationSpecifiers *ds)
{
    pp::Ptok *t = nullptr;
    uint32_t kwc = 0, s = 0;

    if (cc::token_keyword(cc::tok(c)) ||
        cc::token_is_valid_after_declarator_identifier(cc::token_peek(c, 1)))
        return 0;
    t = cc::tok(c);
    s = cc::undeclared_report(c, "unknown type name", t->id, t->loc, true,
                              cc::CcTypoKeywordsType, &kwc);
    if (kwc) {
        t->id = kwc; /* on as the keyword */
        return CC_DECLARATION_SPECIFIERS_KEYWORD_ONLY;
    }
    cc::next(c);
    ds->invalid = !s;
    if (s) {
        return c->syms[s].ty;
    }
    return cc::type_basic(cc::AstTypeInt);
}

/* no type specifier: clang reports it at the declarator's name ("static *p", "volatile (v)") */
static VNOINLINE VCOLD void
declaration_specifiers_implicit_int_error(cc::Context *c)
{
    uint32_t i = 0, at = cc::tok(c)->loc;

    /* Context::tk holds 4 tokens: peek no further than tk[3] */
    while (i < 3 &&
           (cc::token_peek(c, static_cast<int>(i))->kind == lex::LexTokenStar ||
            cc::token_peek(c, static_cast<int>(i))->kind ==
                lex::LexTokenLeftParen ||
            cc::token_kind_is_qualifier(
                cc::token_keyword(cc::token_peek(c, static_cast<int>(i))))))
        i++;
    if (cc::token_peek(c, static_cast<int>(i))->kind ==
            lex::LexTokenIdentifier &&
        !cc::token_keyword(cc::token_peek(c, static_cast<int>(i))))
        at = cc::token_peek(c, static_cast<int>(i))->loc;
    if (c->o->std == 23)
        cc::report_error(c, at,
                         "a type specifier is required for all declarations");
    else
        cc::report_error(
            c, at,
            "type specifier missing, defaults to 'int'; ISO C99 and later do "
            "not support implicit int [-Wimplicit-int]");
}

CC_PRIVATE bool declaration_specifiers_parse(cc::Context *c,
                                             cc::DeclarationSpecifiers *ds,
                                             bool allow_sc)
{
    int nlong = 0, sgn = 0, base = 0, q = 0;
    unsigned bitwidth = 0;
    bool any = false, cplx = false, c23auto = false;
    cc::AstQualifiedType named = 0;
    bool have_named = false;
    uint32_t atomic = 0; /* the _Atomic qualifier's location */

    memset(ds, 0, sizeof(*ds));
    ds->loc = cc::tok(c)->loc;
    if (c->has_pend) {
        ds->at = c->pend;
        c->has_pend = false;
    }
again:
    for (;;) {
        pp::Ptok *t = cc::tok(c);
        int kw = cc::token_keyword(t);

        if (cc::token_at_standard_attribute(c)) {
            cc::attribute_list_parse(c, &ds->at);
            continue;
        }
        if (!kw) {
            if (cc::token_is_nullability(c, t)) {
                cc::next(c);
                continue;
            }
            if (!have_named && !base && !nlong && !sgn &&
                t->kind == lex::LexTokenIdentifier &&
                cc::symbol_is_typedef_identifier(c, t->id)) {
                uint32_t ts = cc::symbol_lookup(c, t->id);

                if (c->syms[ts].flags & cc::AstSymbolFlagDeprecated)
                    [[unlikely]]
                    cc::deprecated_use_report(c, t->loc, t->id,
                                              &c->attr[c->syms[ts].attrs],
                                              c->syms[ts].loc);
                named = c->syms[ts].ty;
                ds->tdef = ts;
                ds->tdef_loc = t->loc;
                c->syms[ts].flags |=
                    cc::AstSymbolFlagReferenced; /* (-Wunused-local-typedef) */
                have_named = true;
                any = true;
                cc::next(c);
                continue;
            }
            break;
        }
        switch (kw) {
        case cc::KW_typedef:
        case cc::KW_extern:
        case cc::KW_static:
        case cc::KW_auto:
        case cc::KW_register: {
            int sc = 0;
            if (kw == cc::KW_typedef) {
                sc = cc::AstStorageTypedef;
            } else if (kw == cc::KW_extern) {
                sc = cc::AstStorageExtern;
            } else if (kw == cc::KW_static) {
                sc = cc::AstStorageStatic;
            } else if (kw == cc::KW_auto) {
                sc = cc::AstStorageAuto;
            } else {
                sc = cc::AstStorageRegister;
            }

            if (!allow_sc)
                cc::report_error(c, t->loc, "invalid storage class specifier");
            if (kw == cc::KW_auto &&
                c->o->std ==
                    23) { /* C23: maybe type inference (decided at the end) */
                c23auto = true;
                break;
            }
            if (ds->sc && ds->sc != sc) {
                cc::report_error(
                    c, t->loc,
                    "cannot combine with previous '%.*s' declaration specifier",
                    cc::identifier_length(ds->sckw),
                    cc::identifier_string(ds->sckw));
                break;
            }
            ds->sc = sc;
            ds->sckw = static_cast<uint16_t>(kw);
            break;
        }
        case cc::KW_inline:
        case cc::KW___inline__:
        case cc::KW___inline:
            ds->inline_ = true;
            break;
        case cc::KW__Noreturn:
            ds->noreturn = true;
            break;
        case cc::KW__Thread_local:
        case cc::KW___thread:
            ds->thread = true;
            break;
        case cc::KW_constexpr:
            ds->constexpr_ = true;
            if (!allow_sc)
                cc::report_error(c, t->loc,
                                 "type name does not allow constexpr");
            break;
        case cc::KW_const:
        case cc::KW___const__:
        case cc::KW___const:
            q |= cc::AstQualifierConst;
            break;
        case cc::KW_volatile:
        case cc::KW___volatile__:
        case cc::KW___volatile:
            q |= cc::AstQualifierVolatile;
            break;
        case cc::KW_restrict:
        case cc::KW___restrict__:
        case cc::KW___restrict:
            q |= cc::AstQualifierRestrict;
            break;
        case cc::KW__Atomic: {
            uint32_t aloc = t->loc;

            cc::next(c);
            if (cc::token_is(c, lex::LexTokenLeftParen)) {
                uint32_t open = cc::tok(c)->loc;

                cc::next(c);
                cc::AstQualifiedType operand = cc::type_name_parse(c);

                if (cc::type_at(c, operand)->flags & cc::AstTypeFlagAtomic) {
                    cc::report_error(
                        c, aloc,
                        "_Atomic cannot be applied to atomic type '%s'",
                        cc::tyname(c, operand));
                    ds->invalid = true;
                } else if (cc::ast_type_qualifiers(operand)) {
                    cc::report_error(
                        c, aloc,
                        "_Atomic cannot be applied to qualified type '%s'",
                        cc::tyname(c, operand));
                    ds->invalid = true;
                }
                int errors = c->errors;
                named = cc::type_atomic(c, operand, aloc);
                ds->invalid |= c->errors != errors;
                have_named = true;
                cc::token_expect_match(c, lex::LexTokenRightParen, open);
                any = true;
            } else {
                if (aloc) {
                    atomic = aloc;
                } else {
                    atomic = 1;
                } /* the qualifier: applied to the type below */
            }
            continue;
        }
        case cc::KW___attribute__:
        case cc::KW___attribute:
            cc::attribute_list_parse(c, &ds->at);
            continue;
        case cc::KW___extension__:
            break;
        case cc::KW__Alignas: {
            uint32_t a = 0, open = 0, aloc = t->loc;

            cc::next(c);
            open = cc::token_expect_left_paren(c);
            if (cc::token_is_type_start(c, cc::tok(c))) {
                a = cc::type_alignment(c, cc::type_name_parse(c));
            } else {
                I128 v = 0;
                uint32_t vn = 0;

                cc::constant_expression_parse(c, &v, &vn);
                if (v < 0 || common::popcount128(static_cast<common::UInt128>(
                                 v)) > 1) { /* 0: no effect (C11) */
                    diag::Span r = cc::node_range(c, vn);

                    int selected = 0;
                    if (vn) {
                        selected = 1;
                    } else {
                        selected = 0;
                    }
                    cc::report(c, "error", aloc, &r, selected, nullptr, 0,
                               "requested alignment is not a power of 2");
                }
                if (v < 0 ||
                    common::popcount128(static_cast<common::UInt128>(v)) > 1) {
                    a = 0;
                } else {
                    a = static_cast<uint32_t>(v);
                }
            }
            cc::token_expect_match(c, lex::LexTokenRightParen, open);
            common::keep_max(ds->align, a);
            continue;
        }
        case cc::KW__BitInt: {
            I128 width = 0;
            uint32_t loc = t->loc, open = 0;

            if (t->id == cc::KW__ExtInt)
                cc::report_warning(
                    c, "deprecated-type", true, nullptr, loc, nullptr, 0,
                    nullptr, 0,
                    "'_ExtInt' is deprecated; use '_BitInt' instead");
            if (base || have_named || nlong)
                cc::report_error(
                    c, loc,
                    "invalid combination of type specifiers with _BitInt");
            base = cc::KW__BitInt;
            any = true;
            cc::next(c);
            open = cc::token_expect_left_paren(c);
            cc::constant_expression_parse(c, &width, nullptr);
            cc::token_expect_match(c, lex::LexTokenRightParen, open);
            if (width < 1 || width > 8388608) {
                cc::report_error(c, loc,
                                 "_BitInt width must be between 1 and 8388608");
                width = 2;
            }
            bitwidth = static_cast<unsigned>(width);
            continue;
        }
        case cc::KW_void:
        case cc::KW__Bool:
        case cc::KW_char:
        case cc::KW_short:
        case cc::KW_int:
        case cc::KW_float:
        case cc::KW_double:
        case cc::KW___int128:
        case cc::KW__Float16:
        case cc::KW___bf16:
        case cc::KW___fp16:
        case cc::KW___float128:
            if (have_named) {
                if (ds->tagdecl && !base) [[unlikely]] {
                    cc::declaration_specifiers_clash_report(c, ds, 0);
                    continue;
                }
                goto done;
            }
            if ((base || (kw == cc::KW_short && nlong)) &&
                cc::declaration_specifiers_base_clash(
                    c, base, kw, nlong, ds->baseloc, t->loc)) [[unlikely]]
                break;
            if ((sgn | nlong) && kw != cc::KW_int) [[unlikely]] {
                int w = cc::declaration_specifiers_width_sign_report(
                    c, sgn, nlong, kw, ds);

                if (w & cc::CcWidthSignDropSign) {
                    sgn = 0;
                }
                if (w & cc::CcWidthSignDropLong) {
                    nlong = 0;
                }
            }
            if (kw == cc::KW_short)
                ds->baseloc = t->loc;
            base = kw;
            any = true;
            break;
        case cc::KW_long:
            if (have_named) {
                if (ds->tagdecl && !base) [[unlikely]] {
                    cc::declaration_specifiers_tag_width_report(c, ds, kw);
                    continue;
                }
                goto done;
            }
            if (base && cc::declaration_specifiers_late_width_sign(
                            c, base, nlong, true, t->loc, ds)) [[unlikely]]
                break;
            if (!nlong++)
                ds->longloc = t->loc;
            any = true;
            break;
        case cc::KW_signed:
        case cc::KW___signed__:
        case cc::KW___signed:
            if (have_named) {
                if (ds->tagdecl && !base) [[unlikely]] {
                    cc::declaration_specifiers_tag_width_report(c, ds, kw);
                    continue;
                }
                goto done;
            }
            if (base && cc::declaration_specifiers_late_width_sign(
                            c, base, nlong, false, t->loc, ds)) [[unlikely]]
                break;
            ds->sgnloc = t->loc;
            sgn = 1;
            any = true;
            break;
        case cc::KW_unsigned:
            if (have_named) {
                if (ds->tagdecl && !base) [[unlikely]] {
                    cc::declaration_specifiers_tag_width_report(c, ds, kw);
                    continue;
                }
                goto done;
            }
            if (base && cc::declaration_specifiers_late_width_sign(
                            c, base, nlong, false, t->loc, ds)) [[unlikely]]
                break;
            ds->sgnloc = t->loc;
            sgn = -1;
            any = true;
            break;
        case cc::KW__Complex:
        case cc::KW___complex__:
        case cc::KW___complex:
            cplx = true;
            any = true;
            break;
        case cc::KW___auto_type:
            ds->auto_type = true;
            any = true;
            have_named = true;
            named = cc::type_basic(cc::AstTypeInt);
            break;
        case cc::KW_struct:
        case cc::KW_union:
        case cc::KW_enum: {
            int kind = 0;
            if (kw == cc::KW_struct) {
                kind = cc::AstTypeStruct;
            } else if (kw == cc::KW_union) {
                kind = cc::AstTypeUnion;
            } else {
                kind = cc::AstTypeEnum;
            }
            uint32_t loc = t->loc, name = 0, ti = 0;
            Attrs pre = {}, post = {};
            bool body = false;

            if (base && !have_named) [[unlikely]] {
                cc::declaration_specifiers_clash_report(c, ds, base);
                continue;
            }
            if (have_named || base)
                goto done;
            if (sgn | nlong) [[unlikely]] {
                cc::declaration_specifiers_width_sign_report(c, sgn, nlong, kw,
                                                             ds);
                sgn = nlong = 0;
            }
            cc::next(c);
            cc::attribute_list_parse(c, &pre);
            if (cc::token_is(c, lex::LexTokenIdentifier) &&
                !cc::token_keyword(cc::tok(c))) {
                name = cc::tok(c)->id;
                loc = cc::tok(c)->loc;
                cc::next(c);
            }
            body = cc::token_is(c, lex::LexTokenLeftBrace) ||
                   (kind == cc::AstTypeEnum &&
                    cc::token_is(c, lex::LexTokenColon));
            ti = cc::tag_lookup_or_new(
                c, kind, name, loc, body,
                !body && cc::token_is(c, lex::LexTokenSemicolon) &&
                    !c->in_struct);
            if (!body && c->types.tags[ti].depr)
                cc::deprecated_use_report(c, loc, name,
                                          &c->attr[c->types.tags[ti].depr],
                                          c->types.tags[ti].loc);
            if (body) {
                cc::Tag *r = &c->types.tags[ti];

                cc::tag_deprecate(c, ti, &pre);
                if (tag_is_open(c, ti)) {
                    cc::report_error(c, loc, "nested redefinition of '%.*s'",
                                     cc::identifier_length(name),
                                     cc::identifier_string(name));
                    cc::report_note(c, r->loc, "previous definition is here");
                    ti = cc::tag_lookup_or_new(c, kind, 0, loc, true, false);
                } else if ((r->flags & cc::AstRecordFlagComplete) &&
                           kind != cc::AstTypeEnum) {
                    cc::report_error(c, loc, "redefinition of '%.*s'",
                                     cc::identifier_length(name),
                                     cc::identifier_string(name));
                    cc::report_note(c, r->loc, "previous definition is here");
                    /* as clang, the second body defines a tag of its own: parsed
                     * into the first one, "struct S { struct S s; }" would
                     * contain itself */
                    ti = cc::tag_lookup_or_new(c, kind, 0, loc, true, false);
                }
                cc::OpenTag open = {.tag = ti, .outer = c->open_tags};
                c->open_tags = &open;
                if (kind == cc::AstTypeEnum) {
                    cc::attribute_merge(&post, &pre);
                    cc::enum_body_parse(c, ti, &post, loc);
                    c->open_tags = open.outer;
                    cc::declaration_specifiers_tag_body_end(c, kind);
                } else {
                    cc::replay_tag_write(c, ti);
                    c->types.tags[ti].flags |=
                        (pre.packed ? cc::AstRecordFlagPacked : 0) |
                        ((pre.ms_struct || c->ms_struct)
                             ? cc::AstRecordFlagMsStruct
                             : 0) |
                        (pre.gcc_struct ? cc::AstRecordFlagGccStruct : 0);
                    c->types.tags[ti].maxalign = pre.aligned;
                    cc::record_body_parse(c, ti);
                    c->open_tags = open.outer;
                    if (kind == cc::AstTypeUnion && pre.transparent)
                        c->types.ty[c->types.tags[ti].ty].flags |=
                            cc::AstTypeFlagTransparent;
                    cc::declaration_specifiers_tag_body_end(c, kind);
                    if (cc::extension_is_enabled(c, "gnu-empty-struct",
                                                 cc::warning_group_gnu))
                        [[unlikely]] {
                        const cc::Tag *r2 = &c->types.tags[ti];
                        bool named2 = false;

                        for (uint32_t i = 0; i < r2->nfield && !named2; i++)
                            named2 = r2->f[i].name ||
                                     (!r2->f[i].bitfield &&
                                      cc::type_is_record(c, r2->f[i].ty));
                        if (!named2)
                            cc::report_extension(
                                c, "gnu-empty-struct", cc::warning_group_gnu,
                                loc,
                                r2->nfield
                                    ? "%s without named members is a GNU "
                                      "extension"
                                    : "empty %s is a GNU extension",
                                kind == cc::AstTypeUnion ? "union" : "struct");
                    }
                }
            } else {
                ds->tag_bare = true;
            }
            if (kind == cc::AstTypeEnum)
                c->types.tags[ti].flags |= cc::AstRecordFlagEnumDeclared;
            ds->tagdecl = ti;
            named = cc::ast_qualified_type(c->types.tags[ti].ty, 0);
            have_named = true;
            any = true;
            continue;
        }
        case cc::KW_typeof:
        case cc::KW___typeof__:
        case cc::KW___typeof:
        case cc::KW___typeof_unqual__:
            if (have_named || base)
                goto done;
            if (kw == cc::KW_typeof &&
                c->o->std != 23) /* (clang -pedantic: the GNU spelling) */
                cc::report_extension(
                    cc::at_token(c, "typeof"), "language-extension-token",
                    cc::warning_group_pedantic, t->loc, "extension used");
            named = cc::declaration_specifiers_typeof_parse(
                c, kw == cc::KW___typeof_unqual__);
            have_named = true;
            any = true;
            continue;
        default:
            goto done;
        }
        cc::next(c);
    }
done:
    /* any: also a base, width, sign, _Complex or named type */
    if (!any && cc::token_is(c, lex::LexTokenIdentifier) &&
        (q || atomic || ds->sc || ds->inline_ || ds->noreturn || ds->thread))
        [[unlikely]] {
        cc::AstQualifiedType it =
            cc::declaration_specifiers_implicit_int_name(c, ds);

        if (it) {
            if (it != CC_DECLARATION_SPECIFIERS_KEYWORD_ONLY)
                named = it, have_named = any = true;
            goto again;
        }
    }
    ds->has_type = any;
    if (!any && !q && !atomic && !ds->sc && !c23auto && !ds->inline_ &&
        !ds->noreturn && !ds->thread && !ds->align)
        return false;
    if (have_named) {
        ds->ty = named;
        if (ds->tdef && c->syms[ds->tdef].ty != named)
            ds->tdef = 0;
    } else if (base == cc::KW__BitInt) {
        if (bitwidth == 1 && sgn >= 0) {
            cc::report_error(
                c, ds->loc,
                "signed _BitInt must have a bit size of at least 2");
            bitwidth = 2;
        }
        /* (clang: WebAssembly's __BITINT_MAXWIDTH__ is 128) */
        if (bitwidth > 128 && pp::target_is_wasm(c->o->target)) {
            const char *sign = "signed";
            if (sgn < 0)
                sign = "unsigned";
            cc::report_error(
                c, ds->loc,
                "%s _BitInt of bit sizes greater than 128 not supported", sign);
            bitwidth = 128;
        }
        ds->ty = cc::type_bitint(c, bitwidth, sgn < 0);
    } else if (base == cc::KW_void) {
        ds->ty = cc::type_basic(cc::AstTypeVoid);
    } else if (base == cc::KW__Bool) {
        ds->ty = cc::type_basic(cc::AstTypeBool);
    } else if (base == cc::KW_float) {
        ds->ty = cc::type_basic(cc::AstTypeFloat);
    } else if (base == cc::KW___bf16) {
        /* (clang: WebAssembly has neither __bf16 nor _Float16; __fp16, which
           is only stored, it has) */
        if (pp::target_is_wasm(c->o->target))
            cc::report_error(c, ds->loc,
                             "__bf16 is not supported on this target");
        ds->ty = cc::type_basic(cc::AstTypeBfloat16);
    } else if (base == cc::KW__Float16 || base == cc::KW___fp16) {
        if (base == cc::KW__Float16 && pp::target_is_wasm(c->o->target))
            cc::report_error(c, ds->loc,
                             "_Float16 is not supported on this target");
        ds->ty = cc::type_basic(cc::AstTypeFloat16);
    } else if (base == cc::KW_double) {
        int selected_2 = 0;
        if (nlong) {
            selected_2 = cc::AstTypeLongDouble;
        } else {
            selected_2 = cc::AstTypeDouble;
        }
        ds->ty = cc::type_basic(selected_2);
    } else if (base == cc::KW___float128) {
        /* (WebAssembly's long double has the same format: taken for one) */
        if (!cc::target_is_x86_64(c) && !cc::target_is_wasm(c))
            cc::report_error(c, ds->loc,
                             "__float128 is not supported on this target");
        ds->ty =
            cc::type_basic(cc::target_is_x86_64(c) ? cc::AstTypeFloat128
                                                   : cc::AstTypeLongDouble);
    } else {
        if (!any) [[unlikely]] {
            if (c23auto && !nlong && !sgn && !cplx) {
                /* C23: 'auto' without a type specifier infers the type, as __auto_type */
                ds->auto_type = true;
            } else if (!c->o->implicit_int &&
                       !pp::location_is_in_system_header(c->p, ds->loc))
                cc::declaration_specifiers_implicit_int_error(c);
        }
        ds->ty = cc::declaration_specifiers_integer_type(c, nlong, sgn, base,
                                                         ds->loc);
    }
    if (c23auto && !ds->auto_type && !ds->sc)
        [[unlikely]] /* C23 "auto int x": the storage class */
        ds->sc = cc::AstStorageAuto, ds->sckw = cc::KW_auto;
    if (cplx) {
        if (!base && !nlong && !sgn && !have_named)
            ds->ty = cc::type_basic(
                cc::AstTypeDouble); /* plain _Complex: double (GNU) */
        if (cc::type_is_integer(c, ds->ty) && cc::type_at(c, ds->ty)->n)
            cc::report_error(c, ds->loc, "'_Complex _BitInt' is invalid");
        else if (cc::type_kind(c, ds->ty) == cc::AstTypeBfloat16)
            cc::report_error(c, ds->loc, "_Complex __bf16 is invalid");
        else if (!cc::type_is_arithmetic(c, ds->ty))
            cc::report_error(c, ds->loc,
                             "_Complex requires an arithmetic element type");
        else
            ds->ty = cc::type_complex(c, ds->ty);
    }
    if (ds->at.mode) {
        int k = cc::attribute_mode_kind(c, ds->at.mode,
                                        cc::type_is_signed(c, ds->ty));

        if (k)
            ds->ty = cc::type_basic(k);
    }
    if (atomic)
        ds->ty = cc::type_atomic(c, ds->ty, atomic);
    ds->ty = cc::type_qualify(c, ds->ty, q);
    if (ds->inline_ && c->o->gnu89_inline)
        ds->at.gnu_inline = 1; /* -std=gnu89: gnu_inline semantics */
    return true;
}

} // namespace cc
