/* vcc front end: declaration specifiers, tags and typeof */
module;

#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "common/attributes.h"
#include "common/literal.h"

module cc;

import :internal;

extern "C++" {

namespace cc
{

/* const, volatile, restrict in any spelling */
static bool token_kind_is_qualifier(int k)
{
    return k == KW_const || k == KW___const__ || k == KW___const ||
           k == KW_volatile || k == KW___volatile__ || k == KW___volatile ||
           k == KW_restrict || k == KW___restrict__ || k == KW___restrict;
}

/* an identifier where a type name must be: clang's "unknown type name" (with typo
   correction among the typedefs and the type keywords), then on as if it were the
   correction (or int); a keyword is parsed as written so (allow_sc: storage classes) */
void declaration_specifiers_unknown_type_report(Context *c,
                                                DeclarationSpecifiers *ds,
                                                bool allow_sc)
{
    bool ud = c->undecl_ty;
    uint32_t kw = 0, loc = tok(c)->loc, s = 0;

    c->undecl_ty = 0;
    s = undeclared_report(
        c, ud ? "use of undeclared identifier" : "unknown type name",
        tok(c)->id, loc, true, ud ? 0 : CcTypoKeywordsType, ud ? nullptr : &kw);
    if (ud)
        kw = 0;

    if (kw) {
        tok(c)->id = kw;
        if (declaration_specifiers_parse(c, ds, allow_sc))
            return;
    }
    next(c);
    memset(ds, 0, sizeof(*ds));
    if (s) {
        ds->ty = c->syms[s].ty;
    } else {
        ds->ty = type_basic(AstTypeInt);
    }
    ds->loc = loc;
    ds->has_type = true;
    ds->invalid = !s;
}

bool token_is_type_start(Context *c, const pp::Ptok *t)
{
    if (t->kind != lex::LexTokenIdentifier)
        return false;
    if (t->id < KwEnd && keyword_map[t->id])
        return keyword_class[keyword_map[t->id]] & CcKeywordClassStartsType;
    return symbol_is_typedef_identifier(c, t->id);
}

bool token_is_declaration_start(Context *c, const pp::Ptok *t)
{
    if (t->kind != lex::LexTokenIdentifier)
        return false;
    if (t->id < KwEnd && keyword_map[t->id])
        return keyword_class[keyword_map[t->id]] &
               CcKeywordClassStartsDeclaration;
    return symbol_is_typedef_identifier(c, t->id);
}

uint32_t tag_new(Context *c, int kind, uint32_t name, uint32_t loc)
{
    uint32_t ti = c->types.ntag++, t = 0;
    Tag *r = &c->types.tags[ti];

    memset(r, 0, sizeof(*r));
    r->name = name;
    r->loc = loc;
    t = type_new(c, kind);
    c->types.ty[t].aux = ti;
    c->types.ty[t].align = 1;
    if (kind == AstTypeEnum) {
        c->types.ty[t].base = type_basic(AstTypeUnsignedInt);
        c->types.ty[t].size = 4;
        c->types.ty[t].align = 4;
        r->flags |= AstRecordFlagEnum;
    }
    if (kind == AstTypeUnion)
        r->flags |= AstRecordFlagUnion;
    r->ty = t;
    return ti;
}

/* the body of tag ti is being parsed */
static bool tag_is_open(const Context *c, uint32_t ti)
{
    for (const OpenTag *open = c->open_tags; open; open = open->outer)
        if (open->tag == ti)
            return true;
    return false;
}

/* tag binding for "struct S" (define: in the current scope only) */
static uint32_t tag_lookup_or_new(Context *c, int kind, uint32_t name,
                                  uint32_t loc, bool define, bool bare_decl)
{
    uint32_t s = 0;
    if (name) {
        s = tag_lookup(c, name);
    } else {
        s = 0;
    }

    if (s) {
        Sym *y = &c->syms[s];
        auto ti = static_cast<uint32_t>(y->val);
        int k = c->types.ty[c->types.tags[ti].ty].kind;

        if ((define || bare_decl) && y->depth != c->depth)
            s = 0; /* a new tag in this scope shadows the outer one */
        else {
            if (k != kind)
                report_error(c, loc,
                             "use of '%.*s' with tag type that does not "
                             "match previous declaration",
                             identifier_length(name), identifier_string(name));
            return ti;
        }
    }
    {
        uint32_t ti = tag_new(c, kind, name, loc);

        if (kind == AstTypeEnum && !define) /* (clang -pedantic) */
            report_extension(
                c, "pedantic", nullptr, loc,
                "ISO C forbids forward references to 'enum' types");
        if (name && c->in_proto)
            report_warning(c, "visibility", true, nullptr, loc, nullptr, 0,
                           nullptr, 0,
                           "declaration of '%s %.*s' will not be visible "
                           "outside of this function",
                           kind == AstTypeStruct  ? "struct"
                           : kind == AstTypeUnion ? "union"
                                                  : "enum",
                           identifier_length(name), identifier_string(name));
        if (name) {
            uint32_t ns =
                symbol_new(c, CcSymbolNamespaceTag, name,
                           ast_qualified_type(c->types.tags[ti].ty, 0), loc);

            c->syms[ns].val = ti;
            symbol_bind(c, ns);
            scope_prototype_bindings_save(c, ns);
        }
        return ti;
    }
}

static AstQualifiedType declaration_specifiers_integer_type(Context *c,
                                                            int nlong, int sgn,
                                                            int base,
                                                            uint32_t loc)
{
    (void)c;
    switch (base) {
    case KW_char: {
        int selected = 0;
        if (sgn == 0) {
            selected = AstTypeChar;
        } else if (sgn > 0) {
            selected = AstTypeSignedChar;
        } else {
            selected = AstTypeUnsignedChar;
        }
        return type_basic(selected);
    }
    case KW_short: {
        int selected_2 = 0;
        if (sgn < 0) {
            selected_2 = AstTypeUnsignedShort;
        } else {
            selected_2 = AstTypeShort;
        }
        return type_basic(selected_2);
    }
    case KW___int128: {
        int selected_3 = 0;
        if (sgn < 0) {
            selected_3 = AstTypeUint128;
        } else {
            selected_3 = AstTypeInt128;
        }
        return type_basic(selected_3);
    }
    default:
        if (nlong == 1) {
            int selected_4 = 0;
            if (sgn < 0) {
                selected_4 = AstTypeUnsignedLong;
            } else {
                selected_4 = AstTypeLong;
            }
            return type_basic(selected_4);
        }
        if (nlong >= 2) {
            if (nlong > 2)
                report_error(c, loc, "'long long long' is invalid");
            int selected_5 = 0;
            if (sgn < 0) {
                selected_5 = AstTypeUnsignedLongLong;
            } else {
                selected_5 = AstTypeLongLong;
            }
            return type_basic(selected_5);
        }
        int selected_6 = 0;
        if (sgn < 0) {
            selected_6 = AstTypeUnsignedInt;
        } else {
            selected_6 = AstTypeInt;
        }
        return type_basic(selected_6);
    }
}

/* A variably modified typeof expression is evaluated once. Fresh capture
   nodes read the original dimensions' saved values after that evaluation,
   even when the operand changes their bound variables. */
static AstQualifiedType
declaration_specifiers_typeof_evaluated(Context *c, AstQualifiedType ty,
                                        uint32_t *operand, uint32_t loc)
{
    Ctype t = *type_at(c, ty);
    bool changed = false;

    if (t.kind != AstTypePointer && t.kind != AstTypeArray)
        return ty;
    if (t.kind == AstTypeArray && (t.flags & AstTypeFlagVla) && t.n) {
        AstQualifiedType dimension = type_vla(c, type_basic(AstTypeChar), t.n);

        t.n = node_new_operands(c, AstNodeSizeofVla, c->t_size, loc, *operand,
                                dimension);
        *operand = 0;
        changed = true;
    }
    AstQualifiedType base =
        declaration_specifiers_typeof_evaluated(c, t.base, operand, loc);

    if (!changed && base == t.base)
        return ty;
    t.base = base;
    return ast_qualified_type(type_intern(c, &t), ast_type_qualifiers(ty));
}

static AstQualifiedType declaration_specifiers_typeof_parse(Context *c,
                                                            bool unqual)
{
    AstQualifiedType t = 0;
    uint32_t open = 0;

    next(c);
    uint32_t loc = tok(c)->loc; /* clang: at the '(' */

    open = token_expect_left_paren(c);
    if (token_is_type_start(c, tok(c))) {
        t = type_name_parse(c);
    } else {
        uint32_t n = 0;

        c->unevaluated++;
        n = expr(c);
        c->unevaluated--;
        if (node_bitfield(c, n))
            report_error(c, loc,
                         "invalid application of 'typeof' to bit-field");
        t = declaration_specifiers_typeof_evaluated(c, node_at(c, n)->ty, &n,
                                                    loc);
    }
    token_expect_match(c, lex::LexTokenRightParen, open);
    if (unqual) {
        return ast_type_unqualified(t);
    }
    return t;
}

/* a token that may follow the name in a declarator (clang's
   isValidAfterIdentifierInDeclarator): "static x = 4" is implicit int, not a typo */
static bool token_is_valid_after_declarator_identifier(const pp::Ptok *t)
{
    int kw = token_keyword(t);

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
        return kw == KW_asm || kw == KW___asm__ || kw == KW___asm;
    }
}

/* clang: signed/unsigned or long on a type that has none: "'void' cannot be signed or
   unsigned", "'long struct' is invalid"; returns CC_WIDTH_SIGN_DROP_SIGN / CC_WIDTH_SIGN_DROP_LONG for what to drop
   (on as the type without them).  No pointers: sgn and nlong stay in registers */
enum { CcWidthSignDropSign = 1, CcWidthSignDropLong = 2 };
static VNOINLINE VCOLD int
declaration_specifiers_width_sign_report(Context *c, int sgn, int nlong, int kw,
                                         DeclarationSpecifiers *ds)
{
    int r = 0;

    if (sgn && kw != KW_int && kw != KW_char && kw != KW_short &&
        kw != KW___int128) {
        report_error(c, ds->sgnloc, "'%.*s' cannot be signed or unsigned",
                     identifier_length(kw), identifier_string(kw));
        r |= CcWidthSignDropSign;
    }
    if (nlong && kw != KW_int && !(kw == KW_double && nlong == 1)) {
        report_error(c, ds->longloc, "'%s%.*s' is invalid",
                     nlong > 1 ? "long long " : "long ", identifier_length(kw),
                     identifier_string(kw));
        r |= CcWidthSignDropLong;
    }
    ds->invalid |=
        r != 0; /* clang: an invalid type, the declaration is invalid */
    return r;
}

/* signed/unsigned or long (lng) after the base type specifier base: clang's errors;
   true if it is dropped */
static VNOINLINE VCOLD bool
declaration_specifiers_late_width_sign(Context *c, int base, int nlong,
                                       bool lng, uint32_t loc,
                                       DeclarationSpecifiers *ds)
{
    if (lng) {
        if (base == KW_int || (base == KW_double && !nlong))
            return false;
        if (base == KW_short)
            report_error(
                c, loc,
                "cannot combine with previous 'short' declaration specifier");
        else
            report_error(c, loc, "'long %.*s' is invalid",
                         identifier_length(base), identifier_string(base)),
                ds->invalid = true;
        return true;
    }
    if (base == KW_int || base == KW_char || base == KW_short ||
        base == KW___int128 || base == KW__BitInt)
        return false;
    report_error(c, loc, "'%.*s' cannot be signed or unsigned",
                 identifier_length(base), identifier_string(base));
    ds->invalid = true;
    return true;
}

/* long/short/signed/unsigned after a struct, union or enum specifier: clang's error,
   the word dropped, the declaration invalid */
static void declaration_specifiers_tag_semicolon_recover(Context *c, int kind);

/* "struct S" ending its line and a type specifier starting the next: clang's
   missing ';' (a forward declaration), checked here, where vcc's own error would
   be, so that the many "struct S" of a valid TU pay nothing for it */
static bool
declaration_specifiers_tag_ends_line(Context *c,
                                     const DeclarationSpecifiers *ds)
{
    if (!ds->tag_bare || !(tok(c)->flags & lex::LexTokenFlagLineStart) ||
        c->in_tyname)
        return false;
    declaration_specifiers_tag_semicolon_recover(
        c, type_kind(c, ast_qualified_type(c->types.tags[ds->tagdecl].ty, 0)));
    return true;
}

static VNOINLINE VCOLD void
declaration_specifiers_tag_width_report(Context *c, DeclarationSpecifiers *ds,
                                        int kw)
{
    int k = type_kind(c, ast_qualified_type(c->types.tags[ds->tagdecl].ty, 0));
    const char *tn = nullptr;
    if (k == AstTypeEnum) {
        tn = "enum";
    } else if (k == AstTypeUnion) {
        tn = "union";
    } else {
        tn = "struct";
    }

    if (declaration_specifiers_tag_ends_line(c, ds))
        return;
    if (kw == KW_long || kw == KW_short)
        report_error(c, tok(c)->loc, "'%.*s %s' is invalid",
                     identifier_length(kw), identifier_string(kw), tn);
    else
        report_error(c, tok(c)->loc, "'%s' cannot be signed or unsigned", tn);
    ds->invalid = true;
    next(c);
}

/* a second base type specifier kw after base (or short after long): clang's errors;
   true to go on without kw ("short int" too, which is fine) */
static VNOINLINE bool declaration_specifiers_base_clash(Context *c, int base,
                                                        int kw, int nlong,
                                                        uint32_t baseloc,
                                                        uint32_t loc)
{
    if (kw == KW_short && nlong) {
        report_error(
            c, loc,
            "cannot combine with previous 'long' declaration specifier");
        return true;
    }
    if (base == KW_short && kw != KW_int && kw != KW_short) {
        /* clang: short is a width, "short double" one invalid type */
        report_error(c, baseloc, "'short %.*s' is invalid",
                     identifier_length(kw), identifier_string(kw));
        return false;
    }
    if (kw == KW_short && base != KW_int) {
        report_error(c, loc, "'short %.*s' is invalid", identifier_length(base),
                     identifier_string(base));
        return true;
    }
    if (!(base == KW_int && kw == KW_short) &&
        !(kw == KW_int && base == KW_short) &&
        !(base == KW_double && kw == KW_double)) {
        report_error(
            c, loc, "cannot combine with previous '%.*s' declaration specifier",
            identifier_length(base), identifier_string(base));
        return true; /* clang: on with the first */
    }
    return kw == KW_int;
}

/* clang's isValidAfterTypeSpecifier (C): what may follow "struct S { ... }" */
static VNOINLINE VCOLD bool
declaration_specifiers_is_valid_after_tag(Context *c)
{
    const pp::Ptok *t = tok(c);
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
    kw = token_keyword(t);
    switch (kw) {
    case 0:
    case KW___attribute__:
    case KW___attribute:
        return true;
    case KW_const:
    case KW___const__:
    case KW___const:
    case KW_volatile:
    case KW___volatile__:
    case KW___volatile:
    case KW_restrict:
    case KW___restrict__:
    case KW___restrict:
    case KW__Atomic:
    case KW_inline:
    case KW___inline__:
    case KW___inline:
    case KW_static:
    case KW_extern:
    case KW_typedef:
    case KW_register:
    case KW_auto:
    case KW__Thread_local:
    case KW_constexpr: {
        /* likely the next declaration's, unless a type specifier follows (isKnownToBeTypeSpecifier) */
        const pp::Ptok *n = token_peek(c, 1);
        int k = 0;
        if (n->kind == lex::LexTokenIdentifier) {
            k = token_keyword(n);
        } else {
            k = 0;
        }

        return !(k && (keyword_class[k] & CcKeywordClassStartsType) &&
                 !(k == KW_const || k == KW___const__ || k == KW___const ||
                   k == KW_volatile || k == KW___volatile__ ||
                   k == KW___volatile || k == KW_restrict ||
                   k == KW___restrict__ || k == KW___restrict ||
                   k == KW__Atomic || k == KW__Alignas ||
                   k == KW___attribute__ || k == KW___attribute));
    }
    default:
        return false;
    }
}

/* clang: "struct S { ... }" (or "struct S" at the end of a line) followed by what
   cannot follow a type specifier is a missing ';': reported at the end of the
   previous token, with the insertion, and parsing goes on as if it were there */
static VNOINLINE VCOLD void
declaration_specifiers_tag_semicolon_recover(Context *c, int kind)
{
    uint32_t e = 0;
    if (c->previous.flags & pp::PpTokenFlagFromMacro) {
        e = tok(c)->loc;
    } else {
        e = pp::token_end_find(c->p, c->previous.loc);
    }
    diag::Fixit fx = {
        .b = e,
        .e = e,
        .s = ";",
        .app =
            diag::ApplicabilityMaybe}; /* (a guess: often two names in a row) */
    pp::Ptok *t = c->tk;

    const char *selected = nullptr;
    if (kind == AstTypeEnum) {
        selected = "enum";
    } else if (kind == AstTypeUnion) {
        selected = "union";
    } else {
        selected = "struct";
    }
    report(c, "error", e, nullptr, 0, &fx,
           !(c->previous.flags & pp::PpTokenFlagFromMacro),
           "expected ';' after %s", selected);
    token_peek(c, 0);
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
static VNOINLINE void declaration_specifiers_tag_body_end(Context *c, int kind)
{
    if (token_is(c, lex::LexTokenSemicolon) || c->in_tyname ||
        declaration_specifiers_is_valid_after_tag(c)) [[likely]]
        return;
    declaration_specifiers_tag_semicolon_recover(c, kind);
}

/* "int struct S x", "struct S int x": clang's error at the second one, which is
   skipped (a tag's name and body too); the declaration goes on with the first */
static VNOINLINE VCOLD void
declaration_specifiers_clash_report(Context *c, const DeclarationSpecifiers *ds,
                                    int base)
{
    const pp::Ptok *t = tok(c);
    int kw = token_keyword(t);

    if (!base && declaration_specifiers_tag_ends_line(c, ds))
        return;
    if (base)
        report_error(
            c, t->loc,
            "cannot combine with previous '%.*s' declaration specifier",
            identifier_length(base), identifier_string(base));
    else
        report_error(
            c, t->loc,
            "cannot combine with previous '%s' declaration specifier",
            type_kind(c, ast_qualified_type(c->types.tags[ds->tagdecl].ty,
                                            0)) == AstTypeEnum
                ? "enum"
            : type_kind(c, ast_qualified_type(c->types.tags[ds->tagdecl].ty,
                                              0)) == AstTypeUnion
                ? "union"
                : "struct");
    next(c);
    if (kw == KW_struct || kw == KW_union || kw == KW_enum) {
        Attrs a = {};

        attribute_list_parse(c, &a);
        if (token_is(c, lex::LexTokenIdentifier) && !token_keyword(tok(c)))
            next(c);
        if (token_is(c, lex::LexTokenLeftBrace))
            token_skip_balanced(c);
    }
}

/* clang's ParseImplicitInt: "static in f(void)", "const unsigne long *p": after
   specifiers without a type, an unknown name where only a type fits is an unknown
   type name.  0: not one; CC_DECLARATION_SPECIFIERS_KEYWORD_ONLY: a keyword typo, rewritten; else the type */
#define CC_DECLARATION_SPECIFIERS_KEYWORD_ONLY ((cc::AstQualifiedType)~0u)
static VNOINLINE VCOLD AstQualifiedType
declaration_specifiers_implicit_int_name(Context *c, DeclarationSpecifiers *ds)
{
    pp::Ptok *t = nullptr;
    uint32_t kwc = 0, s = 0;

    if (token_keyword(tok(c)) ||
        token_is_valid_after_declarator_identifier(token_peek(c, 1)))
        return 0;
    t = tok(c);
    s = undeclared_report(c, "unknown type name", t->id, t->loc, true,
                          CcTypoKeywordsType, &kwc);
    if (kwc) {
        t->id = kwc; /* on as the keyword */
        return CC_DECLARATION_SPECIFIERS_KEYWORD_ONLY;
    }
    next(c);
    ds->invalid = !s;
    if (s) {
        return c->syms[s].ty;
    }
    return type_basic(AstTypeInt);
}

/* no type specifier: clang reports it at the declarator's name ("static *p", "volatile (v)") */
static VNOINLINE VCOLD void
declaration_specifiers_implicit_int_error(Context *c)
{
    uint32_t i = 0, at = tok(c)->loc;

    /* Context::tk holds 4 tokens: peek no further than tk[3] */
    while (
        i < 3 &&
        (token_peek(c, static_cast<int>(i))->kind == lex::LexTokenStar ||
         token_peek(c, static_cast<int>(i))->kind == lex::LexTokenLeftParen ||
         token_kind_is_qualifier(
             token_keyword(token_peek(c, static_cast<int>(i))))))
        i++;
    if (token_peek(c, static_cast<int>(i))->kind == lex::LexTokenIdentifier &&
        !token_keyword(token_peek(c, static_cast<int>(i))))
        at = token_peek(c, static_cast<int>(i))->loc;
    if (c->o->std == 23)
        report_error(c, at,
                     "a type specifier is required for all declarations");
    else
        report_error(
            c, at,
            "type specifier missing, defaults to 'int'; ISO C99 and later do "
            "not support implicit int [-Wimplicit-int]");
}

bool declaration_specifiers_parse(Context *c, DeclarationSpecifiers *ds,
                                  bool allow_sc)
{
    int nlong = 0, sgn = 0, base = 0, q = 0;
    unsigned bitwidth = 0;
    bool any = false, cplx = false, c23auto = false;
    AstQualifiedType named = 0;
    bool have_named = false;
    uint32_t atomic = 0; /* the _Atomic qualifier's location */

    memset(ds, 0, sizeof(*ds));
    ds->loc = tok(c)->loc;
    if (c->has_pend) {
        ds->at = c->pend;
        c->has_pend = false;
    }
again:
    for (;;) {
        pp::Ptok *t = tok(c);
        int kw = token_keyword(t);

        if (token_at_standard_attribute(c)) {
            attribute_list_parse(c, &ds->at);
            continue;
        }
        if (!kw) {
            if (token_is_nullability(c, t)) {
                next(c);
                continue;
            }
            if (!have_named && !base && !nlong && !sgn &&
                t->kind == lex::LexTokenIdentifier &&
                symbol_is_typedef_identifier(c, t->id)) {
                uint32_t ts = symbol_lookup(c, t->id);

                if (c->syms[ts].flags & AstSymbolFlagDeprecated) [[unlikely]]
                    deprecated_use_report(c, t->loc, t->id,
                                          &c->attr[c->syms[ts].attrs],
                                          c->syms[ts].loc);
                named = c->syms[ts].ty;
                ds->tdef = ts;
                ds->tdef_loc = t->loc;
                c->syms[ts].flags |=
                    AstSymbolFlagReferenced; /* (-Wunused-local-typedef) */
                have_named = true;
                any = true;
                next(c);
                continue;
            }
            break;
        }
        switch (kw) {
        case KW_typedef:
        case KW_extern:
        case KW_static:
        case KW_auto:
        case KW_register: {
            int sc = 0;
            if (kw == KW_typedef) {
                sc = AstStorageTypedef;
            } else if (kw == KW_extern) {
                sc = AstStorageExtern;
            } else if (kw == KW_static) {
                sc = AstStorageStatic;
            } else if (kw == KW_auto) {
                sc = AstStorageAuto;
            } else {
                sc = AstStorageRegister;
            }

            if (!allow_sc)
                report_error(c, t->loc, "invalid storage class specifier");
            if (kw == KW_auto &&
                c->o->std ==
                    23) { /* C23: maybe type inference (decided at the end) */
                c23auto = true;
                break;
            }
            if (ds->sc && ds->sc != sc) {
                report_error(
                    c, t->loc,
                    "cannot combine with previous '%.*s' declaration specifier",
                    identifier_length(ds->sckw), identifier_string(ds->sckw));
                break;
            }
            ds->sc = sc;
            ds->sckw = static_cast<uint16_t>(kw);
            break;
        }
        case KW_inline:
        case KW___inline__:
        case KW___inline:
            ds->inline_ = true;
            break;
        case KW__Noreturn:
            ds->noreturn = true;
            break;
        case KW__Thread_local:
        case KW___thread:
            ds->thread = true;
            break;
        case KW_constexpr:
            ds->constexpr_ = true;
            if (!allow_sc)
                report_error(c, t->loc, "type name does not allow constexpr");
            break;
        case KW_const:
        case KW___const__:
        case KW___const:
            q |= AstQualifierConst;
            break;
        case KW_volatile:
        case KW___volatile__:
        case KW___volatile:
            q |= AstQualifierVolatile;
            break;
        case KW_restrict:
        case KW___restrict__:
        case KW___restrict:
            q |= AstQualifierRestrict;
            break;
        case KW__Atomic: {
            uint32_t aloc = t->loc;

            next(c);
            if (token_is(c, lex::LexTokenLeftParen)) {
                uint32_t open = tok(c)->loc;

                next(c);
                AstQualifiedType operand = type_name_parse(c);

                if (type_at(c, operand)->flags & AstTypeFlagAtomic) {
                    report_error(
                        c, aloc,
                        "_Atomic cannot be applied to atomic type '%s'",
                        tyname(c, operand));
                    ds->invalid = true;
                } else if (ast_type_qualifiers(operand)) {
                    report_error(
                        c, aloc,
                        "_Atomic cannot be applied to qualified type '%s'",
                        tyname(c, operand));
                    ds->invalid = true;
                }
                int errors = c->errors;
                named = type_atomic(c, operand, aloc);
                ds->invalid |= c->errors != errors;
                have_named = true;
                token_expect_match(c, lex::LexTokenRightParen, open);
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
        case KW___attribute__:
        case KW___attribute:
            attribute_list_parse(c, &ds->at);
            continue;
        case KW___extension__:
            break;
        case KW__Alignas: {
            uint32_t a = 0, open = 0, aloc = t->loc;

            next(c);
            open = token_expect_left_paren(c);
            if (token_is_type_start(c, tok(c))) {
                a = type_alignment(c, type_name_parse(c));
            } else {
                I128 v = 0;
                uint32_t vn = 0;

                constant_expression_parse(c, &v, &vn);
                if (v < 0 || common::popcount128(static_cast<common::UInt128>(
                                 v)) > 1) { /* 0: no effect (C11) */
                    diag::Span r = node_range(c, vn);

                    int selected = 0;
                    if (vn) {
                        selected = 1;
                    } else {
                        selected = 0;
                    }
                    report(c, "error", aloc, &r, selected, nullptr, 0,
                           "requested alignment is not a power of 2");
                }
                if (v < 0 ||
                    common::popcount128(static_cast<common::UInt128>(v)) > 1) {
                    a = 0;
                } else {
                    a = static_cast<uint32_t>(v);
                }
            }
            token_expect_match(c, lex::LexTokenRightParen, open);
            common::keep_max(ds->align, a);
            continue;
        }
        case KW__BitInt: {
            I128 width = 0;
            uint32_t loc = t->loc, open = 0;

            if (t->id == KW__ExtInt)
                report_warning(
                    c, "deprecated-type", true, nullptr, loc, nullptr, 0,
                    nullptr, 0,
                    "'_ExtInt' is deprecated; use '_BitInt' instead");
            if (base || have_named || nlong)
                report_error(
                    c, loc,
                    "invalid combination of type specifiers with _BitInt");
            base = KW__BitInt;
            any = true;
            next(c);
            open = token_expect_left_paren(c);
            constant_expression_parse(c, &width, nullptr);
            token_expect_match(c, lex::LexTokenRightParen, open);
            if (width < 1 || width > 8388608) {
                report_error(c, loc,
                             "_BitInt width must be between 1 and 8388608");
                width = 2;
            }
            bitwidth = static_cast<unsigned>(width);
            continue;
        }
        case KW_void:
        case KW__Bool:
        case KW_char:
        case KW_short:
        case KW_int:
        case KW_float:
        case KW_double:
        case KW___int128:
        case KW__Float16:
        case KW___bf16:
        case KW___fp16:
        case KW___float128:
            if (have_named) {
                if (ds->tagdecl && !base) [[unlikely]] {
                    declaration_specifiers_clash_report(c, ds, 0);
                    continue;
                }
                goto done;
            }
            if ((base || (kw == KW_short && nlong)) &&
                declaration_specifiers_base_clash(
                    c, base, kw, nlong, ds->baseloc, t->loc)) [[unlikely]]
                break;
            if ((sgn | nlong) && kw != KW_int) [[unlikely]] {
                int w = declaration_specifiers_width_sign_report(c, sgn, nlong,
                                                                 kw, ds);

                if (w & CcWidthSignDropSign) {
                    sgn = 0;
                }
                if (w & CcWidthSignDropLong) {
                    nlong = 0;
                }
            }
            if (kw == KW_short)
                ds->baseloc = t->loc;
            base = kw;
            any = true;
            break;
        case KW_long:
            if (have_named) {
                if (ds->tagdecl && !base) [[unlikely]] {
                    declaration_specifiers_tag_width_report(c, ds, kw);
                    continue;
                }
                goto done;
            }
            if (base && declaration_specifiers_late_width_sign(
                            c, base, nlong, true, t->loc, ds)) [[unlikely]]
                break;
            if (!nlong++)
                ds->longloc = t->loc;
            any = true;
            break;
        case KW_signed:
        case KW___signed__:
        case KW___signed:
            if (have_named) {
                if (ds->tagdecl && !base) [[unlikely]] {
                    declaration_specifiers_tag_width_report(c, ds, kw);
                    continue;
                }
                goto done;
            }
            if (base && declaration_specifiers_late_width_sign(
                            c, base, nlong, false, t->loc, ds)) [[unlikely]]
                break;
            ds->sgnloc = t->loc;
            sgn = 1;
            any = true;
            break;
        case KW_unsigned:
            if (have_named) {
                if (ds->tagdecl && !base) [[unlikely]] {
                    declaration_specifiers_tag_width_report(c, ds, kw);
                    continue;
                }
                goto done;
            }
            if (base && declaration_specifiers_late_width_sign(
                            c, base, nlong, false, t->loc, ds)) [[unlikely]]
                break;
            ds->sgnloc = t->loc;
            sgn = -1;
            any = true;
            break;
        case KW__Complex:
        case KW___complex__:
        case KW___complex:
            cplx = true;
            any = true;
            break;
        case KW___auto_type:
            ds->auto_type = true;
            any = true;
            have_named = true;
            named = type_basic(AstTypeInt);
            break;
        case KW_struct:
        case KW_union:
        case KW_enum: {
            int kind = 0;
            if (kw == KW_struct) {
                kind = AstTypeStruct;
            } else if (kw == KW_union) {
                kind = AstTypeUnion;
            } else {
                kind = AstTypeEnum;
            }
            uint32_t loc = t->loc, name = 0, ti = 0;
            Attrs pre = {}, post = {};
            bool body = false;

            if (base && !have_named) [[unlikely]] {
                declaration_specifiers_clash_report(c, ds, base);
                continue;
            }
            if (have_named || base)
                goto done;
            if (sgn | nlong) [[unlikely]] {
                declaration_specifiers_width_sign_report(c, sgn, nlong, kw, ds);
                sgn = nlong = 0;
            }
            next(c);
            attribute_list_parse(c, &pre);
            if (token_is(c, lex::LexTokenIdentifier) &&
                !token_keyword(tok(c))) {
                name = tok(c)->id;
                loc = tok(c)->loc;
                next(c);
            }
            body = token_is(c, lex::LexTokenLeftBrace) ||
                   (kind == AstTypeEnum && token_is(c, lex::LexTokenColon));
            ti = tag_lookup_or_new(
                c, kind, name, loc, body,
                !body && token_is(c, lex::LexTokenSemicolon) && !c->in_struct);
            if (!body && c->types.tags[ti].depr)
                deprecated_use_report(c, loc, name,
                                      &c->attr[c->types.tags[ti].depr],
                                      c->types.tags[ti].loc);
            if (body) {
                Tag *r = &c->types.tags[ti];

                tag_deprecate(c, ti, &pre);
                if (tag_is_open(c, ti)) {
                    report_error(c, loc, "nested redefinition of '%.*s'",
                                 identifier_length(name),
                                 identifier_string(name));
                    report_note(c, r->loc, "previous definition is here");
                    ti = tag_lookup_or_new(c, kind, 0, loc, true, false);
                } else if ((r->flags & AstRecordFlagComplete) &&
                           kind != AstTypeEnum) {
                    report_error(c, loc, "redefinition of '%.*s'",
                                 identifier_length(name),
                                 identifier_string(name));
                    report_note(c, r->loc, "previous definition is here");
                    /* as clang, the second body defines a tag of its own: parsed
                     * into the first one, "struct S { struct S s; }" would
                     * contain itself */
                    ti = tag_lookup_or_new(c, kind, 0, loc, true, false);
                }
                OpenTag open = {.tag = ti, .outer = c->open_tags};
                c->open_tags = &open;
                if (kind == AstTypeEnum) {
                    attribute_merge(&post, &pre);
                    enum_body_parse(c, ti, &post, loc);
                    c->open_tags = open.outer;
                    declaration_specifiers_tag_body_end(c, kind);
                } else {
                    replay_tag_write(c, ti);
                    c->types.tags[ti].flags |=
                        (pre.packed ? AstRecordFlagPacked : 0) |
                        ((pre.ms_struct || c->ms_struct) ? AstRecordFlagMsStruct
                                                         : 0) |
                        (pre.gcc_struct ? AstRecordFlagGccStruct : 0);
                    c->types.tags[ti].maxalign = pre.aligned;
                    record_body_parse(c, ti);
                    c->open_tags = open.outer;
                    if (kind == AstTypeUnion && pre.transparent)
                        c->types.ty[c->types.tags[ti].ty].flags |=
                            AstTypeFlagTransparent;
                    declaration_specifiers_tag_body_end(c, kind);
                    if (extension_is_enabled(c, "gnu-empty-struct",
                                             warning_group_gnu)) [[unlikely]] {
                        const Tag *r2 = &c->types.tags[ti];
                        bool named2 = false;

                        for (uint32_t i = 0; i < r2->nfield && !named2; i++)
                            named2 = r2->f[i].name ||
                                     (!r2->f[i].bitfield &&
                                      type_is_record(c, r2->f[i].ty));
                        if (!named2)
                            report_extension(
                                c, "gnu-empty-struct", warning_group_gnu, loc,
                                r2->nfield
                                    ? "%s without named members is a GNU "
                                      "extension"
                                    : "empty %s is a GNU extension",
                                kind == AstTypeUnion ? "union" : "struct");
                    }
                }
            } else {
                ds->tag_bare = true;
            }
            if (kind == AstTypeEnum)
                c->types.tags[ti].flags |= AstRecordFlagEnumDeclared;
            ds->tagdecl = ti;
            named = ast_qualified_type(c->types.tags[ti].ty, 0);
            have_named = true;
            any = true;
            continue;
        }
        case KW_typeof:
        case KW___typeof__:
        case KW___typeof:
        case KW___typeof_unqual__:
            if (have_named || base)
                goto done;
            if (kw == KW_typeof &&
                c->o->std != 23) /* (clang -pedantic: the GNU spelling) */
                report_extension(
                    at_token(c, "typeof"), "language-extension-token",
                    warning_group_pedantic, t->loc, "extension used");
            named = declaration_specifiers_typeof_parse(
                c, kw == KW___typeof_unqual__);
            have_named = true;
            any = true;
            continue;
        default:
            goto done;
        }
        next(c);
    }
done:
    /* any: also a base, width, sign, _Complex or named type */
    if (!any && token_is(c, lex::LexTokenIdentifier) &&
        (q || atomic || ds->sc || ds->inline_ || ds->noreturn || ds->thread))
        [[unlikely]] {
        AstQualifiedType it = declaration_specifiers_implicit_int_name(c, ds);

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
    } else if (base == KW__BitInt) {
        if (bitwidth == 1 && sgn >= 0) {
            report_error(c, ds->loc,
                         "signed _BitInt must have a bit size of at least 2");
            bitwidth = 2;
        }
        /* (clang: WebAssembly's __BITINT_MAXWIDTH__ is 128) */
        if (bitwidth > 128 && pp::target_is_wasm(c->o->target)) {
            const char *sign = "signed";
            if (sgn < 0)
                sign = "unsigned";
            report_error(
                c, ds->loc,
                "%s _BitInt of bit sizes greater than 128 not supported", sign);
            bitwidth = 128;
        }
        ds->ty = type_bitint(c, bitwidth, sgn < 0);
    } else if (base == KW_void) {
        ds->ty = type_basic(AstTypeVoid);
    } else if (base == KW__Bool) {
        ds->ty = type_basic(AstTypeBool);
    } else if (base == KW_float) {
        ds->ty = type_basic(AstTypeFloat);
    } else if (base == KW___bf16) {
        /* (clang: WebAssembly has neither __bf16 nor _Float16; __fp16, which
           is only stored, it has) */
        if (pp::target_is_wasm(c->o->target))
            report_error(c, ds->loc, "__bf16 is not supported on this target");
        ds->ty = type_basic(AstTypeBfloat16);
    } else if (base == KW__Float16 || base == KW___fp16) {
        if (base == KW__Float16 && pp::target_is_wasm(c->o->target))
            report_error(c, ds->loc,
                         "_Float16 is not supported on this target");
        ds->ty = type_basic(AstTypeFloat16);
    } else if (base == KW_double) {
        int selected_2 = 0;
        if (nlong) {
            selected_2 = AstTypeLongDouble;
        } else {
            selected_2 = AstTypeDouble;
        }
        ds->ty = type_basic(selected_2);
    } else if (base == KW___float128) {
        /* (WebAssembly's long double has the same format: taken for one) */
        if (!target_is_x86_64(c) && !target_is_wasm(c))
            report_error(c, ds->loc,
                         "__float128 is not supported on this target");
        ds->ty = type_basic(target_is_x86_64(c) ? AstTypeFloat128
                                                : AstTypeLongDouble);
    } else {
        if (!any) [[unlikely]] {
            if (c23auto && !nlong && !sgn && !cplx) {
                /* C23: 'auto' without a type specifier infers the type, as __auto_type */
                ds->auto_type = true;
            } else if (!c->o->implicit_int &&
                       !pp::location_is_in_system_header(c->p, ds->loc))
                declaration_specifiers_implicit_int_error(c);
        }
        ds->ty =
            declaration_specifiers_integer_type(c, nlong, sgn, base, ds->loc);
    }
    if (c23auto && !ds->auto_type && !ds->sc)
        [[unlikely]] /* C23 "auto int x": the storage class */
        ds->sc = AstStorageAuto, ds->sckw = KW_auto;
    if (cplx) {
        if (!base && !nlong && !sgn && !have_named)
            ds->ty =
                type_basic(AstTypeDouble); /* plain _Complex: double (GNU) */
        if (type_is_integer(c, ds->ty) && type_at(c, ds->ty)->n)
            report_error(c, ds->loc, "'_Complex _BitInt' is invalid");
        else if (type_kind(c, ds->ty) == AstTypeBfloat16)
            report_error(c, ds->loc, "_Complex __bf16 is invalid");
        else if (!type_is_arithmetic(c, ds->ty))
            report_error(c, ds->loc,
                         "_Complex requires an arithmetic element type");
        else
            ds->ty = type_complex(c, ds->ty);
    }
    if (ds->at.mode) {
        int k = attribute_mode_kind(c, ds->at.mode, type_is_signed(c, ds->ty));

        if (k)
            ds->ty = type_basic(k);
    }
    if (atomic)
        ds->ty = type_atomic(c, ds->ty, atomic);
    ds->ty = type_qualify(c, ds->ty, q);
    if (ds->inline_ && c->o->gnu89_inline)
        ds->at.gnu_inline = 1; /* -std=gnu89: gnu_inline semantics */
    return true;
}

} // namespace cc

} // extern "C++"
