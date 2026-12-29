/* -shared output: symbol versions, .dynsym, .dynstr, hash tables, .dynamic. */
module;

#include <algorithm>
#include <string_view>
#include <array>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "common/literal.h"

module ld;

import :internal;

extern "C++" {

namespace ld
{

/* ---------------- -shared: versions, dynamic sections, PHDRS ---------------- */

uint32_t symbol_name_elf_hash(const char *n)
{
    uint32_t h = 0;
    for (; *n; n++) {
        h = (h << 4) + static_cast<uint8_t>(*n);
        uint32_t g = h & 0xf0000000u;
        if (g)
            h ^= g >> 24;
        h &= ~g;
    }
    return h;
}
uint32_t symbol_name_gnu_hash(const char *n)
{
    uint32_t h = 5381;
    for (; *n; n++)
        h = h * 33 + static_cast<uint8_t>(*n);
    return h;
}

static uint32_t dynamic_string_add(ld::Context *ctx, const char *str)
{
    size_t n = strlen(str);
    for (auto string_offset : ctx->dynamic.string_offsets)
        if (!strcmp(ctx->dynamic.strings.data() + string_offset, str))
            return string_offset;
    uint32_t o = ctx->dynamic.strings.size();
    for (size_t i = 0; i <= n; i++)
        ctx->dynamic.strings.push_back(str[i]);
    ctx->dynamic.string_offsets.push_back(o);
    return o;
}

static bool
version_names_match(common::VspanRange<const ld::NamePattern> patterns,
                    ld::NameKind kind, ld::PatternSubject *subject)
{
    bool match = false;
    for (const auto &pattern : patterns)
        match = match || (pattern.kind == kind &&
                          ld::name_pattern_match(pattern, subject));
    return match;
}

/* the version the script gives the symbol, 0 for a local one, as lld's
   scanVersionScript: exact names, the first node's first, then globs, the
   last node's first, then "*" in the same order.  A node's global names come
   before its local ones, but for an anonymous node's exact ones */
static uint16_t symbol_version(ld::Context *ctx, ld::PatternSubject *subject)
{
    uint32_t count = ctx->script.dynamic_list_first;
    for (ld::NameKind kind : std::array{ld::NameKind::Exact, ld::NameKind::Glob,
                                        ld::NameKind::Everything})
        for (uint32_t i = 0; i < count; i++) {
            uint32_t which = i;
            if (kind != ld::NameKind::Exact)
                which = count - 1 - i;
            const ld::VersionNode &node = ctx->script.version_nodes[which];
            bool local = version_names_match(
                common::vspan(node.locals.data(), node.locals.size()), kind,
                subject);
            bool global = version_names_match(
                common::vspan(node.patterns.data(), node.patterns.size()), kind,
                subject);
            bool local_first = !*node.name && kind == ld::NameKind::Exact;
            if (local && (local_first || !global))
                return 0;
            if (global)
                return node.index;
        }
    return 1;
}

/* whether the script's local names hide the versioned symbol `subject`, as lld:
   name@V by any pattern of the node V, name@@V by an exact name of any node */
static bool version_is_local(const ld::Context *ctx, const ld::VersionNode *own,
                             bool is_default, ld::PatternSubject *subject)
{
    for (const auto &node : ctx->script.version_nodes)
        for (const auto &pattern : node.locals) {
            bool applies = &node == own;
            if (is_default)
                applies = pattern.kind == ld::NameKind::Exact;
            if (applies && ld::name_pattern_match(pattern, subject))
                return true;
        }
    return false;
}

/* .symver's name@V and name@@V of `o`: the symbol is `name` in the output, of
   the version V whatever the script's patterns say (lld's parseSymbolVersion) */
static void object_versions_assign(ld::Context *ctx, const ld::Object *o,
                                   ld::PatternSubject *subject)
{
    for (uint32_t s = o->first_global_index; s < o->symbol_count; s++) {
        const char *name = o->string_table + o->symbols[s].st_name;
        const char *at = strchr(name, '@');
        if (!at || at == name) [[likely]]
            continue;
        uint32_t g = o->global_slots[s - o->first_global_index];
        ld::GlobalSymbol *symbol = &ctx->symbols.globals[g];
        if (symbol->state != ld::LdSymbolStateObject ||
            ctx->inputs.objects[symbol->object] != o ||
            o->symbols[s].st_shndx == ld::ShnUndef)
            continue;
        bool is_default = at[1] == '@';
        const char *version = at + 1 + is_default;
        if (!is_default) {
            auto length = static_cast<size_t>(at - name);
            char *stem = static_cast<char *>(ld::region_alloc(length + 1));
            memcpy(stem, name, length);
            ctx->symbols.names[g] = stem;
        }
        const ld::VersionNode *node = nullptr;
        for (const auto &one : ctx->script.version_nodes)
            if (*one.name && !strcmp(one.name, version))
                node = &one;
        ld::pattern_subject_set(subject, ld::global_name(ctx, g));
        if (ld::version_is_local(ctx, node, is_default, subject)) {
            symbol->version = 0;
        } else if (node) {
            symbol->version = node->index;
            if (!is_default)
                symbol->version |= ld::SymbolVersionHidden;
        } else if (ctx->options.shared) {
            /* (an executable may define a shared object's version) */
            ld::error_report(ctx, "%s: symbol %s has undefined version %s",
                             o->path, name, version);
        }
    }
}

/* --exclude-libs: an archive's file name, or ALL, is in one of the lists, whose
   names a comma or a colon ends */
static bool archive_is_excluded(ld::Context *ctx, const char *archive)
{
    const char *slash = strrchr(archive, '/');
    std::string_view file(archive);
    if (slash)
        file = slash + 1;
    for (std::string_view list : ctx->options.excluded_archives)
        while (!list.empty()) {
            size_t length = std::min(list.find_first_of(",:"), list.size());
            std::string_view name = list.substr(0, length);
            if (name == file || name == "ALL")
                return true;
            list.remove_prefix(std::min(length + 1, list.size()));
        }
    return false;
}

void symbol_versions_assign(ld::Context *ctx)
{
    ld::PatternSubject subject{};
    for (uint32_t i = 0; i < ctx->symbols.order.size(); i++) {
        ld::GlobalSymbol *s = &ctx->symbols.globals[ctx->symbols.order[i]];
        s->version = 1;
        if (!ctx->script.dynamic_list_first ||
            s->state == ld::LdSymbolStateUndefined)
            continue;
        ld::pattern_subject_set(&subject,
                                ld::global_name(ctx, ctx->symbols.order[i]));
        s->version = ld::symbol_version(ctx, &subject);
    }
    for (const ld::Object *o : ctx->inputs.objects)
        if (o->versioned)
            ld::object_versions_assign(ctx, o, &subject);
    ld::pattern_subject_free(&subject);
    if (ctx->options.excluded_archives.empty())
        return;
    for (uint32_t g : ctx->symbols.order) {
        ld::GlobalSymbol *s = &ctx->symbols.globals[g];
        if (s->state != ld::LdSymbolStateObject)
            continue;
        const char *archive = ctx->inputs.objects[s->object]->archive;
        if (archive && ld::archive_is_excluded(ctx, archive))
            s->version = 0;
    }
}

bool input_section_is_live(ld::Context *ctx, uint32_t isec)
{
    uint32_t o = 0;
    if (isec == LD_NONE) {
        o = LD_NONE;
    } else {
        o = ctx->inputs.sections[isec].output_section;
    }
    return o != LD_NONE && o != LD_OUTPUT_SECTION_DISCARD;
}

/* _DYNAMIC: lld defines it (weak, hidden) after the script's symbols */
void dynamic_symbol_define(ld::Context *ctx)
{
    ctx->output.dynamic_live =
        ctx->options.shared && !ctx->dyn.shlib &&
        ld::input_section_is_live(ctx, ctx->output.dynamic_section);
    if (!ctx->output.dynamic_live)
        return;
    uint32_t g = ld::global_name_intern(ctx, "_DYNAMIC");
    ld::GlobalSymbol *s = &ctx->symbols.globals[g];
    if (!ld::global_symbol_is_referenced(ctx, g)) {
        ctx->symbols.order.push_back(g);
        ld::atomic_u64_min(&s->first_occurrence, ctx->symbols.script_order++);
    }
    s->state = ld::LdSymbolStateScript;
    s->expression_value =
        VCC_LITERAL(ld::ExpressionValue, .kind = ld::LdValueKindInputSection,
                    .index = ctx->output.dynamic_section, .alignment = 1);
    s->binding = ld::StbWeak;
    s->type = ld::SttNotype;
    s->visibility = ld::StvHidden;
    s->thunk = LD_NONE;
    s->version = 1;
}

/* contents and sizes of the dynamic sections (addresses are filled in later) */
void dynamic_sections_build(ld::Context *ctx)
{
    if (!ctx->output.dynamic_live)
        return;
    if (ctx->output.relative_count)
        ld::error_report(ctx, "dynamic relocations in a shared object with "
                              ".dynamic are not supported");
    ctx->dynamic.symbols.clear();
    for (uint32_t i = 0; i < ctx->symbols.order.size(); i++) {
        uint32_t g = ctx->symbols.order[i];
        ld::GlobalSymbol *s = &ctx->symbols.globals[g];
        if (!ld::global_symbol_is_in_symbol_table(ctx, g) ||
            ld::global_symbol_is_local(ctx, g))
            continue;
        if (s->state == ld::LdSymbolStateUndefined &&
            (ld::key_load(&s->first_occurrence) >> 32) >=
                ctx->inputs.objects.size())
            continue;
        ctx->dynamic.symbols.push_back(g);
    }
    /* .gnu.hash: undefined symbols first, then stable by bucket */
    uint32_t n = ctx->dynamic.symbols.size(), nund = 0;
    auto *tmp = static_cast<uint32_t *>(
        ld::region_alloc(static_cast<size_t>(n + 1) * sizeof(uint32_t)));
    for (auto entry : common::vspan(ctx->dynamic.symbols.data(), n))
        if (ctx->symbols.globals[entry].state == ld::LdSymbolStateUndefined ||
            ctx->symbols.globals[entry].demoted)
            tmp[nund++] = entry;
    uint32_t nh = n - nund;
    if (nh / 4 > 1) {
        ctx->dynamic.gnu_hash_buckets = nh / 4;
    } else {
        ctx->dynamic.gnu_hash_buckets = 1;
    }
    uint64_t words = static_cast<uint64_t>(nh) * 12 / 64;
    ctx->dynamic.gnu_hash_mask_words = 1;
    while (ctx->dynamic.gnu_hash_mask_words <=
           words) /* llvm::NextPowerOf2: strictly greater */
        ctx->dynamic.gnu_hash_mask_words <<= 1;
    ctx->dynamic.symbol_hashes = static_cast<uint32_t *>(
        ld::region_alloc(static_cast<size_t>(n + 1) * sizeof(uint32_t)));
    uint32_t w = nund;
    for (uint32_t b = 0; b < ctx->dynamic.gnu_hash_buckets; b++)
        for (uint32_t i = 0; i < n; i++) {
            ld::GlobalSymbol *s =
                &ctx->symbols.globals[ctx->dynamic.symbols[i]];
            if (s->state == ld::LdSymbolStateUndefined || s->demoted)
                continue;
            if (ld::symbol_name_gnu_hash(
                    ld::global_name(ctx, ctx->dynamic.symbols[i])) %
                    ctx->dynamic.gnu_hash_buckets ==
                b)
                tmp[w++] = ctx->dynamic.symbols[i];
        }
    if (n)
        memcpy(ctx->dynamic.symbols.data(), tmp, n * sizeof(uint32_t));
    ctx->dynamic.first_hashed_symbol = nund + 1;
    /* .dynstr: symbol names, then the file's name and version names */
    ctx->dynamic.strings.clear();
    ctx->dynamic.string_offsets.clear();
    ctx->dynamic.strings.push_back(0);
    ctx->dynamic.symbol_names = static_cast<uint32_t *>(
        ld::region_alloc(static_cast<size_t>(n + 1) * sizeof(uint32_t)));
    for (uint32_t i = 0; i < n; i++) {
        ctx->symbols.globals[ctx->dynamic.symbols[i]].dynamic_index = i + 1;
        ctx->dynamic.symbol_hashes[i] = ld::symbol_name_gnu_hash(
            ld::global_name(ctx, ctx->dynamic.symbols[i]));
        ctx->dynamic.symbol_names[i] = ld::dynamic_string_add(
            ctx, ld::global_name(ctx, ctx->dynamic.symbols[i]));
    }
    const char *fname = nullptr;
    if (ctx->options.soname) {
        fname = ctx->options.soname;
    } else {
        fname = ctx->options.output_path;
    }
    ctx->dynamic.version_name_offsets =
        static_cast<uint32_t *>(ld::region_alloc(
            (ctx->script.version_definition_count + 1) * sizeof(uint32_t)));
    if (ctx->script.version_definition_count) {
        ctx->dynamic.soname_offset = ld::dynamic_string_add(ctx, fname);
        for (uint32_t v = 0, k = 0; v < ctx->script.version_nodes.size(); v++)
            if (*ctx->script.version_nodes[v].name)
                ctx->dynamic.version_name_offsets[k++] = ld::dynamic_string_add(
                    ctx, ctx->script.version_nodes[v].name);
    }
    if (ctx->options.soname)
        ctx->dynamic.soname_offset =
            ld::dynamic_string_add(ctx, ctx->options.soname);
    if (ctx->options.rpath)
        ctx->dynamic.rpath_offset =
            ld::dynamic_string_add(ctx, ctx->options.rpath);
    ctx->dynamic.entry_count =
        (ctx->options.rpath != nullptr) + (ctx->options.soname ? 1 : 0) +
        (ctx->options.bsymbolic ? 1 : 0) + 4 + 2 +
        (ctx->script.version_definition_count ? 3 : 0) + 1;

    ctx->inputs.sections[ctx->output.dynsym_section].size =
        static_cast<uint64_t>(n + 1) * sizeof(ld::ElfSymbol);
    ctx->inputs.sections[ctx->output.dynstr_section].size =
        ctx->dynamic.strings.size();
    ctx->inputs.sections[ctx->output.hash_section].size =
        static_cast<uint64_t>(2 + 2 * (n + 1)) * 4;
    ctx->inputs.sections[ctx->output.gnu_hash_section].size =
        16 + static_cast<uint64_t>(ctx->dynamic.gnu_hash_mask_words) * 8 +
        static_cast<uint64_t>(ctx->dynamic.gnu_hash_buckets) * 4 +
        static_cast<uint64_t>(nh) * 4;
    if (ctx->output.versym_section != LD_NONE) {
        ctx->inputs.sections[ctx->output.versym_section].size =
            static_cast<uint64_t>(n + 1) * 2;
        ctx->inputs.sections[ctx->output.verdef_section].size =
            static_cast<uint64_t>(ctx->script.version_definition_count + 1) *
            28;
    }
    ctx->inputs.sections[ctx->output.dynamic_section].size =
        static_cast<uint64_t>(ctx->dynamic.entry_count) * 16;
}

/* sh_link / sh_info of the dynamic sections */
void dynamic_section_links_set(ld::Context *ctx)
{
    if (!ctx->output.dynamic_live)
        return;
    uint32_t ds = ctx->script
                      .sections[ld::input_section_output_section(
                          ctx, ctx->output.dynsym_section)]
                      .section_header_index,
             dstr = ctx->script
                        .sections[ld::input_section_output_section(
                            ctx, ctx->output.dynstr_section)]
                        .section_header_index;
    ctx->script
        .sections[ld::input_section_output_section(ctx,
                                                   ctx->output.dynsym_section)]
        .link = dstr;
    ctx->script
        .sections[ld::input_section_output_section(ctx,
                                                   ctx->output.dynsym_section)]
        .info = 1; /* no local dynamic symbols */
    ctx->script
        .sections[ld::input_section_output_section(ctx,
                                                   ctx->output.hash_section)]
        .link = ds;
    ctx->script
        .sections[ld::input_section_output_section(
            ctx, ctx->output.gnu_hash_section)]
        .link = ds;
    ctx->script
        .sections[ld::input_section_output_section(ctx,
                                                   ctx->output.dynamic_section)]
        .link = dstr;
    if (ctx->output.versym_section != LD_NONE) {
        ctx->script
            .sections[ld::input_section_output_section(
                ctx, ctx->output.versym_section)]
            .link = ds;
        ctx->script
            .sections[ld::input_section_output_section(
                ctx, ctx->output.verdef_section)]
            .link = dstr;
        ctx->script
            .sections[ld::input_section_output_section(
                ctx, ctx->output.verdef_section)]
            .info = ctx->script.version_definition_count + 1;
    }
}

static uint8_t *input_section_image_pointer(ld::Context *ctx, uint32_t isec)
{
    return ctx->output.image +
           ctx->script.sections[ld::input_section_output_section(ctx, isec)]
               .offset +
           ctx->inputs.sections[isec].offset;
}

/* .gnu.version_d: the file's base definition, then the script's named nodes */
void version_definitions_write(ld::Context *ctx, uint8_t *vd,
                               uint32_t soname_offset,
                               const uint32_t *name_offsets)
{
    const char *fname = ctx->options.output_path;

    if (ctx->options.soname)
        fname = ctx->options.soname;
    for (uint32_t k = 0; k <= ctx->script.version_definition_count; k++) {
        uint8_t *e = vd + 28 * k;
        const char *nm = fname;
        if (k)
            for (uint32_t v = 0, c = 0; v < ctx->script.version_nodes.size();
                 v++)
                if (*ctx->script.version_nodes[v].name && ++c == k)
                    nm = ctx->script.version_nodes[v].name;
        uint16_t ver = 1, flags = 0, ndx = static_cast<uint16_t>(k + 1),
                 cnt = 1;
        uint32_t next = 28, name = soname_offset;

        if (!k)
            flags = 1; /* VER_FLG_BASE */
        else
            name = name_offsets[k - 1];
        if (k == ctx->script.version_definition_count)
            next = 0;
        memcpy(e, &ver, 2);
        memcpy(e + 2, &flags, 2);
        memcpy(e + 4, &ndx, 2);
        memcpy(e + 6, &cnt, 2);
        vbytes_store_u32(e + 8, ld::symbol_name_elf_hash(nm));
        vbytes_store_u32(e + 12, 20);
        vbytes_store_u32(e + 16, next);
        vbytes_store_u32(e + 20, name);
        vbytes_store_u32(e + 24, 0);
    }
}

void dynamic_sections_write(ld::Context *ctx)
{
    if (!ctx->output.dynamic_live)
        return;
    uint32_t n = ctx->dynamic.symbols.size();
    auto *ds = static_cast<ld::ElfSymbol *>(static_cast<void *>(
        ld::input_section_image_pointer(ctx, ctx->output.dynsym_section)));
    for (uint32_t i = 0; i < n; i++) {
        uint32_t g = ctx->dynamic.symbols[i];
        ld::GlobalSymbol *s = &ctx->symbols.globals[g];
        ld::ElfSymbol *d = &ds[i + 1];
        d->st_name = ctx->dynamic.symbol_names[i];
        d->st_info = static_cast<uint8_t>(s->binding << 4 | s->type);
        d->st_other = s->visibility;
        if (s->state == ld::LdSymbolStateScript) {
            if (s->expression_value.kind == ld::LdValueKindAbsolute) {
                d->st_shndx = ld::ShnAbs;
            } else if (s->expression_value.kind ==
                       ld::LdValueKindOutputSection) {
                d->st_shndx =
                    static_cast<uint16_t>(ld::output_section_header_index(
                        ctx, s->expression_value.index));
            } else {
                d->st_shndx = ld::symbol_section_index_of_input_section(
                    ctx, s->expression_value.index);
            }
            d->st_value = ld::global_symbol_address(ctx, g);
        } else if (s->state == ld::LdSymbolStateObject && !s->demoted) {
            if (s->input_section == LD_NONE) {
                d->st_shndx = ld::ShnAbs;
            } else {
                d->st_shndx = ld::symbol_section_index_of_input_section(
                    ctx, s->input_section);
            }
            d->st_value = ld::symbol_table_value(
                ctx, s->type, ld::global_symbol_address(ctx, g));
            d->st_size = s->size;
        }
    }
    memcpy(ld::input_section_image_pointer(ctx, ctx->output.dynstr_section),
           ctx->dynamic.strings.data(), ctx->dynamic.strings.size());
    /* .hash: nbucket = nchain = symbol count */
    uint8_t *h = ld::input_section_image_pointer(ctx, ctx->output.hash_section);
    uint32_t nb = n + 1,
             *bk = static_cast<uint32_t *>(static_cast<void *>(h + 8)),
             *ch = bk + nb;
    vbytes_store_u32(h, nb);
    vbytes_store_u32(h + 4, nb);
    for (uint32_t i = 0; i < n; i++) {
        uint32_t b = ld::symbol_name_elf_hash(
                         ld::global_name(ctx, ctx->dynamic.symbols[i])) %
                     nb;
        ch[i + 1] = bk[b];
        bk[b] = i + 1;
    }
    /* .gnu.hash */
    uint8_t *gh =
        ld::input_section_image_pointer(ctx, ctx->output.gnu_hash_section);
    vbytes_store_u32(gh, ctx->dynamic.gnu_hash_buckets);
    vbytes_store_u32(gh + 4, ctx->dynamic.first_hashed_symbol);
    vbytes_store_u32(gh + 8, ctx->dynamic.gnu_hash_mask_words);
    vbytes_store_u32(gh + 12, 26);
    auto *bloom = static_cast<uint64_t *>(static_cast<void *>(gh + 16));
    uint32_t *gb = static_cast<uint32_t *>(static_cast<void *>(
                 gh + 16 + ctx->dynamic.gnu_hash_mask_words * 8)),
             *gv = gb + ctx->dynamic.gnu_hash_buckets;
    uint32_t old = LD_NONE;
    for (uint32_t i = ctx->dynamic.first_hashed_symbol - 1; i < n; i++) {
        uint32_t hv = ctx->dynamic.symbol_hashes[i],
                 b = hv % ctx->dynamic.gnu_hash_buckets;
        bloom[(hv / 64) & (ctx->dynamic.gnu_hash_mask_words - 1)] |=
            static_cast<uint64_t>(1) << (hv % 64) | static_cast<uint64_t>(1)
                                                        << ((hv >> 26) % 64);
        bool last = i + 1 == n || ctx->dynamic.symbol_hashes[i + 1] %
                                          ctx->dynamic.gnu_hash_buckets !=
                                      b;
        if (last) {
            *gv++ = hv | 1;
        } else {
            *gv++ = hv & ~1u;
        }
        if (b != old) {
            gb[b] = i + 1;
            old = b;
        }
    }
    /* .gnu.version, .gnu.version_d */
    if (ctx->output.versym_section != LD_NONE) {
        uint8_t *vs =
            ld::input_section_image_pointer(ctx, ctx->output.versym_section);
        for (uint32_t i = 0; i < n; i++) {
            uint16_t v = ctx->symbols.globals[ctx->dynamic.symbols[i]].version;
            memcpy(vs + 2 * (i + 1), &v, 2);
        }
        ld::version_definitions_write(
            ctx,
            ld::input_section_image_pointer(ctx, ctx->output.verdef_section),
            ctx->dynamic.soname_offset, ctx->dynamic.version_name_offsets);
    }
    /* .dynamic (lld DynamicSection::computeContents order) */
    uint8_t *dy =
        ld::input_section_image_pointer(ctx, ctx->output.dynamic_section);
    uint32_t at = 0;
#define LD_DYNAMIC_ENTRY_APPEND(tag, v)                                        \
    do {                                                                       \
        vbytes_store_u64(dy + 16 * at, (uint64_t)(tag));                       \
        vbytes_store_u64(dy + 16 * at + 8, (uint64_t)(v));                     \
        at++;                                                                  \
    } while (0)
    if (ctx->options.soname)
        LD_DYNAMIC_ENTRY_APPEND(ld::DtSoname, ctx->dynamic.soname_offset);
    if (ctx->options.rpath) {
        uint64_t tag = 29; /* DT_RUNPATH */
        if (ctx->options.old_dtags)
            tag = 15; /* DT_RPATH */
        LD_DYNAMIC_ENTRY_APPEND(tag, ctx->dynamic.rpath_offset);
    }
    if (ctx->options.bsymbolic)
        LD_DYNAMIC_ENTRY_APPEND(ld::DtFlags, ld::DfSymbolic);
    LD_DYNAMIC_ENTRY_APPEND(
        ld::DtSymtab,
        ld::input_section_address(ctx, ctx->output.dynsym_section, 0));
    LD_DYNAMIC_ENTRY_APPEND(ld::DtSyment, sizeof(ld::ElfSymbol));
    LD_DYNAMIC_ENTRY_APPEND(
        ld::DtStrtab,
        ld::input_section_address(ctx, ctx->output.dynstr_section, 0));
    LD_DYNAMIC_ENTRY_APPEND(ld::DtStrsz, ctx->dynamic.strings.size());
    LD_DYNAMIC_ENTRY_APPEND(
        DT_GNU_HASH,
        ld::input_section_address(ctx, ctx->output.gnu_hash_section, 0));
    LD_DYNAMIC_ENTRY_APPEND(ld::DtHash, ld::input_section_address(
                                            ctx, ctx->output.hash_section, 0));
    if (ctx->output.versym_section != LD_NONE) {
        LD_DYNAMIC_ENTRY_APPEND(
            DT_VERSYM,
            ld::input_section_address(ctx, ctx->output.versym_section, 0));
        LD_DYNAMIC_ENTRY_APPEND(
            DT_VERDEF,
            ld::input_section_address(ctx, ctx->output.verdef_section, 0));
        LD_DYNAMIC_ENTRY_APPEND(DT_VERDEFNUM,
                                ctx->script.version_definition_count + 1);
    }
    LD_DYNAMIC_ENTRY_APPEND(ld::DtNull, 0);
#undef LD_DYNAMIC_ENTRY_APPEND
}

} // namespace ld

} // extern "C++"
