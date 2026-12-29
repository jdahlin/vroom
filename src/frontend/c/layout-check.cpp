/* vcc front end: the record layout self-check (-fdump-record-layouts) that clang verifies */
module;

#include <array>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

module cc;

import :internal;

extern "C++" {

namespace cc
{

/* x86-64: functions clang 23 declares itself (TARGET_HEADER_BUILTIN): naming one other than in a
   call is an error there ("builtin functions must be directly called"), so no claim about its type */
static bool x86_header_builtin(cc::Context *c, uint32_t name)
{
    static const auto names = std::to_array<const char *const>(
        {"__rdtsc", "_m_prefetch", "_m_prefetchw", "_mm_clflush", "_mm_getcsr",
         "_mm_lfence", "_mm_mfence", "_mm_pause", "_mm_prefetch", "_mm_setcsr",
         "_mm_sfence"});

    if (!cc::target_is_x86_64(c))
        return false;
    for (const auto *entry : names)
        if (static_cast<size_t>(cc::identifier_length(name)) == strlen(entry) &&
            !memcmp(cc::identifier_string(name), entry,
                    static_cast<size_t>(cc::identifier_length(name))))
            return true;
    return false;
}

/* ---------------- layout checks (clang verifies them) ---------------- */

static void layout_check_fields(cc::Context *c, common::Buffer *o,
                                const char *rname, uint32_t ti, uint64_t base,
                                const char *prefix)
{
    const cc::Tag *r = &c->types.tags[ti];

    for (const auto &entry : r->fields_range()) {
        const cc::Field *f = &entry;

        if (f->bitfield)
            continue;
        if (!f->name) {
            if (cc::type_is_record(c, f->ty))
                cc::layout_check_fields(c, o, rname, cc::type_at(c, f->ty)->aux,
                                        base + f->off / 8, prefix);
            continue;
        }
        common::buffer_format_append(
            o,
            "_Static_assert(__builtin_offsetof(%s, %s%.*s) "
            "== %llu, \"vcc\");\n",
            rname, prefix, cc::identifier_length(f->name),
            cc::identifier_string(f->name),
            static_cast<unsigned long long>(base + f->off / 8));
    }
}

void layout_check(cc::Context *c)
{
    common::Buffer o = {};
    std::array<char, 512> rn;

    common::buffer_format_append(&o, "\n/* vcc layout checks */\n");
    for (uint32_t i = 0; i < c->types.ntag; i++) {
        const cc::Tag *r = &c->types.tags[i];
        int k = c->types.ty[r->ty].kind;

        if (!(r->flags & cc::AstRecordFlagComplete))
            continue;
        if (r->name) {
            uint32_t s = cc::tag_lookup(c, r->name);

            if (!s || static_cast<uint32_t>(c->syms[s].val) != i)
                continue;
            snprintf(rn.data(), sizeof(rn), "%s %.*s",
                     k == cc::AstTypeStruct  ? "struct"
                     : k == cc::AstTypeUnion ? "union"
                                             : "enum",
                     cc::identifier_length(r->name),
                     cc::identifier_string(r->name));
        } else if (r->typedef_name) {
            uint32_t s = cc::symbol_lookup(c, r->typedef_name);

            if (!s || c->syms[s].kind != cc::AstSymbolTypedef ||
                cc::ast_type_index(c->syms[s].ty) != r->ty)
                continue;
            snprintf(rn.data(), sizeof(rn), "%.*s",
                     cc::identifier_length(r->typedef_name),
                     cc::identifier_string(r->typedef_name));
        } else {
            continue;
        }
        common::buffer_format_append(&o,
                                     "_Static_assert(sizeof(%s) == %llu && "
                                     "_Alignof(%s) == %u, \"vcc\");\n",
                                     rn.data(),
                                     static_cast<unsigned long long>(r->size),
                                     rn.data(), r->align);
        if (k == cc::AstTypeEnum) {
            const char *bn = cc::type_integer_name(
                cc::type_kind(c, c->types.ty[r->ty].base));

            if (bn)
                common::buffer_format_append(
                    &o,
                    "_Static_assert(__builtin_types_"
                    "compatible_p(%s, %s), \"vcc\");\n",
                    rn.data(), bn);
            continue;
        }
        cc::layout_check_fields(c, &o, rn.data(), i, 0, "");
    }
    for (uint32_t i = 0; i < c->ntoplevel; i++) {
        const cc::Sym *s = &c->syms[c->toplevel[i]];

        if (!s->name || cc::symbol_lookup(c, s->name) != c->toplevel[i])
            continue;
        if (s->kind == cc::AstSymbolTypedef) {
            if (cc::type_complete(c, s->ty) && !cc::type_is_function(c, s->ty))
                common::buffer_format_append(
                    &o,
                    "_Static_assert(sizeof(%.*s) == %llu && _Alignof(%.*s) == "
                    "%u, \"vcc\");\n",
                    cc::identifier_length(s->name),
                    cc::identifier_string(s->name),
                    static_cast<unsigned long long>(cc::type_size(c, s->ty)),
                    cc::identifier_length(s->name),
                    cc::identifier_string(s->name),
                    cc::type_alignment(c, s->ty));
        } else if (s->kind == cc::AstSymbolVariable &&
                   cc::type_complete(c, s->ty)) {
            common::buffer_format_append(
                &o, "_Static_assert(sizeof(%.*s) == %llu, \"vcc\");\n",
                cc::identifier_length(s->name), cc::identifier_string(s->name),
                static_cast<unsigned long long>(cc::type_size(c, s->ty)));
        }
        if ((s->kind == cc::AstSymbolVariable ||
             s->kind == cc::AstSymbolFunction) &&
            !(s->kind == cc::AstSymbolFunction &&
              x86_header_builtin(c, s->name))) {
            std::array<char, 4096> b_bytes;
            common::Buffer b{};
            bool ok = true;

            common::buffer_fixed(&b, b_bytes.data(), sizeof(b_bytes));
            cc::type_spell(c, s->ty, "", &b, &ok);
            if (ok)
                common::buffer_format_append(
                    &o,
                    "_Static_assert(__builtin_types_compatible_p(__typeof__(%.*"
                    "s), %s), \"vcc\");\n",
                    cc::identifier_length(s->name),
                    cc::identifier_string(s->name), b.p);
        }
    }
    /* enumerators: value and type */
    for (uint32_t i = 1; i < c->nsym; i++) {
        const cc::Sym *s = &c->syms[i];
        const char *tn = nullptr;

        if (s->kind != cc::AstSymbolEnumerator || s->depth != 0 ||
            cc::symbol_lookup(c, s->name) != i)
            continue;
        tn = cc::type_integer_name(
            cc::type_kind(c, cc::type_kind(c, s->ty) == cc::AstTypeEnum
                                 ? cc::type_at(c, s->ty)->base
                                 : s->ty));
        if (!tn)
            continue;
        common::buffer_format_append(
            &o,
            "_Static_assert((%.*s) == %lldLL && "
            "__builtin_types_compatible_p(__typeof__(%.*s), %s), \"vcc\");\n",
            cc::identifier_length(s->name), cc::identifier_string(s->name),
            static_cast<long long>(s->val), cc::identifier_length(s->name),
            cc::identifier_string(s->name), tn);
    }
    if (!port::file_write_all(c->o->outfd, o.p, o.n))
        common::job_fail_errno("write error");
    common::buffer_release(&o);
}

} // namespace cc

} // extern "C++"
