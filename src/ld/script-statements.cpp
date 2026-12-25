/* The linker script's statements: assignments, PROVIDE, ASSERT, input and output section descriptions, SECTIONS, PHDRS, VERSION, and ld_script_parse. */

#include <array>
#include "common/literal.h"
#include "ld-internal.h"

namespace ld
{

VPRIV uint32_t output_section_find(ld::Context *ctx, const char *name)
{
    if (strcmp(name, "/DISCARD/"))
        for (uint32_t i = 0; i < ctx->script.sections.n; i++)
            if (!strcmp(ctx->script.sections.v[i].name, name))
                return i;
    ld::OutputSection o = {.name = name,
                           .type = ld::ShtProgbits,
                           .address_alignment = 1,
                           .load_segment = -1};
    o.discard = !strcmp(name, "/DISCARD/");
    VVEC_PUSH(ctx->script.sections, o, ld::region_alloc);
    return ctx->script.sections.n - 1;
}

/* After `name` was read: op= expr.  Returns NULL if not an assignment. */
static ld::Assignment *script_assignment_rest_parse(ld::Context *ctx,
                                                    const char *name)
{
    std::array<char, 4> op;
    int n = ld::script_operator_peek(ctx, op.data());
    if (!n || !strchr(op.data(), '=') || !strcmp(op.data(), "==") ||
        !strcmp(op.data(), "<=") || !strcmp(op.data(), ">=") ||
        !strcmp(op.data(), "!="))
        return nullptr;
    ctx->script.cursor += n;
    auto *a =
        static_cast<ld::Assignment *>(ld::region_alloc(sizeof(ld::Assignment)));
    if (op[0] == '=') {
        a->operator_character = '=';
    } else {
        a->operator_character = op[0];
    }
    if (strcmp(name, ".")) {
        a->symbol = ld::global_name_intern(ctx, name);
    } else {
        a->symbol = LD_NONE;
    }
    a->expression = ld::script_expression_parse(ctx);
    return a;
}

static ld::Assignment *script_provide_parse(ld::Context *ctx, bool hidden)
{
    ld::script_character_expect(ctx, '(');
    char *name = ld::script_name_parse(ctx);
    ld::Assignment *a = nullptr;
    VVEC_PUSH(
        ctx->script.provides,
        (VCC_LITERAL(ld::Provide, .symbol = ld::global_name_intern(ctx, name))),
        ld::region_alloc);
    ctx->script.current_provide =
        &ctx->script.provides.v[ctx->script.provides.n - 1];
    a = ld::script_assignment_rest_parse(ctx, name);
    ctx->script.current_provide = nullptr;
    if (!a) {
        ld::script_error_report(ctx, "expected assignment");
        return nullptr;
    }
    a->provide = true;
    a->hidden = hidden;
    ld::script_character_expect(ctx, ')');
    return a;
}

static ld::Assignment *script_assert_parse(ld::Context *ctx)
{
    auto *a =
        static_cast<ld::Assignment *>(ld::region_alloc(sizeof(ld::Assignment)));
    a->symbol = LD_NONE;
    a->operator_character = '=';
    a->is_assert = true;
    ld::Expression *e = ld::script_expression_create(ld::LdExpressionAssert);
    ld::script_character_expect(ctx, '(');
    e->first_operand = ld::script_expression_parse(ctx);
    ld::script_character_expect(ctx, ',');
    e->message = ld::script_name_parse(ctx);
    ld::script_character_expect(ctx, ')');
    a->expression = e;
    return a;
}

static void script_input_parse(ld::Context *ctx, ld::OutputSection *os,
                               uint32_t osi, const char *filepat, bool keep)
{
    if (strcmp(filepat, "*"))
        ld::error_report(ctx, "linker script: file pattern '%s' not supported",
                         filepat);
    ld::InputSectionDescription d = {
        .output_section = osi, .keep = keep, .thunk_section = LD_NONE};
    VVEC(ld::Pattern) pats = {.v = nullptr};
    ld::script_character_expect(ctx, '(');
    while (!ld::script_is_at_end(ctx) && !ld::script_character_peek(ctx, ')')) {
        ld::Pattern p = {.globs = nullptr};
        VVEC(const char *) g = {.v = nullptr};
        const char *save = ctx->script.cursor;
        char *w = ld::script_pattern_name_parse(ctx);
        if ((!strcmp(w, "SORT") || !strcmp(w, "SORT_BY_NAME") ||
             !strcmp(w, "SORT_BY_ALIGNMENT")) &&
            ld::script_character_peek(ctx, '(')) {
            if (w[5] == 'B' && w[8] == 'A') {
                p.sort = ld::LdSortAlignment;
            } else {
                p.sort = ld::LdSortName;
            }
            ld::script_character_expect(ctx, '(');
            while (!ld::script_is_at_end(ctx) &&
                   !ld::script_character_peek(ctx, ')'))
                VVEC_PUSH(g, ld::script_pattern_name_parse(ctx),
                          ld::region_alloc);
            ld::script_character_expect(ctx, ')');
        } else if (!strcmp(w, "EXCLUDE_FILE")) {
            ld::error_report(ctx, "linker script: EXCLUDE_FILE not supported");
            ctx->script.cursor = save;
            return;
        } else {
            VVEC_PUSH(g, w, ld::region_alloc);
            /* consecutive plain globs belong to the same pattern */
            for (;;) {
                const char *s2 = ctx->script.cursor;
                ld::script_whitespace_skip(ctx);
                if (ld::script_character_peek(ctx, ')'))
                    break;
                char *w2 = ld::script_pattern_name_parse(ctx);
                if (!strncmp(w2, "SORT", 4) || !strcmp(w2, "EXCLUDE_FILE")) {
                    ctx->script.cursor = s2;
                    break;
                }
                VVEC_PUSH(g, w2, ld::region_alloc);
            }
        }
        p.globs = g.v;
        p.glob_count = g.n;
        VVEC_PUSH(pats, p, ld::region_alloc);
    }
    ld::script_character_expect(ctx, ')');
    d.patterns = pats.v;
    d.pattern_count = pats.n;
    VVEC_PUSH(ctx->script.input_descriptions, d, ld::region_alloc);
    ld::Command c = {.kind = ld::LdCommandInputSectionDescription,
                     .index = ctx->script.input_descriptions.n - 1};
    VVEC_PUSH(os->commands, c, ld::region_alloc);
}

static void script_output_section_parse(ld::Context *ctx, const char *name)
{
    uint32_t osi = ld::output_section_find(ctx, name);
    uint32_t nref0 = ctx->script.referenced_symbols.n;
    ld::OutputSection *os = nullptr;
    ld::Expression *addr = nullptr;
    bool info = false, noload = false;
    /* optional address and (TYPE) */
    if (!ld::script_character_peek(ctx, ':')) {
        if (ld::script_character_peek(ctx, '(')) {
            const char *save = ctx->script.cursor;
            ctx->script.cursor++;
            char *t = ld::script_pattern_name_parse(ctx);
            if (!strcmp(t, "INFO") || !strcmp(t, "NOLOAD") ||
                !strcmp(t, "COPY") || !strcmp(t, "OVERLAY")) {
                ld::script_character_expect(ctx, ')');
                info = strcmp(t, "NOLOAD");
                noload = !info;
            } else {
                ctx->script.cursor = save;
                addr = ld::script_expression_parse(ctx);
            }
        } else {
            addr = ld::script_expression_parse(ctx);
            if (ld::script_character_peek(ctx, '(')) {
                ctx->script.cursor++;
                char *t = ld::script_pattern_name_parse(ctx);
                ld::script_character_expect(ctx, ')');
                info = strcmp(t, "NOLOAD");
                noload = !info;
            }
        }
    }
    ld::script_character_expect(ctx, ':');
    os = &ctx->script.sections.v[osi];
    os->address_expression = addr;
    os->not_allocated |= info;
    os->noload |= noload;
    for (;;) {
        if (ld::script_word_consume(ctx, "AT")) {
            ld::Expression *e = ld::script_parenthesized_expression_parse(ctx);
            ctx->script.sections.v[osi].load_address_expression = e;
            continue;
        }
        if (ld::script_word_consume(ctx, "ALIGN")) {
            ld::Expression *e = ld::script_parenthesized_expression_parse(ctx);
            ctx->script.sections.v[osi].align_expression = e;
            continue;
        }
        if (ld::script_word_consume(ctx, "SUBALIGN")) {
            ld::Expression *e = ld::script_parenthesized_expression_parse(ctx);
            ctx->script.sections.v[osi].subalign_expression = e;
            continue;
        }
        break;
    }
    ld::script_character_expect(ctx, '{');
    while (!ld::script_is_at_end(ctx) && !ld::script_character_peek(ctx, '}')) {
        if (ld::script_character_consume(ctx, ';'))
            continue;
        if (ld::script_word_consume(ctx, "KEEP")) {
            ld::script_character_expect(ctx, '(');
            char *fp = ld::script_pattern_name_parse(ctx);
            ld::script_input_parse(ctx, &ctx->script.sections.v[osi], osi, fp,
                                   true);
            ld::script_character_expect(ctx, ')');
            continue;
        }
        if (ld::script_word_consume(ctx, "CONSTRUCTORS"))
            continue;
        if (ld::script_word_consume(ctx, "ASSERT")) {
            ld::Assignment *a = ld::script_assert_parse(ctx);
            ld::Command c = {.kind = ld::LdCommandAssignment, .assignment = a};
            VVEC_PUSH(ctx->script.sections.v[osi].commands, c,
                      ld::region_alloc);
            ld::script_character_consume(ctx, ';');
            continue;
        }
        int pk = 0;
        if (ld::script_word_consume(ctx, "PROVIDE")) {
            pk = 1;
        } else if (ld::script_word_consume(ctx, "PROVIDE_HIDDEN")) {
            pk = 2;
        } else if (ld::script_word_consume(ctx, "HIDDEN")) {
            pk = 3;
        } else {
            pk = 0;
        }
        if (pk) {
            bool hid = pk >= 2, prov = pk <= 2;
            ld::Assignment *a = ld::script_provide_parse(ctx, hid);
            if (a) {
                a->provide = prov;
                ld::Command c = {.kind = ld::LdCommandAssignment,
                                 .assignment = a};
                VVEC_PUSH(ctx->script.sections.v[osi].commands, c,
                          ld::region_alloc);
            }
            ld::script_character_expect(ctx, ';');
            continue;
        }
        const char *save = ctx->script.cursor;
        char *w = ld::script_name_parse(ctx);
        ld::Assignment *a = ld::script_assignment_rest_parse(ctx, w);
        if (a) {
            ld::Command c = {.kind = ld::LdCommandAssignment, .assignment = a};
            VVEC_PUSH(ctx->script.sections.v[osi].commands, c,
                      ld::region_alloc);
            ld::script_character_expect(ctx, ';');
            continue;
        }
        ctx->script.cursor = save;
        w = ld::script_pattern_name_parse(ctx);
        if (!*w) {
            ld::script_error_report(ctx, "unexpected token in output section");
            ctx->script.cursor = ctx->script.end;
            break;
        }
        ld::script_input_parse(ctx, &ctx->script.sections.v[osi], osi, w,
                               false);
    }
    ld::script_character_expect(ctx, '}');
    /* trailers: >region, AT>region, :phdr, =fill */
    for (;;) {
        ld::script_whitespace_skip(ctx);
        if (ctx->script.cursor < ctx->script.end &&
            *ctx->script.cursor == '>') {
            ld::error_report(
                ctx, "linker script: memory regions not supported in %s", name);
            ctx->script.cursor = ctx->script.end;
            break;
        }
        if (ctx->script.cursor < ctx->script.end &&
            *ctx->script.cursor == '=') {
            ctx->script.cursor++;
            ctx->script.sections.v[osi].fill =
                ld::script_primary_expression_parse(
                    ctx); /* lld readFill: a primary */
            continue;
        }
        if (ld::script_character_peek(ctx, ':') &&
            ctx->script.cursor + 1 < ctx->script.end &&
            ctx->script.cursor[1] != ':') {
            ctx->script.cursor++;
            ld::OutputSection *o = &ctx->script.sections.v[osi];
            if (o->program_header_name_count == 4)
                ld::script_error_report(ctx, "too many :phdr names");
            else
                o->program_header_names[o->program_header_name_count++] =
                    ld::script_name_parse(ctx);
            continue;
        }
        break;
    }
    ld::script_character_consume(ctx, ',');
    if (ctx->script.referenced_symbols.n > nref0)
        ctx->script.sections.v[osi].uses_symbols = true;
    ld::Command c = {.kind = ld::LdCommandOutputSection, .index = osi};
    VVEC_PUSH(ctx->script.commands, c, ld::region_alloc);
}

/* a command that is an assignment, at the top level or in SECTIONS: ASSERT,
   PROVIDE, PROVIDE_HIDDEN or HIDDEN, or `name op expression;`.  True when it
   was one (appended to the commands); else *name is the name read ("" if
   none) and *start where it began */
static bool script_assignment_statement_parse(ld::Context *ctx, char **name,
                                              const char **start)
{
    ld::Assignment *a = nullptr;
    *name = nullptr;
    *start = ctx->script.cursor;
    if (ld::script_word_consume(ctx, "ASSERT")) {
        a = ld::script_assert_parse(ctx);
        VVEC_PUSH(ctx->script.commands,
                  (VCC_LITERAL(ld::Command, .kind = ld::LdCommandAssignment,
                               .assignment = a)),
                  ld::region_alloc);
        ld::script_character_consume(ctx, ';');
        return true;
    }
    if (ld::script_word_consume(ctx, "PROVIDE_HIDDEN") ||
        ld::script_word_consume(ctx, "HIDDEN"))
        a = ld::script_provide_parse(ctx, true);
    else if (ld::script_word_consume(ctx, "PROVIDE"))
        a = ld::script_provide_parse(ctx, false);
    else {
        *start = ctx->script.cursor;
        *name = ld::script_name_parse(ctx);
        a = ld::script_assignment_rest_parse(ctx, *name);
        if (!a)
            return false;
    }
    if (a)
        VVEC_PUSH(ctx->script.commands,
                  (VCC_LITERAL(ld::Command, .kind = ld::LdCommandAssignment,
                               .assignment = a)),
                  ld::region_alloc);
    ld::script_character_expect(ctx, ';');
    return true;
}

static void script_sections_parse(ld::Context *ctx)
{
    ld::script_character_expect(ctx, '{');
    while (!ld::script_is_at_end(ctx) && !ld::script_character_peek(ctx, '}')) {
        if (ld::script_character_consume(ctx, ';'))
            continue;
        const char *save = nullptr;
        char *w = nullptr;
        if (ld::script_assignment_statement_parse(ctx, &w, &save))
            continue;
        if (!*w) {
            ctx->script.cursor = save;
            ld::script_error_report(ctx, "unexpected token in SECTIONS");
            ctx->script.cursor = ctx->script.end;
            return;
        }
        ld::script_output_section_parse(ctx, w);
    }
    ld::script_character_expect(ctx, '}');
}

static void script_program_headers_parse(ld::Context *ctx)
{
    static const struct {
        const char *n;
        uint32_t t;
    } pt[] = {
        {.n = "PT_NULL", .t = 0},
        {.n = "PT_LOAD", .t = 1},
        {.n = "PT_DYNAMIC", .t = 2},
        {.n = "PT_INTERP", .t = 3},
        {.n = "PT_NOTE", .t = 4},
        {.n = "PT_SHLIB", .t = 5},
        {.n = "PT_PHDR", .t = 6},
        {.n = "PT_TLS", .t = 7},
        {.n = "PT_GNU_EH_FRAME", .t = 0x6474e550},
        {.n = "PT_GNU_STACK", .t = 0x6474e551},
        {.n = "PT_GNU_RELRO", .t = 0x6474e552},
        {.n = "PT_GNU_PROPERTY", .t = 0x6474e553},
    };
    ctx->script.has_phdrs = true;
    ld::script_character_expect(ctx, '{');
    while (!ld::script_is_at_end(ctx) && !ld::script_character_peek(ctx, '}')) {
        if (ld::script_character_consume(ctx, ';'))
            continue;
        ld::ScriptSegment h = {.name = ld::script_name_parse(ctx)};
        char *t = ld::script_name_parse(ctx);
        bool ok = false;
        for (size_t i = 0; i < std::size(pt) && !ok; i++)
            if (!strcmp(t, pt[i].n))
                h.type = pt[i].t, ok = true;
        if (!ok && *t >= '0' && *t <= '9')
            h.type = static_cast<uint32_t>(strtoul(t, nullptr, 0)), ok = true;
        if (!ok) {
            ld::script_error_report(ctx, "unknown program header type");
            ctx->script.cursor = ctx->script.end;
            return;
        }
        for (;;) {
            if (ld::script_word_consume(ctx, "FILEHDR")) {
                h.file_header = true;
                continue;
            }
            if (ld::script_word_consume(ctx, "PHDRS")) {
                h.program_headers = true;
                continue;
            }
            if (ld::script_word_consume(ctx, "FLAGS")) {
                h.flags = ld::script_parenthesized_expression_parse(ctx);
                continue;
            }
            if (ld::script_word_consume(ctx, "AT")) {
                ld::script_error_report(ctx, "PHDRS AT() not supported");
                ctx->script.cursor = ctx->script.end;
                return;
            }
            break;
        }
        VVEC_PUSH(ctx->script.segments, h, ld::region_alloc);
        ld::script_character_expect(ctx, ';');
    }
    ld::script_character_expect(ctx, '}');
}

static bool script_version_error(ld::Context *ctx, const char *message)
{
    ld::script_error_report(ctx, message);
    ctx->script.cursor = ctx->script.end;
    return false;
}

/* a name without quotes in an extern block: engine::*, which has colons */
static const char *script_extern_name_parse(ld::Context *ctx)
{
    ld::script_whitespace_skip(ctx);
    const char *begin = ctx->script.cursor;
    while (ctx->script.cursor < ctx->script.end &&
           !strchr(" \t\r\n;{}", *ctx->script.cursor))
        ctx->script.cursor++;
    return ld::script_text_duplicate(begin, ctx->script.cursor);
}

/* "NAME;", in an extern block of the language or outside one; false after an
   error */
static bool script_version_name_parse(ld::Context *ctx, ld::VersionNode *node,
                                      bool local, bool external, bool cxx)
{
    bool quoted = external && ld::script_character_peek(ctx, '"');
    ld::NamePattern pattern = {
        .text = nullptr, .kind = ld::NameKind::Exact, .cxx = cxx};
    if (external && !quoted)
        pattern.text = script_extern_name_parse(ctx);
    else
        pattern.text = ld::script_name_parse(ctx);
    if (!*pattern.text)
        return script_version_error(ctx, "unexpected token in VERSION");
    /* (a quoted name in an extern block is no glob) */
    if (!quoted && !strcmp(pattern.text, "*"))
        pattern.kind = ld::NameKind::Everything;
    else if (!quoted && strpbrk(pattern.text, "?*["))
        pattern.kind = ld::NameKind::Glob;
    if (local)
        VVEC_PUSH(node->locals, pattern, ld::region_alloc);
    else
        VVEC_PUSH(node->patterns, pattern, ld::region_alloc);
    /* (the last one needs no ;) */
    if (!ld::script_character_peek(ctx, '}'))
        ld::script_character_expect(ctx, ';');
    return true;
}

/* after extern: "LANGUAGE { NAME; ... };" */
static bool script_version_extern_parse(ld::Context *ctx, ld::VersionNode *node,
                                        bool local)
{
    const char *language = ld::script_name_parse(ctx);
    bool cxx = !strcmp(language, "C++");
    if (!cxx && strcmp(language, "C"))
        return script_version_error(ctx, "unknown language in VERSION extern");
    ld::script_character_expect(ctx, '{');
    while (!ld::script_is_at_end(ctx) && !ld::script_character_peek(ctx, '}'))
        if (!script_version_name_parse(ctx, node, local, true, cxx))
            return false;
    ld::script_character_expect(ctx, '}');
    if (!ld::script_character_peek(ctx, '}'))
        ld::script_character_expect(ctx, ';');
    return true;
}

/* one node, "NAME { global: ...; local: ...; } DEPS;"; false after an error */
static bool script_version_node_parse(ld::Context *ctx)
{
    ld::VersionNode v = {.name = "", .index = 1};
    if (!ld::script_character_peek(ctx, '{'))
        v.name = ld::script_name_parse(ctx);
    /* (the anonymous nodes of several version scripts are one) */
    uint32_t same = ctx->script.dynamic_list_first;
    while (same < ctx->script.version_nodes.n &&
           (*v.name || *ctx->script.version_nodes.v[same].name))
        same++;
    if (same < ctx->script.version_nodes.n)
        v = ctx->script.version_nodes.v[same];
    ld::script_character_expect(ctx, '{');
    bool local = false;
    while (!ld::script_is_at_end(ctx) && !ld::script_character_peek(ctx, '}')) {
        if (ld::script_character_consume(ctx, ';'))
            continue;
        if (ld::script_word_consume(ctx, "global")) {
            ld::script_character_expect(ctx, ':');
            local = false;
            continue;
        }
        if (ld::script_word_consume(ctx, "local")) {
            ld::script_character_expect(ctx, ':');
            local = true;
            continue;
        }
        if (ld::script_word_consume(ctx, "extern")) {
            if (!script_version_extern_parse(ctx, &v, local))
                return false;
            continue;
        }
        if (!script_version_name_parse(ctx, &v, local, false, false))
            return false;
    }
    ld::script_character_expect(ctx, '}');
    while (!ld::script_is_at_end(ctx) &&
           !ld::script_character_peek(ctx, ';')) /* dependencies */
        if (!*ld::script_name_parse(ctx))
            return script_version_error(ctx, "unexpected token in VERSION");
    ld::script_character_expect(ctx, ';');
    if (*v.name)
        v.index =
            static_cast<uint16_t>(++ctx->script.version_definition_count + 1);
    if (same < ctx->script.version_nodes.n) {
        ctx->script.version_nodes.v[same] = v;
        return true;
    }
    VVEC_PUSH(ctx->script.version_nodes, v, ld::region_alloc);
    return true;
}

static void script_version_parse(ld::Context *ctx)
{
    ld::script_character_expect(ctx, '{');
    while (!ld::script_is_at_end(ctx) && !ld::script_character_peek(ctx, '}'))
        if (!script_version_node_parse(ctx))
            return;
    ld::script_character_expect(ctx, '}');
}

/* --version-script's file: a VERSION command's nodes without the command */
VPRIV void version_script_parse(ld::Context *ctx, const char *text, size_t len)
{
    ctx->script.cursor = ctx->script.file = text;
    ctx->script.end = text + len;
    while (!ld::script_is_at_end(ctx))
        if (!script_version_node_parse(ctx))
            return;
}

/* --dynamic-list's file: { name; pattern*; }; the definitions an executable
   puts in .dynsym (as -E for those alone): version nodes, from
   script.dynamic_list_first on */
VPRIV void dynamic_list_parse(ld::Context *ctx, const char *text, size_t len)
{
    ctx->script.cursor = ctx->script.file = text;
    ctx->script.end = text + len;
    while (!ld::script_is_at_end(ctx))
        if (!script_version_node_parse(ctx))
            return;
}

VPRIV void script_parse(ld::Context *ctx, const char *text, size_t len)
{
    ctx->script.cursor = ctx->script.file = text;
    ctx->script.end = text + len;
    while (!ld::script_is_at_end(ctx)) {
        if (ld::script_character_consume(ctx, ';'))
            continue;
        if (ld::script_word_consume(ctx, "SECTIONS")) {
            ld::script_sections_parse(ctx);
            continue;
        }
        if (ld::script_word_consume(ctx, "PHDRS")) {
            ld::script_program_headers_parse(ctx);
            continue;
        }
        if (ld::script_word_consume(ctx, "VERSION")) {
            ld::script_version_parse(ctx);
            continue;
        }
        if (ld::script_word_consume(ctx, "OUTPUT_ARCH") ||
            ld::script_word_consume(ctx, "OUTPUT_FORMAT") ||
            ld::script_word_consume(ctx, "TARGET") ||
            ld::script_word_consume(ctx, "SEARCH_DIR")) {
            ld::script_character_expect(ctx, '(');
            while (!ld::script_is_at_end(ctx) &&
                   !ld::script_character_peek(ctx, ')'))
                ctx->script.cursor++;
            ld::script_character_expect(ctx, ')');
            continue;
        }
        if (ld::script_word_consume(ctx, "ENTRY")) {
            ld::script_character_expect(ctx, '(');
            ctx->script.entry = ld::script_name_parse(ctx);
            ld::script_character_expect(ctx, ')');
            continue;
        }
        const char *save = nullptr;
        char *w = nullptr;
        if (ld::script_assignment_statement_parse(ctx, &w, &save))
            continue;
        ctx->script.cursor = save;
        ld::script_error_report(ctx, "unsupported linker script command");
        return;
    }
}

} // namespace ld
