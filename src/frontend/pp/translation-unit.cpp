/* vcc preprocessor: opening, closing and describing one translation unit (pp_open, pp_close) */
#include "port/memory.h"
#include "port/path.h"
#include "common/attributes.h"
#include "port/fd.h"
#include "port/sync.h"
#include <array>
#include "pp-internal.h"
#include "port/reserve.h"
#include "common/fail.h"

namespace pp
{

/* address space, backed as touched: NORESERVE, or Linux's heuristic overcommit
   refuses the 16 GB shared region on a machine with less RAM + swap */
VPRIV void *address_space_reserve(size_t n)
{
    void *p = port::vaddress_reserve(n);

    if (!p)
        common::job_fail_errno("cannot reserve the preprocessor's memory");
    return p;
}

/* the builtin macros: process-wide, so equal in every TU */
static const struct {
    const char *n;
    int b;
} builtin_macro_names[] = {
    {.n = "__FILE__", .b = pp::PpBuiltinFile},
    {.n = "__LINE__", .b = pp::PpBuiltinLine},
    {.n = "__COUNTER__", .b = pp::PpBuiltinCounter},
    {.n = "__DATE__", .b = pp::PpBuiltinDate},
    {.n = "__TIME__", .b = pp::PpBuiltinTime},
    {.n = "__TIMESTAMP__", .b = pp::PpBuiltinTimestamp},
    {.n = "__BASE_FILE__", .b = pp::PpBuiltinBaseFile},
    {.n = "__FILE_NAME__", .b = pp::PpBuiltinFileName},
    {.n = "__INCLUDE_LEVEL__", .b = pp::PpBuiltinIncludeLevel},
    {.n = "_Pragma", .b = pp::PpBuiltinPragma},
    {.n = "__pragma", .b = pp::PpBuiltinMicrosoftPragma},
    {.n = "__FLT_EVAL_METHOD__", .b = pp::PpBuiltinFltEvalMethod},
    {.n = "__has_attribute", .b = pp::PpBuiltinHasAttribute},
    {.n = "__has_builtin", .b = pp::PpBuiltinHasBuiltin},
    {.n = "__has_feature", .b = pp::PpBuiltinHasFeature},
    {.n = "__has_extension", .b = pp::PpBuiltinHasExtension},
    {.n = "__has_c_attribute", .b = pp::PpBuiltinHasCAttribute},
    {.n = "__has_cpp_attribute",
     .b = pp::PpBuiltinHasCppAttribute}, /* one per language, as clang */
    {.n = "__has_declspec_attribute", .b = pp::PpBuiltinHasDeclspecAttribute},
    {.n = "__has_warning", .b = pp::PpBuiltinHasWarning},
    {.n = "__is_identifier", .b = pp::PpBuiltinIsIdentifier},
    {.n = "__has_include", .b = pp::PpBuiltinHasInclude},
    {.n = "__has_include_next", .b = pp::PpBuiltinHasIncludeNext},
    {.n = "__has_embed", .b = pp::PpBuiltinHasEmbed},
    {.n = "__has_constexpr_builtin", .b = pp::PpBuiltinHasConstexprBuiltin},
    {.n = "__is_target_arch", .b = pp::PpBuiltinIsTargetArchitecture},
    {.n = "__is_target_os", .b = pp::PpBuiltinIsTargetOs},
    {.n = "__is_target_vendor", .b = pp::PpBuiltinIsTargetVendor},
    {.n = "__is_target_environment", .b = pp::PpBuiltinIsTargetEnvironment},
    {.n = "__is_target_variant_os", .b = pp::PpBuiltinIsTargetVariantOs},
    {.n = "__is_target_variant_environment",
     .b = pp::PpBuiltinIsTargetVariantEnvironment},
    {.n = "__building_module", .b = pp::PpBuiltinBuildingModule},
};

static const pp::Macro *builtin_macros[std::size(pp::builtin_macro_names)];

static void builtin_macros_init()
{
    for (size_t i = 0; i < std::size(pp::builtin_macro_names); i++) {
        auto *m =
            static_cast<pp::Macro *>(pp::shared_allocate(sizeof(pp::Macro)));

        memset(m, 0, sizeof(*m));
        m->kind = pp::PpMacroBuiltin;
        m->builtin = static_cast<uint8_t>(pp::builtin_macro_names[i].b);
        m->name = common::intern_cstr(pp::builtin_macro_names[i].n);
        m->body = pp::macro_empty_body;
        pp::builtin_macros[i] = m;
    }
}

/* a TU's tables, reused from one TU to the next (pp_open takes a set, pp_close gives it back) */
static port::JobRegionPool translation_unit_pool = VJOB_REGION_POOL_INIT(8);
static thread_local port::JobRegion *translation_unit_regions;

/* the main file from stdin (pp_opts.main_src): lexed here as <built-in> is, its bytes immortal like a cached file's */
static VNOINLINE VCOLD const lex::File *stdin_file_lex(pp::Context *p,
                                                       const pp::Opts *o)
{
    size_t ml = o->main_len;
    char *ms = static_cast<char *>(pp::shared_allocate(ml + 129));
    auto *f = static_cast<lex::File *>(
        common::arena_alloc(&p->permanent_region, sizeof(lex::File)));
    auto *mt = static_cast<lex::Token *>(common::arena_alloc(
        &p->permanent_region, (ml + 2) * sizeof(lex::Token)));
    void *lex_scratch =
        port::job_region_acquire(&pp::translation_unit_regions[7],
                                 lex::scratch_size(ml) + 4096, "pp.lexscratch");

    memcpy(ms, o->main_src, ml);
    memset(ms + ml, 0, 129);
    memset(f, 0, sizeof(*f));
    f->path = o->main;
    f->src = ms;
    f->size = static_cast<uint32_t>(ml);
    f->ntok = lex::tokenize(ms, ml, mt, lex_scratch);
    f->tok = mt;
    port::job_region_release(&pp::translation_unit_regions[7],
                             VJOB_REGION_SCRATCH);
    return f;
}

/* a buffer of the TU's own, lexed; its bytes immortal (interned identifiers
   point into it) */
static void text_file_lex(pp::Context *p, lex::File *f, const char *name,
                          const char *text, size_t n)
{
    char *src = static_cast<char *>(pp::shared_allocate(n + 129));
    auto *tok = static_cast<lex::Token *>(common::arena_alloc(
        &p->permanent_region, (n + 2) * sizeof(lex::Token)));
    void *lex_scratch =
        port::job_region_acquire(&pp::translation_unit_regions[7],
                                 lex::scratch_size(n) + 4096, "pp.lexscratch");

    memcpy(src, text, n);
    memset(src + n, 0, 129);
    f->path = name;
    f->src = src;
    f->size = static_cast<uint32_t>(n);
    f->ntok = lex::tokenize(src, n, tok, lex_scratch);
    f->tok = tok;
    port::job_region_release(&pp::translation_unit_regions[7],
                             VJOB_REGION_SCRATCH);
    if (p->options->no_digraphs)
        *f = *lex::file_without_digraphs(f);
    if (p->options->split_dollars)
        *f = *lex::file_dollars_split(f);
}

/* the main file as the options read it: trigraphs, C89 comments, ... */
static const lex::File *main_file_convert(const pp::Opts *o, const lex::File *f)
{
    if (o->trigraphs)
        f = lex::file_trigraphs_replace(f, o->cxx != 0);
    if (o->c89)
        f = lex::file_c89_convert(f);
    if (o->no_digraphs)
        f = lex::file_without_digraphs(f);
    if (pp::digit_separators(o))
        f = lex::file_digit_separators_join(f);
    if (o->split_dollars)
        f = lex::file_dollars_split(f);
    return f;
}

pp::Context *pp_open(const pp::Opts *o)
{
    auto *p = static_cast<pp::Context *>(port::job_region_acquire(
        &(pp::translation_unit_regions =
              port::job_region_pool_take(&pp::translation_unit_pool))[0],
        sizeof(pp::Context), "pp"));
    const lex::File *mf;
    size_t n = strlen(o->predef);

    common::intern_init();
    p->prefix = nullptr;
    p->regions = pp::translation_unit_regions;
    p->options = o;
    p->identifier_hooks = (o->cxx >= 20 && o->cxx < 98);
    p->warning_cache_options =
        nullptr; /* (the region may be a previous TU's) */
    p->unused_macros = nullptr;
    p->unused_macro_count = p->unused_macro_capacity = 0;
    {
        const char *t = getenv("VCC_TRACK_DIAG");

        p->diagnostic_track = t && *t && *t != '0';
    }
    p->diagnostic_color =
        o->diag_color > 0 ||
        (o->diag_color == 0 && port::file_is_terminal(o->errfd ? o->errfd : 2));
    p->contexts = static_cast<pp::PpContext *>(port::job_region_acquire(
        &pp::translation_unit_regions[1],
        PP_CONTEXT_MAX * sizeof(pp::PpContext), "pp.cx"));
    common::region_init(
        &p->permanent_region,
        port::job_region_acquire(&pp::translation_unit_regions[2], 1ull << 30,
                                 "pp.perm"),
        1ull << 30);
    common::region_init(
        &p->temporary_region,
        port::job_region_acquire(&pp::translation_unit_regions[3], 1ull << 32,
                                 "pp.tmp"),
        1ull << 32);
    p->search_path_signatures = static_cast<uint32_t *>(common::arena_alloc(
        &p->permanent_region,
        (static_cast<size_t>(o->ndirs) + 1) * sizeof(uint32_t)));
    if (!pp::header_cache_signatures_get(o, &p->options_signature,
                                         p->search_path_signatures) ||
        o->no_header_cache)
        p->options_signature = PP_HEADER_CACHE_NONE;
    p->scratch_tokens = static_cast<pp::Ptok *>(port::job_region_acquire(
        &pp::translation_unit_regions[4],
        PP_SCRATCH_TOKENS_MAX * sizeof(pp::Ptok), "pp.sv"));
    p->files = static_cast<pp::FileEntry *>(
        port::job_region_acquire(&pp::translation_unit_regions[5],
                                 (1u << 20) * sizeof(pp::FileEntry), "pp.fe"));
    p->once_files = static_cast<const lex::File **>(common::arena_alloc(
        &p->permanent_region, 256 * sizeof(*p->once_files)));
    p->once_file_capacity = 256;
    p->pushed_macros =
        static_cast<decltype(p->pushed_macros)>(common::arena_alloc(
            &p->permanent_region, 4096 * sizeof(*p->pushed_macros)));
    p->line_marks = static_cast<pp::LineMark *>(
        port::job_region_acquire(&pp::translation_unit_regions[6],
                                 65536 * sizeof(*p->line_marks), "pp.lm"));
    {
        static port::Once once = PORT_ONCE_INIT;

        port::once(&once, pp::builtin_macros_init);
        for (size_t i = 0; i < std::size(pp::builtin_macro_names); i++) {
            int selected;
            if (o->cxx) {
                selected = pp::PpBuiltinHasCAttribute;
            } else {
                selected = pp::PpBuiltinHasCppAttribute;
            }
            if (pp::builtin_macro_names[i].b != selected &&
                (pp::builtin_macro_names[i].b != pp::PpBuiltinMicrosoftPragma ||
                 o->ms_pragma))
                pp::macro_table_set(p, pp::builtin_macros[i]->name,
                                    pp::builtin_macros[i]);
        }
    }

    if (o->main_src) {
        mf = pp::main_file_convert(o, pp::stdin_file_lex(p, o));
    } else {
        /* the caller's string is unpadded; lex_file_get hashes by words (ASan) */
        size_t ml = strlen(o->main);
        char *mp = static_cast<char *>(
            common::arena_alloc(&p->permanent_region, ml + 16));

        memcpy(mp, o->main, ml);
        memset(mp + ml, 0, 16);
        mf = pp::path_try(o, mp, ml);
    }
    if (!mf) {
        std::array<char, 4200> m;
        std::array<char, 4200> fp;
        port::FileStat st;
        bool big;

        /* the lexer takes files below 2 GB (32-bit offsets): say so rather than "cannot read" */
        const char *selected_2;
        if (!port::path_is_absolute(o->main) && o->cwd) {
            selected_2 = o->cwd;
        } else {
            selected_2 = "";
        }
        const char *selected_3;
        if (!port::path_is_absolute(o->main) && o->cwd) {
            selected_3 = "/";
        } else {
            selected_3 = "";
        }
        snprintf(fp.data(), sizeof(fp), "%s%s%s", selected_2, selected_3,
                 o->main);
        big = !port::path_stat(fp.data(), &st) && st.st_size >= (1ll << 31);
        int l = snprintf(m.data(), sizeof(m),
                         big ? "vcc: error: %s: file too large (2 GB or more)\n"
                             : "vcc: error: %s: cannot read\n",
                         o->main);

        int __fd;
        if (o->errfd) {
            __fd = o->errfd;
        } else {
            __fd = 2;
        }
        size_t selected_4;
        if (l < static_cast<int>(sizeof(m))) {
            selected_4 = static_cast<size_t>(l);
        } else {
            selected_4 = static_cast<size_t>(static_cast<int>(sizeof(m)) - 1);
        }
        (void)!port::file_write_bytes(__fd, m.data(),
                                      static_cast<size_t>(selected_4));
        pp::pp_close(p);
        return nullptr;
    }
    {
        /* a fatal error here (unbalanced conditionals) ends the TU, not the process */
        jmp_buf jb;

        p->fatal_jump = &jb;
        if (setjmp(jb)) {
            pp::diag_summary_print(p); /* ("1 error generated.", as clang) */
            pp::pp_close(p);
            return nullptr;
        }
        pp::file_enter(p, mf, o->main, -1);
        p->fatal_jump = nullptr;
    }
    p->base_file_name = p->files[0].name;
    p->base_file_name_length = p->files[0].name_length;

    /* "<built-in>": the predefines, -D/-U and -include, on top of the main file */
    pp::text_file_lex(p, &p->builtin_file, "<built-in>", o->predef, n);
    pp::file_enter(p, &p->builtin_file, "<built-in>", -1);
    return p;
}
/* the #include search path changes (a unit after a prefix) */
static void search_path_set(pp::Context *p, const pp::Opts *from)
{
    /* the unit's options with from's search path and warnings: from may be a
       command line only partly resolved (cxx_delta) */
    auto *o = static_cast<pp::Opts *>(
        common::arena_alloc(&p->permanent_region, sizeof(pp::Opts)));

    *o = *p->options;
    o->dirs = from->dirs, o->ndirs = from->ndirs, o->nquote = from->nquote;
    o->nsys1 = from->nsys1, o->xc0 = from->xc0, o->xc1 = from->xc1;
    o->edirs = from->edirs, o->nedirs = from->nedirs;
    o->fwdirs = from->fwdirs, o->nfwdirs = from->nfwdirs;
    o->wargs = from->wargs, o->nwargs = from->nwargs;
    o->cwd = from->cwd;
    p->options = o;
    p->warning_cache_options = nullptr;
    p->search_path_signatures = static_cast<uint32_t *>(common::arena_alloc(
        &p->permanent_region,
        (static_cast<size_t>(o->ndirs) + 1) * sizeof(uint32_t)));
    if (!pp::header_cache_signatures_get(o, &p->options_signature,
                                         p->search_path_signatures) ||
        o->no_header_cache)
        p->options_signature = PP_HEADER_CACHE_NONE;
}

void options_restore(pp::Context *p, const pp::Opts *o)
{
    p->options = o;
    p->warning_cache_options = nullptr;
}

bool main_enter(pp::Context *p, const pp::LaterMain &main)
{
    if (p->context_depth != 1)
        return false;
    if (main.search)
        pp::search_path_set(p, main.search);

    const pp::Opts *o = p->options;
    size_t n = strlen(main.path);
    char *name =
        static_cast<char *>(common::arena_alloc(&p->permanent_region, n + 16));
    const lex::File *mf = nullptr;
    jmp_buf jb;

    memcpy(name, main.path, n);
    memset(name + n, 0, 16);
    if (main.text) {
        auto *f = static_cast<lex::File *>(
            common::arena_alloc(&p->permanent_region, sizeof(lex::File)));

        memset(f, 0, sizeof(*f));
        pp::text_file_lex(p, f, name, main.text, main.text_length);
        mf = pp::main_file_convert(o, f);
    } else {
        mf = pp::path_try(o, name, n);
    }
    if (!mf)
        return false;
    /* the placeholder goes; the file takes its place, included by nothing */
    p->context_depth = 0;
    p->file_context_count = 0;
    jmp_buf *outer = p->fatal_jump; /* the driver's */

    p->fatal_jump = &jb;
    if (setjmp(jb)) {
        p->fatal_jump = outer;
        return false;
    }
    pp::file_enter(p, mf, name, -1);
    p->main_file_index = p->contexts[0].file_index;
    p->base_file_name = p->files[p->main_file_index].name;
    p->base_file_name_length = p->files[p->main_file_index].name_length;
    if (main.definitions_length) {
        auto *f = static_cast<lex::File *>(
            common::arena_alloc(&p->permanent_region, sizeof(lex::File)));

        memset(f, 0, sizeof(*f));
        pp::text_file_lex(p, f, "<command line>", main.definitions,
                          main.definitions_length);
        pp::file_enter(p, f, "<command line>", -1);
    }
    p->fatal_jump = outer;
    return true;
}

int error_count(const pp::Context *p)
{
    return p->error_count;
}

void fatal_jump_set(pp::Context *p, jmp_buf *jb)
{
    p->fatal_jump = jb;
}

/* the distinct file names in entry order (a hash set: TUs enter ~1000 files) */
size_t file_names(const pp::Context *p, const char **lex_token_kind_names,
                  size_t max, int nosys)
{
    uint32_t cap = 64, stk[1024], *tab;
    size_t n = 0;

    while (cap < 2 * p->file_count)
        cap *= 2;
    tab =
        static_cast<uint32_t *>(cap <= 1024 ? stk : malloc(cap * sizeof(*tab)));
    if (!tab)
        common::out_of_memory();
    memset(tab, 0, cap * sizeof(*tab));
    for (uint32_t i = 0; i < p->file_count; i++) {
        const char *s = p->files[i].spelled_path;
        uint64_t h = 14695981039346656037ull;
        size_t l = 0;
        uint32_t k;

        /* (no spelled path: diag_source_add's, not a dependency) */
        if (!s || p->files[i].lex_file == &p->builtin_file ||
            (nosys && p->files[i].is_system))
            continue;
        for (; s[l]; l++)
            h = (h ^ static_cast<unsigned char>(s[l])) * 1099511628211ull;
        for (k = static_cast<uint32_t>(h ^ (h >> 32)) & (cap - 1); tab[k];
             k = (k + 1) & (cap - 1))
            if (!strcmp(lex_token_kind_names[tab[k] - 1], s))
                break;
        if (!tab[k] && n < max) {
            lex_token_kind_names[n++] = s;
            tab[k] = static_cast<uint32_t>(n);
        }
    }
    if (tab != stk)
        free(tab);
    return n;
}

void pp_close(pp::Context *p)
{
    /* (not the thread's last opened, under a shared prefix) */
    pp::translation_unit_regions = p->regions;
    pp::diag_vcc_flush(
        p); /* a record still waiting for its notes (no summary ran) */
    /* back to the thread: the stacks and tmp (reused all along the TU) as they are */
    port::job_region_release(&pp::translation_unit_regions[1],
                             VJOB_REGION_SCRATCH);
    vregion_unpoison(&p->permanent_region); /* (ASan: what it poisoned) */
    vregion_unpoison(&p->temporary_region);
    port::job_region_release(&pp::translation_unit_regions[2],
                             p->permanent_region.used + 64);
    port::job_region_release(&pp::translation_unit_regions[3],
                             VJOB_REGION_SCRATCH);
    port::job_region_release(&pp::translation_unit_regions[4],
                             VJOB_REGION_SCRATCH);
    port::job_region_release(&pp::translation_unit_regions[5],
                             (static_cast<size_t>(p->file_count) + 1) *
                                 sizeof(pp::FileEntry));
    port::job_region_release(&pp::translation_unit_regions[6],
                             (static_cast<size_t>(p->line_mark_count) + 1) *
                                 sizeof(*p->line_marks));
    if (p->output) {
        if (pp::output_spare_capacity < p->output_capacity) {
            if (pp::output_spare)
                port::memory_unmap(pp::output_spare, pp::output_spare_capacity);
            pp::output_spare = p->output,
            pp::output_spare_capacity = p->output_capacity;
        } else {
            port::memory_unmap(p->output, p->output_capacity);
        }
    }
    if (p->recording.tokens) {
        if (!pp::recording_spare_tokens) {
            pp::recording_spare_tokens = p->recording.tokens,
            pp::recording_spare_spellings = p->recording.spellings;
        } else {
            port::memory_unmap(p->recording.tokens,
                               PP_HEADER_CACHE_TOKEN_MAX * sizeof(pp::Ptok));
            port::memory_unmap(p->recording.spellings,
                               PP_HEADER_CACHE_SPELLING_BYTES_MAX);
        }
    }
    if (p->recording.touches && !pp::recording_spare_buffers.t) {
        pp::recording_spare_buffers.t = p->recording.touches,
        pp::recording_spare_buffers.ord = p->recording.once_marks,
        pp::recording_spare_buffers.ctr = p->recording.counter_positions;
        pp::recording_spare_buffers.crd = p->recording.counter_reads,
        pp::recording_spare_buffers.seg = p->recording.segments,
        pp::recording_spare_buffers.cp = p->recording.counter_provenance;
        pp::recording_spare_buffers.kid = p->recording.children,
        pp::recording_spare_buffers.kex = p->recording.child_exclusions,
        pp::recording_spare_buffers.lk = p->recording.lookups;
    } else if (p->recording.touches) {
        port::memory_unmap(p->recording.touches,
                           PP_HEADER_CACHE_TOUCH_MAX *
                               sizeof(pp::HeaderCacheTouchRecord));
        port::memory_unmap(p->recording.once_marks,
                           PP_HEADER_CACHE_ONCE_MARK_MAX *
                               sizeof(pp::HeaderCacheOnceMark));
        port::memory_unmap(p->recording.counter_positions,
                           PP_HEADER_CACHE_COUNTER_PROVENANCE_MAX *
                               sizeof(pp::HeaderCacheCounterPosition));
        port::memory_unmap(p->recording.counter_reads,
                           PP_HEADER_CACHE_COUNTER_READ_MAX *
                               sizeof(pp::HeaderCacheCounterRead));
        port::memory_unmap(p->recording.segments,
                           PP_HEADER_CACHE_SEGMENT_MAX *
                               sizeof(pp::HeaderCacheRecordedSegment));
        port::memory_unmap(p->recording.counter_provenance,
                           (PP_HEADER_CACHE_COUNTER_PROVENANCE_MAX + 1) *
                               sizeof(pp::HeaderCacheCounterProvenance));
        port::memory_unmap(p->recording.lookups,
                           PP_HEADER_CACHE_LOOKUP_MAX *
                               sizeof(pp::HeaderCacheLookup));
    }
    port::job_region_release(&pp::translation_unit_regions[0],
                             sizeof(pp::Context));
    port::job_region_pool_give(&pp::translation_unit_pool,
                               pp::translation_unit_regions);
    pp::translation_unit_regions = nullptr;
}

/* ---- a prefix shared by units on several threads ---------------------- */

/* room for one more of an arena's array */
template <class T>
static T *prefix_append(pp::Context *p, T **items, uint32_t *count,
                        uint32_t *capacity)
{
    if (*count == *capacity) {
        uint32_t grown = *capacity * 2 + 256;
        auto *to = static_cast<T *>(
            common::arena_alloc(&p->permanent_region, grown * sizeof(T)));

        if (*count)
            memcpy(static_cast<void *>(to), *items, *count * sizeof(T));
        *items = to;
        *capacity = grown;
    }
    return &(*items)[(*count)++];
}

/* one file however it was named (#include paths differ between the prefix
   and a unit) */
static bool prefix_same_file(const lex::File *a, const lex::File *b)
{
    return a == b || (a->ino && a->dev == b->dev && a->ino == b->ino);
}

/* f's index + 1 among the prefix's files, 0: not one */
static uint32_t prefix_file_find(pp::PrefixState *s, const lex::File *f)
{
    if (s->last_file < s->file_count && s->files[s->last_file].file == f)
        return s->last_file + 1;
    for (uint32_t i = 0; i < s->file_count; i++)
        if (pp::prefix_same_file(s->files[i].file, f)) {
            s->last_file = i;
            return i + 1;
        }
    return 0;
}

static void prefix_link(pp::Context *p, uint32_t *head, uint32_t item)
{
    pp::PrefixState *s = p->prefix;

    *pp::prefix_append(p, &s->links, &s->link_count,
                       &s->link_capacity) = {.item = item, .next = *head};
    *head = s->link_count;
}

static void prefix_hidden_set(pp::PrefixState *s, uint32_t id, bool hidden)
{
    if (id >= s->hidden_ids)
        return;
    uint64_t bit = 1ull << (id & 63);

    if (hidden)
        s->hidden_macros[id >> 6] |= bit;
    else
        s->hidden_macros[id >> 6] &= ~bit;
}

/* the file entries, and macros, of prefix file i */
static void prefix_file_mark(pp::Context *p, uint32_t i, bool hidden)
{
    pp::PrefixState *s = p->prefix;
    pp::PrefixFile *file = &s->files[i];

    file->hidden = hidden;
    for (uint32_t k = file->macros; k; k = s->links[k - 1].next)
        pp::prefix_hidden_set(s, s->links[k - 1].item, hidden);
}

/* a file the unit includes is shown, with all it includes */
static void prefix_show(pp::Context *p, uint32_t i)
{
    pp::PrefixState *s = p->prefix;
    pp::PrefixFile *file = &s->files[i];

    if (!file->hidden)
        return;
    pp::prefix_file_mark(p, i, false);
    for (uint32_t k = 0; k < p->file_count; k++)
        if (p->files[k].hidden &&
            pp::prefix_same_file(p->files[k].lex_file, file->file))
            p->files[k].hidden = 0;
    if (p->options->deps)
        pp::dependency_add(p, file->path, file->system);
    for (uint32_t k = file->includes; k; k = s->links[k - 1].next)
        pp::prefix_show(p, s->links[k - 1].item);
}

VPRIV void prefix_included(pp::Context *p, const lex::File *from,
                           const lex::File *to, const char *path, uint8_t sys)
{
    pp::PrefixState *s = p->prefix;
    uint32_t found = pp::prefix_file_find(s, to);

    if (s->hiding) {
        if (found)
            pp::prefix_show(p, found - 1);
        return;
    }
    if (!found) {
        *pp::prefix_append(p, &s->files, &s->file_count, &s->file_capacity) = {
            .file = to,
            .path = pp::string_copy(p, path, strlen(path)),
            .includes = 0,
            .macros = 0,
            .system = sys,
            .hidden = 0};
        found = s->file_count;
    }
    if (uint32_t includer = pp::prefix_file_find(s, from))
        pp::prefix_link(p, &s->files[includer - 1].includes, found - 1);
}

VPRIV void prefix_macro_defined(pp::Context *p, uint32_t id)
{
    pp::PrefixState *s = p->prefix;
    const pp::PpContext *c = pp::file_context_current(p);

    if (s->hiding) {
        pp::prefix_hidden_set(s, id, false); /* the unit's own now */
        return;
    }
    if (!c)
        return;
    if (uint32_t file = pp::prefix_file_find(s, c->lex_file))
        pp::prefix_link(p, &s->files[file - 1].macros, id);
}

VPRIV void prefix_macro_used(pp::Context *p, uint32_t id)
{
    pp::PrefixState *s = p->prefix;

    if (id < s->hidden_ids && !s->first_macro &&
        (s->hidden_macros[id >> 6] >> (id & 63) & 1))
        s->first_macro = id;
}

void prefix_track(pp::Context *p)
{
    p->prefix = static_cast<pp::PrefixState *>(
        common::arena_alloc(&p->permanent_region, sizeof(pp::PrefixState)));
    memset(p->prefix, 0, sizeof(*p->prefix));
}

/* a copy of count of the prefix's records, with room for capacity */
template <class T>
static T *prefix_copy(pp::Context *p, const T *from, size_t count,
                      size_t capacity)
{
    if (!from)
        return nullptr;
    auto *to = static_cast<T *>(
        common::arena_alloc(&p->permanent_region, capacity * sizeof(T)));

    if (count)
        memcpy(static_cast<void *>(to), from, count * sizeof(T));
    return to;
}

void prefix_share(pp::Context *p, const pp::Context *from)
{
    /* the macros are immutable, the table's entries are not */
    for (size_t d = 0; d < PP_MACRO_DIRECTORY_SIZE; d++)
        if (from->macro_directory[d])
            p->macro_directory[d] =
                pp::prefix_copy(p, from->macro_directory[d], PP_MACRO_PAGE_SIZE,
                                PP_MACRO_PAGE_SIZE);
    /* the files and their locations; the unit's placeholder goes with
       main_enter */
    memcpy(p->files, from->files, from->file_count * sizeof(*p->files));
    p->file_count = from->file_count;
    p->next_location_base = from->next_location_base;
    p->once_file_count = from->once_file_count;
    p->once_file_capacity = from->once_file_capacity;
    p->once_files = pp::prefix_copy(p, from->once_files, from->once_file_count,
                                    from->once_file_capacity);
    p->pushed_macro_count = from->pushed_macro_count;
    p->pushed_macros =
        pp::prefix_copy(p, from->pushed_macros, from->pushed_macro_count, 4096);
    p->line_mark_count = from->line_mark_count;
    if (from->line_mark_count)
        memcpy(p->line_marks, from->line_marks,
               from->line_mark_count * sizeof(*p->line_marks));
    p->diagnostic_nodes = pp::prefix_copy(p, from->diagnostic_nodes,
                                          from->diagnostic_node_count, 4096);
    p->diagnostic_node_count = from->diagnostic_node_count;
    p->diagnostic_transitions =
        pp::prefix_copy(p, from->diagnostic_transitions,
                        from->diagnostic_transition_count, 4096);
    p->diagnostic_transition_count = from->diagnostic_transition_count;
    p->diagnostic_current = from->diagnostic_current;
    p->diagnostic_enabling_count = from->diagnostic_enabling_count;
    p->diagnostic_stack_depth = from->diagnostic_stack_depth;
    memcpy(p->diagnostic_stack, from->diagnostic_stack,
           sizeof(p->diagnostic_stack));
    p->counter_value = from->counter_value;
    /* as main_enter expects it: the placeholder alone */
    p->context_depth = 1;
    p->file_context_count = 1;
    if (from->prefix) {
        pp::prefix_track(p);
        *p->prefix = *from->prefix;
        p->prefix->files =
            pp::prefix_copy(p, from->prefix->files, from->prefix->file_count,
                            from->prefix->file_capacity);
    }
}

void prefix_hide(pp::Context *p)
{
    pp::PrefixState *s = p->prefix;

    s->hiding = true;
    s->hidden_ids = common::intern_count() + 1;
    size_t words = (s->hidden_ids + 63) / 64;
    s->hidden_macros = static_cast<uint64_t *>(
        common::arena_alloc(&p->permanent_region, words * sizeof(uint64_t)));
    memset(s->hidden_macros, 0, words * sizeof(uint64_t));
    for (uint32_t i = 0; i < s->file_count; i++)
        pp::prefix_file_mark(p, i, true);
    for (uint32_t k = 0; k < p->file_count; k++)
        if (p->files[k].lex_file &&
            pp::prefix_file_find(s, p->files[k].lex_file)) {
            p->files[k].hidden = 1;
            /* no dependency until the unit reaches it (prefix_show) */
            p->files[k].spelled_path = nullptr;
        }
}

bool prefix_hides(const pp::Context *p)
{
    return p->prefix && p->prefix->hiding;
}

bool location_is_hidden(const pp::Context *p, uint32_t loc)
{
    if (!pp::prefix_hides(p))
        return false;
    const pp::FileEntry *e = pp::location_file_entry(p, loc);

    return e && e->hidden;
}

const char *prefix_hidden_macro(pp::Context *p)
{
    if (!p->prefix || !p->prefix->first_macro)
        return "";
    const common::Vident &name = common::intern_ents[p->prefix->first_macro];
    return pp::string_copy(p, name.s, name.len);
}

unsigned counter_value(const pp::Context *p)
{
    return p->counter_value;
}

} // namespace pp
