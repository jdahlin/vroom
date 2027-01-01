/* vcc front end: -Wformat in C: frontend/format-check.h's client */
module;

#include <array>
#include <ctype.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <string_view>
#include "common/attributes.h"
#include "common/literal.h"
#include "frontend/format-check.h"

module cc;

import :internal;

extern "C++" {

namespace cc
{

using frontend::FormatArgument;

/* t's class (None: one the check does not know) */
static FormatArgument format_check_class(Context *c, AstQualifiedType t)
{
    AstTypeKind k = type_kind(c, t);

    switch (k) {
    case AstTypeKind::Bool:
        return FormatArgument::Bool;
    case AstTypeKind::Char:
        return FormatArgument::Char;
    case AstTypeKind::SignedChar:
        return FormatArgument::SignedChar;
    case AstTypeKind::UnsignedChar:
        return FormatArgument::UnsignedChar;
    case AstTypeKind::Short:
        return FormatArgument::Short;
    case AstTypeKind::UnsignedShort:
        return FormatArgument::UnsignedShort;
    case AstTypeKind::Int:
        return FormatArgument::Int;
    case AstTypeKind::UnsignedInt:
        return FormatArgument::UnsignedInt;
    case AstTypeKind::Long:
        return FormatArgument::Long;
    case AstTypeKind::UnsignedLong:
        return FormatArgument::UnsignedLong;
    case AstTypeKind::LongLong:
        return FormatArgument::LongLong;
    case AstTypeKind::UnsignedLongLong:
        return FormatArgument::UnsignedLongLong;
    case AstTypeKind::Int128:
        return FormatArgument::Int128;
    case AstTypeKind::Uint128:
        return FormatArgument::UnsignedInt128;
    case AstTypeKind::Float:
        return FormatArgument::Float;
    case AstTypeKind::Double:
        return FormatArgument::Double;
    case AstTypeKind::LongDouble:
        return FormatArgument::LongDouble;
    case AstTypeKind::Enum: {
        AstTypeKind b = type_kind(c, type_at(c, t)->base);

        if (b == AstTypeKind::UnsignedInt)
            return FormatArgument::UnsignedInt;
        if (b == AstTypeKind::Int)
            return FormatArgument::Int;
        return FormatArgument::None;
    }
    case AstTypeKind::Pointer: {
        AstQualifiedType p = type_at(c, t)->base;
        const AstTypeKind pk = type_kind(c, p);
        const int q = ast_type_qualifiers(p);

        if (type_at(c, t)->flags & AstTypeFlagBlock)
            return FormatArgument::None;
        if (pk == AstTypeKind::Pointer)
            return FormatArgument::PointerOther;
        if (pk == AstTypeKind::Struct || pk == AstTypeKind::Union ||
            pk == AstTypeKind::Function || pk == AstTypeKind::Float ||
            pk == AstTypeKind::Double)
            return FormatArgument::PointerOther;
        if (q == AstQualifierConst) {
            if (pk == AstTypeKind::Char) {
                return FormatArgument::PointerConstChar;
            }
            if (pk == AstTypeKind::Void) {
                return FormatArgument::PointerVoid;
            }
            return FormatArgument::None;
        }
        if (q)
            return FormatArgument::None;
        switch (pk) {
        case AstTypeKind::Char:
            return FormatArgument::PointerChar;
        case AstTypeKind::SignedChar:
            return FormatArgument::PointerSignedChar;
        case AstTypeKind::UnsignedChar:
            return FormatArgument::PointerUnsignedChar;
        case AstTypeKind::Void:
            return FormatArgument::PointerVoid;
        case AstTypeKind::Int:
            return FormatArgument::PointerInt;
        case AstTypeKind::Long:
            return FormatArgument::PointerLong;
        case AstTypeKind::LongLong:
            return FormatArgument::PointerLongLong;
        case AstTypeKind::Short:
            return FormatArgument::PointerShort;
        case AstTypeKind::UnsignedInt:
            return FormatArgument::PointerUnsignedInt;
        default:
            return FormatArgument::None;
        }
    }
    default:
        break;
    }
    return FormatArgument::None;
}

/* where the format string is written */
struct FormatSource {
    Context *c;
    diag::Span all; /* the expression */
    diag::Span
        via; /* the format argument when the string is a const variable's initializer */
    bool isvia;
};

/* the source location of byte i of the format string, 0 if it cannot be mapped */
static uint32_t format_check_location_end(const FormatSource *x, uint32_t i,
                                          uint32_t *endp = {});
static uint32_t format_check_location(const FormatSource *x, uint32_t i)
{
    return format_check_location_end(x, i);
}

static uint32_t format_check_location_end(const FormatSource *x, uint32_t i,
                                          uint32_t *endp)
{
    uint32_t b = x->all.b, e = x->all.e;
    size_t len = 0;
    const char *src = pp::source_text(x->c->p, b, e, &len), *p = {}, *end = {};
    uint32_t k = 0;

    if (!src)
        return 0;
    p = src, end = src + len;
    while (p < end) {
        while (p < end && (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r'))
            p++;
        if (p >= end)
            break;
        if (p + 2 < end && p[0] == 'u' && p[1] == '8')
            p += 2;
        if (*p != '"')
            return 0;
        for (p++; p < end && *p != '"';) {
            const char *q = p;

            if (*p == '\n')
                return 0;
            if (*p == '\\') {
                p++;
                if (p >= end)
                    return 0;
                if (*p == 'x') {
                    for (p++;
                         p < end && isxdigit(static_cast<unsigned char>(*p));
                         p++)
                        ;
                } else if (*p >= '0' && *p <= '7') {
                    for (int d = 0; d < 3 && p < end && *p >= '0' && *p <= '7';
                         d++, p++)
                        ;
                } else if (*p == 'u' || *p == 'U') {
                    return 0; /* (several bytes for one escape) */
                } else {
                    p++;
                }
            } else {
                if (static_cast<unsigned char>(*p) >= 0x80)
                    return 0;
                p++;
            }
            if (k == i) {
                if (endp)
                    *endp = b + static_cast<uint32_t>(p - src);
                return b + static_cast<uint32_t>(q - src);
            }
            k++;
        }
        if (p >= end) {
            if (k == i) {
                return 0;
            }
            return 0;
        }
        p++;
    }
    return 0;
}

/* the typedef an expression's type is spelled with, as clang keeps the sugar: candidates from
   declarations and explicit casts, through calls, indexing, arithmetic, ?:, comma and assignment */
static uint32_t typedef_sugar_expression_walk(Context *c, uint32_t n, int depth)
{

    if (!n || depth > 32)
        return 0;
    Node *x = node_at(c, n);
    switch (x->op) {
    case AstNodeKind::Variable:
        return c->syms[x->a].tdef;
    case AstNodeKind::Member: {
        if (x->flags & AstNodeFlagBitfield) {
            return 0;
        }
        return node_member_field(c, x)->tdef;
    }
    case AstNodeKind::Cast:
        if (x->b) /* (an explicit cast's typedef) */
            return x->b;
        return typedef_sugar_expression_walk(c, x->a, depth + 1);
    case AstNodeKind::Comma:
        return typedef_sugar_expression_walk(c, x->b, depth + 1);
    case AstNodeKind::Index:
    case AstNodeKind::Dereference:
    case AstNodeKind::Call:
    case AstNodeKind::Assign:
    case AstNodeKind::PreIncrement:
    case AstNodeKind::PreDecrement:
    case AstNodeKind::PostIncrement:
    case AstNodeKind::PostDecrement:
    case AstNodeKind::Unary:
        return typedef_sugar_expression_walk(c, x->a, depth + 1);
    case AstNodeKind::Binary: {
        uint32_t l = typedef_sugar_expression_walk(c, x->a, depth + 1);

        if (l && ast_type_unqualified(canon(c, c->syms[l].ty)) ==
                     ast_type_unqualified(canon(c, x->ty)))
            return l;
        return typedef_sugar_expression_walk(c, x->b, depth + 1);
    }
    case AstNodeKind::Conditional: {
        uint32_t l =
            typedef_sugar_expression_walk(c, x->b ? x->b : x->a, depth + 1);

        if (l == typedef_sugar_expression_walk(c, x->c, depth + 1)) {
            return l;
        }
        return 0;
    }
    default:
        return 0;
    }
}

uint32_t typedef_sugar_expression(Context *c, uint32_t n)
{
    uint32_t td = typedef_sugar_expression_walk(c, n, 0);

    if (td && ast_type_unqualified(canon(c, c->syms[td].ty)) ==
                  ast_type_unqualified(canon(c, node_at(c, n)->ty))) {
        return td;
    }
    return 0;
}

/* format(printf, i, j) of fs: its attribute, or what clang gives a library builtin of the printf
   family declared with the builtin's type (not with -ffreestanding / -fno-builtin) */
uint32_t format_check_attribute(Context *c, uint32_t fs)
{
    const Sym *y = &c->syms[fs];
    uint32_t len = 0;

    if (y->attrs && c->attr[y->attrs].fmt)
        return c->attr[y->attrs].fmt;
    if (c->o->no_builtin || y->kind != AstSymbolKind::Function ||
        y->sc == AstStorageClass::Static || !y->name)
        return 0;
    const char *nm = identifier_string(y->name);
    len = static_cast<uint32_t>(identifier_length(y->name));
    if (library_builtin_is_disabled(c->o, nm, len))
        return 0;
    frontend::FormatPlace entry = frontend::library_format_place({nm, len});
    if (!entry.format)
        return 0;
    const Ctype *f = type_at(c, canon(c, y->ty));
    if ((f->flags & AstTypeFlagNoPrototype) ||
        type_kind(c, canon(c, f->base)) != AstTypeKind::Int ||
        f->n != static_cast<uint32_t>(entry.format + (entry.first ? 0 : 1)) ||
        !(f->flags & AstTypeFlagVariadic) != !entry.first)
        return 0;
    /* the format: const char * */
    AstQualifiedType pt = canon(c, c->types.params[f->aux + entry.format - 1]);
    if (type_kind(c, pt) != AstTypeKind::Pointer ||
        type_kind(c, canon(c, type_at(c, pt)->base)) != AstTypeKind::Char ||
        !(ast_type_qualifiers(type_at(c, pt)->base) & AstQualifierConst))
        return 0;
    /* before it: pointers (char *, char **, FILE *), snprintf's size */
    for (uint32_t k = 0; k + 1 < entry.format; k++) {
        AstQualifiedType a = canon(c, c->types.params[f->aux + k]);

        if (type_kind(c, a) != AstTypeKind::Pointer &&
            !(k == 1 && entry.format == 3 && type_is_integer(c, a)))
            return 0;
        /* fprintf/vfprintf: FILE *, a struct */
        if ((nm[0] == 'f' || std::string_view(nm, len) == "vfprintf") &&
            type_kind(c, canon(c, type_at(c, a)->base)) != AstTypeKind::Struct)
            return 0;
    }
    return 1u << 16 | static_cast<uint32_t>(entry.format) << 8 | entry.first;
}

/* a typedef's own length modifier (clang: size_t, intmax_t, ptrdiff_t) */
static char format_typedef_length(Context *c, uint32_t td)
{
    for (uint32_t q = td; q; q = c->syms[q].tdef) {
        std::string_view name(
            identifier_string(c->syms[q].name),
            static_cast<size_t>(identifier_length(c->syms[q].name)));
        if (name == "size_t" || name == "ssize_t")
            return 'z';
        if (name == "intmax_t" || name == "uintmax_t")
            return 'j';
        if (name == "ptrdiff_t")
            return 't';
    }
    return 0;
}

namespace
{

/* the arguments of one call, from the first after the format */
class FormatCallClient final : public frontend::FormatClient
{
  public:
    FormatCallClient(const FormatSource &source, const uint32_t *nodes,
                     const AstQualifiedType *types, const uint32_t *typedefs)
        : source(source), c(source.c), nodes(nodes), types(types),
          typedefs(typedefs)
    {
    }

    frontend::FormatOperand operand(uint32_t i) override
    {
        if (!types[i])
            return {};
        return {.type = format_check_class(c, types[i]),
                .is_enumeration = type_kind(c, types[i]) == AstTypeKind::Enum,
                .by_typedef = typedefs[i] != 0,
                .typedef_length = format_typedef_length(c, typedefs[i])};
    }

    void name_operand(uint32_t i, char *out, size_t size) override
    {
        AstQualifiedType t = types[i];
        if (uint32_t td = typedefs[i]) {
            snprintf(out, size, "'%.*s' (aka '%s')",
                     identifier_length(c->syms[td].name),
                     identifier_string(c->syms[td].name), tyname(c, t));
            return;
        }
        if (type_kind(c, t) == AstTypeKind::Enum)
            t = type_at(c, t)->base;
        snprintf(out, size, "'%s'", tyname(c, t));
    }

    bool is_written(uint32_t begin, uint32_t end) override
    {
        return format_check_location(&source, begin) &&
               format_check_location(&source, end - 1);
    }

    bool report(const frontend::FormatFinding &finding) override;

    void suggest_long_long(uint32_t byte) override
    {
        uint32_t at = format_check_location(&source, byte);
        diag::Fixit fix = {.b = at, .e = at + 1, .s = "ll", .app = 0};
        ::cc::report(c, "note", at, {}, common::vspan(&fix, 1),
                     "did you mean to use 'll'?");
    }

  private:
    const FormatSource &source;
    Context *c;
    const uint32_t *nodes;
    const AstQualifiedType *types;
    const uint32_t *typedefs;
};

bool FormatCallClient::report(const frontend::FormatFinding &finding)
{
    constexpr uint32_t none = frontend::FormatFinding::none;
    /* the specification; of an argument nothing uses, the whole string */
    bool whole = !finding.at_byte && finding.begin == 0 &&
                 !strcmp(finding.group, "format-extra-args");
    std::array<diag::Span, 2> marked = {source.all};
    size_t count = 1;
    if (!whole) {
        marked[0].b = format_check_location(&source, finding.begin);
        /* (clang: the last byte's first character) */
        marked[0].e = format_check_location(&source, finding.end - 1) + 1;
        /* (an escape is marked whole by a replacement) */
    }
    uint32_t at = 0;
    if (finding.argument != none) {
        diag::Span argument = node_range(c, nodes[finding.argument]);
        at = argument.b;
        if (!whole && !strstr(finding.message, "boolean value"))
            marked[count++] = argument;
    }
    if (finding.at_byte)
        at = format_check_location(&source, finding.byte);
    diag::Fixit fix = {
        .b = marked[0].b, .e = marked[0].e, .s = finding.fix, .app = 0};
    auto fixes = common::vspan(&fix, *finding.fix ? 1 : 0);
    /* (the message is formatted here: its id by the text it came from) */
    diag::next_id = diag::format_id_find(finding.message);
    bool on = false;
    if (source.isvia && !whole) {
        /* clang: the warning at the argument (or the format argument), the
           specification in a note */
        std::array<diag::Span, 2> shown = {source.via, marked[1]};
        uint32_t warned = source.via.b;
        uint32_t noted = at;
        if (count == 2) {
            warned = at;
            noted = marked[0].b;
        }
        on = report_warning(c, finding.group, true, {}, warned,
                            common::vspan(shown.data(), count), {}, "%s",
                            finding.message);
        diag::next_id = {};
        if (on)
            ::cc::report(c, "note", noted, common::vspan(marked.data(), 1),
                         fixes, "format string is defined here");
        return on;
    }
    on = report_warning(c, finding.group, true, {}, at,
                        common::vspan(marked.data(), count), fixes, "%s",
                        finding.message);
    diag::next_id = {};
    return on;
}

} // namespace

void format_check(Context *c, uint32_t fs, const uint32_t *args,
                  const AstQualifiedType *aty, const uint32_t *atd,
                  uint32_t nargs)
{
    uint32_t fa = format_check_attribute(c, fs), fi = 0, first = 0, ndata = 0;
    FormatSource x{};

    if (!fa || fa >> 16 != 1)
        return;
    fi = (fa >> 8 & 255) - 1, first = fa & 255;
    if (fi >= nargs)
        return;
    if (first) {
        if (first - 1 > nargs)
            return;
        ndata = nargs - (first - 1);
    } else {
        ndata = 0;
    }
    uint32_t s = args[fi];
    for (;;) {
        uint32_t cal = 0;

        while (node_at(c, s)->op == AstNodeKind::Cast)
            s = node_at(c, s)->a;
        /* a call of a format_arg function: its format argument (gettext) */
        if (node_at(c, s)->op != AstNodeKind::Call)
            break;
        cal = node_at(c, s)->a;
        while (node_at(c, cal)->op == AstNodeKind::Cast)
            cal = node_at(c, cal)->a;
        if (node_at(c, cal)->op != AstNodeKind::Variable ||
            c->syms[node_at(c, cal)->a].kind != AstSymbolKind::Function ||
            !c->syms[node_at(c, cal)->a].attrs)
            break;
        {
            uint32_t k = c->attr[c->syms[node_at(c, cal)->a].attrs].fmtarg;

            if (!k || k > node_at(c, s)->c)
                break;
            s = c->lists[node_at(c, s)->b + k - 1];
        }
    }
    if (first && first - 1 == nargs &&
        (node_at(c, s)->op == AstNodeKind::Variable ||
         node_at(c, s)->op == AstNodeKind::Member)) {
        /* -Wformat-security: a format that is no literal and no data arguments */
        AstQualifiedType t = node_at(c, s)->ty;
        bool cst =
            type_is_array(c, t)
                ? static_cast<bool>((ast_type_qualifiers(type_at(c, t)->base) &
                                     AstQualifierConst))
                : static_cast<bool>(
                      (ast_type_qualifiers(t) & AstQualifierConst));
        if (!cst && (type_is_pointer(c, t) || type_is_array(c, t))) {
            diag::Span r = node_range(c, args[fi]);
            diag::Fixit fx = {.b = r.b, .e = r.b, .s = "\"%s\", ", .app = 0};

            if (report_warning(c, "format-security", true, {}, r.b,
                               common::vspan(&r, 1), {},
                               "format string is not a string literal "
                               "(potentially insecure)"))
                report(c, "note", r.b, common::vspan(&r, 1),
                       common::vspan(&fx, 1),
                       "treat the string as an argument to avoid this");
        }
        return;
    }
    x.isvia = false;
    if (node_at(c, s)->op == AstNodeKind::Variable &&
        c->syms[node_at(c, s)->a].kind == AstSymbolKind::Variable &&
        c->syms[node_at(c, s)->a].body) {
        /* a const char array (or const pointer) initialized with a literal (clang's checkFormatStringExpr) */
        const Sym *v = &c->syms[node_at(c, s)->a];
        AstQualifiedType t = v->ty;
        bool cst =
            type_is_array(c, t)
                ? static_cast<bool>((ast_type_qualifiers(type_at(c, t)->base) &
                                     AstQualifierConst))
                : type_is_pointer(c, t) &&
                      (ast_type_qualifiers(t) & AstQualifierConst);
        uint32_t b = v->body;

        while (node_at(c, b)->op == AstNodeKind::Cast)
            b = node_at(c, b)->a;
        if (cst && node_at(c, b)->op == AstNodeKind::String) {
            x.via = node_range(c, args[fi]), x.isvia = true;
            s = b;
        }
    }
    if (node_at(c, s)->op != AstNodeKind::String ||
        (node_at(c, s)->flags & AstNodeFlagParenthesized) ||
        c->strs[node_at(c, s)->a].esz != 1)
        return;
    x.c = c;
    x.all = node_range(c, s);
    const auto &string = c->strs[node_at(c, s)->a];
    uint32_t skipped = 0;
    if (first)
        skipped = first - 1;
    FormatCallClient client(x, args + skipped, aty + skipped, atd + skipped);
    frontend::FormatTarget target =
        frontend::format_target(c->o->target, false, c->o->unsigned_char != 0);
    if (c->o->short_wchar)
        target.wchar = FormatArgument::UnsignedShort;
    frontend::check_format({.target = target,
                            .text = {string.s, string.n - 1},
                            .arguments = ndata,
                            .has_arguments = first != 0},
                           client);
}

} // namespace cc

} // extern "C++"
