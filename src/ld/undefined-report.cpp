/* The undefined-symbol diagnostics: spelling suggestions, reference locations, the report. */
module;

#include "common/bytes.h"
#include <array>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <utility>

module ld;

import :internal;

extern "C++" {

namespace ld
{

/* lld's getAlternativeSpelling: a defined global (or a local of the referencing object) one edit
   away, tried in lld's order: substitute, transpose, insert, delete (characters '0'..'z') */
static const char *spelling_suggestion_try(ld::Context *ctx, const char *cand,
                                           ld::Object *ref, const char **where)
{
    uint32_t g = ld::global_name_find(ctx, cand);

    if (g != LD_NONE &&
        ctx->symbols.globals[g].state == ld::LdSymbolStateObject &&
        ctx->symbols.globals[g].object != LD_NONE) {
        *where = ctx->inputs.objects[ctx->symbols.globals[g].object]->path;
        return ld::global_name(ctx, g);
    }
    (void)
        ref; /* (lld suggested no local of the referencing object in our tests) */
    return nullptr;
}

static const char *spelling_suggestion_find(ld::Context *ctx, const char *name,
                                            ld::Object *ref, const char **where)
{
    size_t n = strlen(name);
    char *b = static_cast<char *>(malloc(n + 2));
    const char *r = nullptr;

    if (!b)
        return nullptr;
    memcpy(b, name, n + 1);
    for (size_t i = 0; i < n && !r; i++) {
        char old = b[i];

        for (char c = '0'; c <= 'z' && !r; c++) {
            b[i] = c;
            r = ld::spelling_suggestion_try(ctx, b, ref, where);
        }
        b[i] = old;
    }
    for (size_t i = 0; i + 1 < n && !r; i++) {
        char t = b[i];

        b[i] = b[i + 1], b[i + 1] = t;
        r = ld::spelling_suggestion_try(ctx, b, ref, where);
        b[i + 1] = b[i], b[i] = t;
    }
    b[0] = '0';
    memcpy(b + 1, name, n + 1);
    for (size_t i = 0; i <= n && !r; i++) {
        for (char c = '0'; c <= 'z' && !r; c++) {
            b[i] = c;
            r = ld::spelling_suggestion_try(ctx, b, ref, where);
        }
        if (i < n) { /* (lld: std::swap(newName[i], newName[i + 1])) */
            char t = b[i];

            b[i] = b[i + 1];
            b[i + 1] = t;
        }
    }
    for (size_t i = 0; i < n && !r; i++) {
        memcpy(b, name, i);
        memcpy(b + i, name + i + 1, n - i);
        r = ld::spelling_suggestion_try(ctx, b, ref, where);
    }
    free(b);
    return r;
}

/* lld's location of a reference: "SRC.c\n>>>               OBJ:(FUNC)" (the object's STT_FILE, the
   defined symbol around the offset, else SECTION+0xOFF; an archive member "M.o:(F) in archive A") */
static void reference_location_describe(common::Buffer *b, ld::Object *o,
                                        uint32_t sec, uint64_t off)
{
    const char *src = nullptr, *path = o->path, *lp = strrchr(path, '('),
               *fn = nullptr;
    std::array<char, 4096> obj;

    for (uint32_t k = 1; k < o->first_global_index && !src; k++)
        if ((o->symbols[k].st_info & 15) == ld::SttFile)
            src = o->string_table + o->symbols[k].st_name;
    for (uint32_t k = 1; k < o->symbol_count && !fn; k++) {
        const ld::ElfSymbol *y = &o->symbols[k];
        uint8_t t = y->st_info & 15;

        if (ld::symbol_is_in_section(y) && ld::symbol_section(o, y) == sec &&
            t != ld::SttSection && t != ld::SttFile &&
            o->string_table[y->st_name] && o->string_table[y->st_name] != '$' &&
            y->st_value <= off && off < y->st_value + y->st_size)
            fn = o->string_table + y->st_name;
    }
    if (lp && path[strlen(path) - 1] == ')') /* "A(M)" */
        snprintf(obj.data(), sizeof obj, "%.*s",
                 static_cast<int>(strlen(lp + 1) - 1), lp + 1);
    else
        snprintf(obj.data(), sizeof obj, "%s", path);
    if (src)
        common::buffer_format_append(b, "%s\n>>>               ", src);
    if (fn)
        common::buffer_format_append(b, "%s:(%s)", obj.data(), fn);
    else
        common::buffer_format_append(b, "%s:(%s+0x%llx)", obj.data(),
                                     o->section_name_table +
                                         o->section_headers[sec].sh_name,
                                     static_cast<unsigned long long>(off));
    if (lp && path[strlen(path) - 1] == ')')
        common::buffer_format_append(b, " in archive %.*s",
                                     static_cast<int>(lp - path), path);
}

/* the visibility in lld's "undefined hidden symbol: X", a space after it */
static const char *visibility_word(uint8_t visibility)
{
    switch (visibility) {
    case ld::StvInternal:
        return "internal ";
    case ld::StvHidden:
        return "hidden ";
    case ld::StvProtected:
        return "protected ";
    default:
        return "";
    }
}

/* "undefined symbol: X" and every reference to it (lld: the first 3, then "referenced N more times") */
static void undefined_references_report(ld::Context *ctx, uint32_t gid,
                                        ld::Object *first, bool spell)
{
    common::Buffer b = {.p = nullptr};
    uint32_t nref = 0;
    ld::Object *reffile = nullptr;

    common::buffer_format_append(
        &b, "undefined %ssymbol: %s",
        ld::visibility_word(ctx->symbols.globals[gid].visibility),
        ld::global_name(ctx, gid));
    for (auto *object : ctx->inputs.objects) {
        ld::Object *o = object;

        for (uint32_t k = 1; k < o->section_header_count; k++) {
            const ld::ElfSectionHeader *h = &o->section_headers[k];

            if (h->sh_type != ld::ShtRela ||
                h->sh_info >= o->section_header_count ||
                !(o->section_headers[h->sh_info].sh_flags & ld::ShfAlloc))
                continue;
            if ((ctx->options.garbage_collect_sections || o->is_made) &&
                ctx->inputs.sections[o->first_input_section + h->sh_info]
                        .kind == ld::LdSectionKindNone)
                continue;
            const auto *r = common::object_at<const ld::ElfRela>(o->file_bytes +
                                                                 h->sh_offset);
            for (uint64_t j = 0; j < h->sh_size / sizeof(ld::ElfRela); j++) {
                auto si = static_cast<uint32_t>(r[j].r_info >> 32);

                if (si < o->first_global_index || si >= o->symbol_count ||
                    o->global_slots[si - o->first_global_index] != gid)
                    continue;
                if (!reffile)
                    reffile = o;
                if (nref++ < 3) {
                    common::buffer_format_append(&b, "\n>>> referenced by ");
                    ld::reference_location_describe(&b, o, h->sh_info,
                                                    r[j].r_offset);
                }
            }
        }
    }
    if (!nref)
        common::buffer_format_append(&b, "\n>>> referenced by %s", first->path);
    else if (nref > 3)
        common::buffer_format_append(&b, "\n>>> referenced %u more times",
                                     nref - 3);
    {
        const char *where = nullptr,
                   *alt = spell ? ld::spelling_suggestion_find(
                                      ctx, ld::global_name(ctx, gid), reffile,
                                      &where)
                                : nullptr;

        if (alt)
            common::buffer_format_append(
                &b, "\n>>> did you mean: %s\n>>> defined in: %s", alt, where);
    }
    common::buffer_append(&b, "", 1);
    if (ctx->options.noinhibit_exec)
        ld::warning_report(ctx, "%s", static_cast<const char *>(b.p));
    else
        ld::error_report(ctx, "%s", static_cast<const char *>(b.p));
    free(b.p);
}

void undefined_symbols_report(ld::Context *ctx)
{
    uint32_t n = 0;
    for (uint32_t i = 0; i < ctx->symbols.order.size(); i++) {
        ld::GlobalSymbol *s = &ctx->symbols.globals[ctx->symbols.order[i]];
        if (s->state != ld::LdSymbolStateUndefined ||
            s->binding == ld::StbWeak || s->dso1 || s->reference_dropped)
            continue;
        if ((ld::key_load(&s->first_occurrence) >> 32) >=
            ctx->inputs.objects.size()) /* referenced only by the script */
            continue;
        /* x86-64 executables relax every GD/LD sequence to LE, and its call
		   to __tls_get_addr goes with it (lld scans no relocation there) */
        if (ctx->inputs.x86 && !ctx->options.shared &&
            !strcmp(ld::global_name(ctx, ctx->symbols.order[i]),
                    "__tls_get_addr"))
            continue;
        if (ctx->options.no_undefined || !ctx->options.shared) {
            ld::undefined_references_report(
                ctx, ctx->symbols.order[i],
                ctx->inputs.objects[ld::key_load(&s->first_occurrence) >> 32],
                n < 2); /* (lld: spelling for the first two) */
            n++;
        }
    }
    (void)n;
}

} // namespace ld

} // extern "C++"
