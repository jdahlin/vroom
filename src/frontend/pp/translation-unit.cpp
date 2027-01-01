/* vcc preprocessor: opening, closing and describing one translation unit (pp_open, pp_close) */
module;

#include "common/digest.h"

#include <string_view>
#include <algorithm>
#include <array>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "common/attributes.h"
#include "port/job-regions.h"
#include "port/sync.h"

module pp;

import :internal;

extern "C++" {

namespace pp
{

/* address space, backed as touched: NORESERVE, or Linux's heuristic overcommit
   refuses the 16 GB shared region on a machine with less RAM + swap */
void *address_space_reserve(size_t n)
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
        m->name = port::intern_cstr(pp::builtin_macro_names[i].n);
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
        common::region_alloc(&p->permanent_region, sizeof(lex::File)));
    auto *mt = static_cast<lex::Token *>(common::region_alloc(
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
    f->dialect_characters = lex::dialect_characters;
    port::job_region_release(&pp::translation_unit_regions[7],
                             VJOB_REGION_SCRATCH);
    return f;
}

/* a buffer of the TU's own, lexed; its bytes immortal (interned identifiers
   point into it) */
void text_file_lex(pp::Context *p, lex::File *f, const char *name,
                   const char *text, size_t n)
{
    char *src = static_cast<char *>(pp::shared_allocate(n + 129));
    auto *tok = static_cast<lex::Token *>(common::region_alloc(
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
    f->dialect_characters = lex::dialect_characters;
    port::job_region_release(&pp::translation_unit_regions[7],
                             VJOB_REGION_SCRATCH);
    *f = *pp::lexing_convert(p->options, f);
}

/* the texts of text_file_share, by their bytes, name and options */
static port::Mutex shared_texts_lock = PORT_MUTEX_INIT;
static common::Owned<common::unordered_map<uint64_t, const lex::File *>>
    shared_texts;

const lex::File *text_file_share(pp::Context *p, const char *name,
                                 const char *text, size_t n)
{
    const pp::Opts *o = p->options;
    const uint64_t key =
        common::hash_combine(common::hash_combine(common::digest_xxh3(text, n),
                                                  pp::lexing_dialect(o)),
                             common::digest_xxh3(name, strlen(name)));
    {
        const port::Lock lock(shared_texts_lock);
        const auto found = shared_texts.find(key);
        if (found != shared_texts.end())
            return found->second;
    }
    /* (outside of the lock: another thread may make the same one, and one of
       the two stays) */
    lex::File lexed{};
    pp::text_file_lex(p, &lexed, name, text, n);
    const size_t size = (size_t{lexed.ntok} + 1) * sizeof(lex::Token);
    auto *tokens = static_cast<lex::Token *>(pp::shared_allocate(size));
    memcpy(tokens, lexed.tok, size);
    lexed.tok = tokens;
    auto *made =
        static_cast<lex::File *>(pp::shared_allocate(sizeof(lex::File)));
    *made = lexed;
    const port::Lock lock(shared_texts_lock);
    return shared_texts.try_emplace(key, made).first->second;
}

pp::Context *pp_open(const pp::Opts *o)
{
    auto *p = static_cast<pp::Context *>(port::job_region_acquire(
        &(pp::translation_unit_regions =
              port::job_region_pool_take(&pp::translation_unit_pool))[0],
        sizeof(pp::Context), "pp"));
    const lex::File *mf = nullptr;
    size_t n = strlen(o->predef);

    port::intern_init();
    p->prefix = nullptr;
    p->regions = pp::translation_unit_regions;
    p->options = o;
    p->identifier_hooks = (o->cxx >= 20 && o->cxx < 98);
    p->warning_cache_options =
        nullptr; /* (the region may be a previous TU's) */
    p->contexts = static_cast<pp::PpContext *>(port::job_region_acquire(
        &pp::translation_unit_regions[1],
        PP_CONTEXT_MAX * sizeof(pp::PpContext), "pp.cx"));
    common::region_init(
        &p->permanent_region,
        port::job_region_acquire(&pp::translation_unit_regions[2], 1ull << 30,
                                 "pp.perm"),
        1ull << 30, "preprocessor arena full");
    common::region_init(
        &p->temporary_region,
        port::job_region_acquire(&pp::translation_unit_regions[3], 1ull << 34,
                                 "pp.tmp"),
        1ull << 34, "preprocessor arena full");
    p->search_path_signatures = static_cast<uint32_t *>(common::region_alloc(
        &p->permanent_region,
        (static_cast<size_t>(o->ndirs) + 1) * sizeof(uint32_t)));
    // TODO: #2157 a single compile pays for the cache and gains nothing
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
    diag::engine_open(&p->diagnostics, o, &pp::diagnostic_source_map, p,
                      &p->permanent_region);
    common::RegionAllocator permanent = {&p->permanent_region};
    p->unused_macros = decltype(p->unused_macros)(permanent);
    p->macro_definition_sites = decltype(p->macro_definition_sites)(permanent);
    p->once_files = decltype(p->once_files)(permanent);
    p->verify_skipped = decltype(p->verify_skipped)(permanent);
    p->once_files.reserve(256);
    p->pushed_macros =
        static_cast<decltype(p->pushed_macros)>(common::region_alloc(
            &p->permanent_region, 4096 * sizeof(*p->pushed_macros)));
    p->line_marks = static_cast<pp::LineMark *>(port::job_region_acquire(
        &pp::translation_unit_regions[6],
        LINE_MARKS_MAX * sizeof(*p->line_marks), "pp.lm"));
    {
        static port::Once once = PORT_ONCE_INIT;

        port::once(&once, pp::builtin_macros_init);
        for (size_t i = 0; i < std::size(pp::builtin_macro_names); i++) {
            int selected = 0;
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
        mf = pp::file_convert(o, pp::stdin_file_lex(p, o));
    } else {
        /* the caller's string is unpadded; lex_file_get hashes by words (ASan) */
        size_t ml = strlen(o->main);
        char *mp = static_cast<char *>(
            common::region_alloc(&p->permanent_region, ml + 16));

        memcpy(mp, o->main, ml);
        memset(mp + ml, 0, 16);
        mf = pp::path_try(o, mp, ml);
    }
    if (!mf) {
        std::array<char, 4200> m;
        std::array<char, 4200> fp;
        port::FileStat st{};
        bool big = false;

        /* the lexer takes files below 2 GB (32-bit offsets): say so rather than "cannot read" */
        const char *selected_2 = nullptr;
        if (!port::path_is_absolute(o->main) && o->cwd) {
            selected_2 = o->cwd;
        } else {
            selected_2 = "";
        }
        const char *selected_3 = nullptr;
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

        int __fd = 0;
        if (o->errfd) {
            __fd = o->errfd;
        } else {
            __fd = 2;
        }
        size_t selected_4 = 0;
        if (l < static_cast<int>(sizeof(m))) {
            selected_4 = static_cast<size_t>(l);
        } else {
            selected_4 = static_cast<size_t>(static_cast<int>(sizeof(m)) - 1);
        }
        (void)!port::file_write_bytes(__fd, m.data(), selected_4);
        pp::pp_close(p);
        return nullptr;
    }
    {
        /* a fatal error here (unbalanced conditionals) ends the TU, not the process */
        jmp_buf jb;

        p->diagnostics.fatal_jump = &jb;
        if (setjmp(jb)) {
            if (o->failed_unit_kept) {
                p->diagnostics.fatal_jump = nullptr;
                p->open_failed = true;
                return p;
            }
            pp::diagnostics_finish(p); /* ("1 error generated.", as clang) */
            pp::pp_close(p);
            return nullptr;
        }
        pp::file_enter(p, mf, o->main, -1);
        p->diagnostics.fatal_jump = nullptr;
    }
    p->base_file_name = p->files[0].name;
    p->base_file_name_length = p->files[0].name_length;

    /* "<built-in>": the predefines, -D/-U and -include, on top of the main file */
    p->builtin_file = pp::text_file_share(p, "<built-in>", o->predef, n);
    pp::file_enter(p, p->builtin_file, "<built-in>", -1);
    return p;
}
/* the #include search path changes (a unit after a prefix) */
static void search_path_set(pp::Context *p, const pp::Opts *from)
{
    /* the unit's options with from's search path and warnings: from may be a
       command line only partly resolved (cxx_delta) */
    auto *o = static_cast<pp::Opts *>(
        common::region_alloc(&p->permanent_region, sizeof(pp::Opts)));

    *o = *p->options;
    o->dirs = from->dirs, o->ndirs = from->ndirs, o->nquote = from->nquote;
    o->nsys1 = from->nsys1, o->xc0 = from->xc0, o->xc1 = from->xc1;
    o->edirs = from->edirs, o->nedirs = from->nedirs;
    o->fwdirs = from->fwdirs, o->nfwdirs = from->nfwdirs;
    o->warnings = from->warnings, o->warnings_off = from->warnings_off;
    o->cwd = from->cwd;
    pp::options_restore(p, o);
    p->search_path_signatures = static_cast<uint32_t *>(common::region_alloc(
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
    p->diagnostics.options = o;
    p->warning_cache_options = nullptr;
}

void warning_cache_fill(pp::Context *p)
{
    const diag::Engine *d = &p->diagnostics;

    p->warning_cache_options = p->options;
    p->warning_cache[pp::PpWarningC2y] =
        diag::warning_is_on(d, diag::extension_of("c2y-extensions")) != 0;
    p->warning_cache[pp::PpWarningVariadicMacro] =
        diag::warning_is_on(d, diag::extension_of("variadic-macros")) != 0;
    p->warning_cache[pp::PpWarningKeywordMacro] =
        diag::warning_is_on(d, diag::extension_of("keyword-macro")) != 0;
    p->warning_cache[pp::PpWarningUndef] =
        diag::warning_is_on(d, diag::quiet_warning_of("undef")) != 0;
    p->warning_cache[pp::PpWarningUnusedMacros] =
        diag::warning_is_on(d, diag::quiet_warning_of("unused-macros")) != 0;
    p->warning_cache[pp::PpWarningInvalidUtf8] =
        diag::warning_is_on(d, diag::extension_of("invalid-utf8")) != 0;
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
        static_cast<char *>(common::region_alloc(&p->permanent_region, n + 16));
    const lex::File *mf = nullptr;
    jmp_buf jb;

    memcpy(name, main.path, n);
    memset(name + n, 0, 16);
    if (main.text) {
        auto *f = static_cast<lex::File *>(
            common::region_alloc(&p->permanent_region, sizeof(lex::File)));

        memset(f, 0, sizeof(*f));
        pp::text_file_lex(p, f, name, main.text, main.text_length);
        mf = pp::file_convert(o, f);
    } else {
        mf = pp::path_try(o, name, n);
    }
    if (!mf)
        return false;
    /* the placeholder goes; the file takes its place, included by nothing */
    p->context_depth = 0;
    p->file_context_count = 0;
    jmp_buf *outer = p->diagnostics.fatal_jump; /* the driver's */

    p->diagnostics.fatal_jump = &jb;
    if (setjmp(jb)) {
        p->diagnostics.fatal_jump = outer;
        return false;
    }
    pp::file_enter(p, mf, name, -1);
    p->main_file_index = p->contexts[0].file_index;
    p->base_file_name = p->files[p->main_file_index].name;
    p->base_file_name_length = p->files[p->main_file_index].name_length;
    if (main.definitions_length) {
        const lex::File *f = pp::text_file_share(
            p, "<command line>", main.definitions, main.definitions_length);
        pp::file_enter(p, f, "<command line>", -1);
        p->later_definitions = f;
    }
    p->diagnostics.fatal_jump = outer;
    return true;
}

diag::Engine *diagnostics(pp::Context *p)
{
    return &p->diagnostics;
}

const diag::Engine *diagnostics(const pp::Context *p)
{
    return &p->diagnostics;
}

int error_count(const pp::Context *p)
{
    return p->diagnostics.error_count;
}

void fatal_jump_set(pp::Context *p, jmp_buf *jb)
{
    p->diagnostics.fatal_jump = jb;
}

/* the distinct file names in entry order (a hash set: TUs enter ~1000 files),
   module files after the others: a compile that shares the analysis of what it
   imports read them first */
void file_names(const pp::Context *p, common::vector<const char *> *names,
                int nosys)
{
    common::Owned<common::unordered_set<common::StringKey>> met;

    for (uint32_t at = 0; at < 2 * p->file_count; at++) {
        const uint32_t i = at % p->file_count;
        if (p->files[i].module_file != (at >= p->file_count))
            continue;
        const char *s = p->files[i].spelled_path;

        /* (no spelled path: source_add's, not a dependency) */
        if (!s || p->files[i].lex_file == p->builtin_file ||
            (p->later_definitions &&
             p->files[i].lex_file == p->later_definitions) ||
            (nosys && p->files[i].is_system))
            continue;
        if (met.insert(common::string_key(s, static_cast<uint32_t>(strlen(s))))
                .second)
            names->push_back(s);
    }
}

void pp_close(pp::Context *p)
{
    /* (not the thread's last opened, under a shared prefix) */
    pp::translation_unit_regions = p->regions;
    diag::pending_text_flush(
        &p->diagnostics); /* a record still waiting for its notes (no summary ran) */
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

/* one file however it was named (#include paths differ between the prefix
   and a unit) */
static bool prefix_same_file(const lex::File *a, const lex::File *b)
{
    return a == b || (a->ino && a->dev == b->dev && a->ino == b->ino);
}

/* f's index + 1 among the prefix's files, 0: not one */
static uint32_t prefix_file_find(pp::PrefixState *s, const lex::File *f)
{
    if (s->last_file < s->files.size() && s->files[s->last_file].file == f)
        return s->last_file + 1;
    for (uint32_t i = 0; i < s->files.size(); i++)
        if (pp::prefix_same_file(s->files[i].file, f)) {
            s->last_file = i;
            return i + 1;
        }
    return 0;
}

inline constexpr uint32_t prefix_no_record = UINT32_MAX;

static void prefix_link(pp::Context *p, uint32_t *head, uint32_t item,
                        const char *path = nullptr)
{
    pp::PrefixState *s = p->prefix;

    s->links.push_back({.item = item,
                        .next = *head,
                        .path = path,
                        .entered = 0,
                        .at = 0,
                        .within = s->included_within});
    *head = s->links.size();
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

/* record i and its file's include guard, hidden or shown.  The guard stays
   defined while hidden, which keeps the unit from reading the file again;
   a use of it by the unit is noted (prefix_hidden_macro) */
static void prefix_file_mark(pp::Context *p, uint32_t i, bool hidden)
{
    pp::PrefixState *s = p->prefix;
    pp::PrefixFile *file = &s->files[i];

    file->hidden = hidden;
    for (uint32_t k = file->macros; k; k = s->effects[k - 1].next)
        if (s->guards[s->effects[k - 1].id])
            pp::prefix_hidden_set(s, s->effects[k - 1].id, hidden);
}

static void prefix_path_name(pp::PrefixState *s, pp::PrefixFile *file)
{
    file->names_path = 1;
    if (file->other_path)
        s->path_misread = file->path;
}

void prefix_path_read(const pp::Context *p, uint32_t loc)
{
    const pp::FileEntry *e = pp::location_file_entry(p, loc);

    if (p->prefix && e && e->prefix_file)
        pp::prefix_path_name(p->prefix, &p->prefix->files[e->prefix_file - 1]);
}

const char *prefix_path_misread(const pp::Context *p)
{
    return p->prefix->path_misread;
}

void prefix_diagnostics_read(const pp::Context *p, uint32_t loc)
{
    const pp::FileEntry *e = pp::location_file_entry(p, loc);

    if (!p->prefix || !e || !e->prefix_file)
        return;
    pp::PrefixFile &file = p->prefix->files[e->prefix_file - 1];
    file.reads_diagnostics = 1;
    /* (shown already, and compared without) */
    if (file.order && file.shown_within.diagnostics != file.within.diagnostics)
        p->prefix->path_misread = file.path;
}

static size_t prefix_directory_length(const char *path)
{
    const char *last = port::path_last_separator(path);

    if (!last)
        return 0;
    return static_cast<size_t>(last - path) + 1;
}

/* the directory of a path, as what is beside the file is spelled */
static std::string_view prefix_directory(const char *path)
{
    size_t length = pp::prefix_directory_length(path);

    if (!length)
        return "./";
    return {path, length};
}

/* the unit includes the file by `path`, and what the record is goes by its
   own: the file's text names it, or the last component is another
   (__FILE_NAME__), or what is beside the one is not beside the other (a
   symbolic link) */
static bool prefix_path_matters(pp::PrefixFile &file, const char *path)
{
    if (!strcmp(path, file.path))
        return false;
    file.other_path = 1;
    if (file.names_path ||
        strcmp(path + pp::prefix_directory_length(path),
               file.path + pp::prefix_directory_length(file.path)) != 0)
        return true;
    std::array<port::FileStat, 2> directories;
    for (size_t i = 0; i < directories.size(); i++) {
        std::string_view of = pp::prefix_directory(path);
        if (i)
            of = pp::prefix_directory(file.path);
        std::array<char, 4096> name;
        if (of.size() >= name.size())
            return true;
        memcpy(name.data(), of.data(), of.size());
        name[of.size()] = 0;
        if (port::path_stat(name.data(), &directories[i]) != 0)
            return true;
    }
    return directories[0].st_dev != directories[1].st_dev ||
           directories[0].st_ino != directories[1].st_ino;
}

/* what is in effect in the unit where a file, read with `from` around it and
   `unit` in the unit, had `there`: as it had it, but for what is another in
   the unit.  One that the file changed too is told apart from any record's */
static uint64_t prefix_effect_shown(uint64_t there, uint64_t from,
                                    uint64_t unit)
{
    if (unit == from)
        return there;
    if (there == from)
        return unit;
    return common::hash_combine(there, unit);
}

static pp::PrefixWithin prefix_within_shown(const pp::PrefixFile &from,
                                            pp::PrefixWithin there)
{
    const pp::PrefixWithin &unit = from.shown_within;

    /* (in a linkage-specification of `from` it is that one's) */
    if (there.linkages == from.within.linkages)
        there.c_linkage = unit.c_linkage;
    there.linkages = there.linkages - from.within.linkages + unit.linkages;
    if (there.visibility == from.within.visibility)
        there.is_shown = unit.is_shown;
    there.in_effect = pp::prefix_effect_shown(
        there.in_effect, from.within.in_effect, unit.in_effect);
    there.visibility = pp::prefix_effect_shown(
        there.visibility, from.within.visibility, unit.visibility);
    there.diagnostics = pp::prefix_effect_shown(
        there.diagnostics, from.within.diagnostics, unit.diagnostics);
    return there;
}

/* the path of what record `from` included, as a unit that has that file by
   the path it is shown by spells it: another when it was found beside it */
static const char *prefix_link_path(pp::Context *p, const pp::PrefixFile &from,
                                    const pp::PrefixLink &link)
{
    std::string_view beside = pp::prefix_directory(from.path);
    std::string_view shown = pp::prefix_directory(from.shown_path);

    if (link.item == pp::prefix_no_record ||
        link.within.search_directory != -1 || beside == shown ||
        strncmp(link.path, beside.data(), beside.size()) != 0)
        return link.path;
    const char *name = link.path + beside.size();
    size_t length = strlen(name);
    char *path = static_cast<char *>(
        common::region_alloc(&p->permanent_region, shown.size() + length + 16));
    memcpy(path, shown.data(), shown.size());
    memcpy(path + shown.size(), name, length);
    memset(path + shown.size() + length, 0, 16);
    return path;
}

/* within: prefix_within where the unit includes the file */
static void prefix_show(pp::Context *p, uint32_t i, const char *path,
                        const pp::PrefixWithin &within, bool skipped = true);

/* what is in effect here for a file included, a system header (sys) or not:
   what the front end has, and the #pragma diagnostic, each state that a pop
   in the file could go back to */
static pp::PrefixWithin prefix_within(const pp::Context *p, uint8_t sys,
                                      int32_t sdir)
{
    const pp::PrefixState *s = p->prefix;
    const diag::Engine &d = p->diagnostics;
    pp::PrefixWithin within = s->around.within(s->around.context);
    uint64_t hash = 0;

    for (uint32_t i = 0; i <= d.pragma_stack_depth; i++) {
        uint32_t state = d.pragma_state;
        if (i < d.pragma_stack_depth)
            state = d.pragma_stack[i];
        hash = common::hash_combine(hash, uint64_t{i} + 1);
        for (; state; state = d.pragma_nodes[state].prev) {
            const diag::PragmaNode &node = d.pragma_nodes[state];
            hash = common::hash_combine(hash,
                                        static_cast<uint64_t>(node.severity));
            hash = common::hash_combine(
                hash, common::hash_fnv1a(node.group.name.data(),
                                         node.group.name.size()));
        }
    }
    within.diagnostics = hash;
    within.in_effect = common::hash_combine(within.in_effect, sys != 0);
    within.search_directory = sdir;
    return within;
}

/* record `file` was read with something else around it than `within`, that
   what it has goes by */
static bool prefix_within_differs(const pp::Context *p,
                                  const pp::PrefixFile &file,
                                  const pp::PrefixWithin &within)
{
    if ((file.asks_next &&
         within.search_directory != file.within.search_directory) ||
        (file.pops && p->pushed_macro_count))
        return true;
    /* (a system header's own diagnostics are hidden) */
    if ((!file.within_system || file.reads_diagnostics) &&
        within.diagnostics != file.within.diagnostics)
        return true;
    return !file.only_macros && (within.in_effect != file.within.in_effect ||
                                 (file.declares.linkage &&
                                  within.c_linkage != file.within.c_linkage) ||
                                 (file.declares.visibility &&
                                  within.visibility != file.within.visibility &&
                                  (file.declares.templates ||
                                   !within.is_shown || !file.within.is_shown)));
}

/* A unit that reads a file of the -include files where it includes it does
   what the files of the -include did at a record of that file, when each
   macro the record read is to the unit what it was to the record.  So the
   macros are the unit's own from the boundary on: as they were before the
   first record (prefix_hide), then what each record shown defined and
   undefined, in its order, between the files it included
   (prefix_effects_apply); and each read of a record shown is held against
   them where it was made (prefix_reads_hold). */

/* macro id as the unit has it now, null: not defined */
static const pp::Macro *prefix_macro_now(const pp::Context *p, uint32_t id)
{
    const pp::PrefixState *s = p->prefix;

    if (s->guards[id] && (s->hidden_macros[id >> 6] >> (id & 63) & 1))
        return nullptr;
    pp::MacroEntry e = pp::macro_table_get(p, id);
    if (!e)
        return nullptr;
    return e.macro();
}

/* the record found the macro not defined, and defined it as it is `now` with
   a mark to undefine both again: a unit that has it keeps it, and nothing of
   the record is another, when no other file met either in between (clang's
   <stdint.h> and __STDC_LIMIT_MACROS) */
static bool prefix_read_is_undone(const pp::PrefixState *s,
                                  const pp::PrefixMacroRead &read,
                                  const pp::Macro *now)
{
    bool same = false;
    bool undefined = false;
    bool unmarked = false;

    /* (the list has the last first) */
    for (uint32_t k = s->files[read.reader].macros; k;
         k = s->effects[k - 1].next) {
        const pp::PrefixMacroEffect &effect = s->effects[k - 1];

        if (effect.id == read.id && effect.macro) {
            if (same || now->builtin || effect.macro->builtin ||
                effect.step != read.step ||
                !pp::macro_is_same(now, effect.macro))
                return false;
            same = true;
        }
        undefined =
            undefined || (effect.id == read.id && !effect.macro && !same);
        unmarked = unmarked || (effect.id == read.mark && !effect.macro);
    }
    if (!same || !undefined || !unmarked)
        return false;
    for (const pp::PrefixMacroRead &other : s->reads)
        if ((other.id == read.id || other.id == read.mark) &&
            other.definer == read.reader + 1)
            return false;
    return true;
}

/* what the group of the read defined in the record, the unit, which skips the
   group, has the same by now */
static bool prefix_group_is_done(const pp::Context *p,
                                 const pp::PrefixMacroRead &read)
{
    const pp::PrefixState *s = p->prefix;

    for (uint32_t k = s->files[read.reader].macros; k;
         k = s->effects[k - 1].next) {
        const pp::PrefixMacroEffect &effect = s->effects[k - 1];
        bool in_group = false;

        if (effect.step != read.step)
            continue;
        for (uint32_t i = read.group - 1; s->group_names[i]; i++)
            in_group = in_group || s->group_names[i] == effect.id;
        if (!in_group)
            continue;
        const pp::Macro *now = pp::prefix_macro_now(p, effect.id);
        if (!now || !effect.macro || now->builtin || effect.macro->builtin ||
            !pp::macro_is_same(now, effect.macro))
            return false;
    }
    return true;
}

static bool prefix_read_same(const pp::Context *p,
                             const pp::PrefixMacroRead &read)
{
    const pp::PrefixState *s = p->prefix;
    const pp::Macro *now = pp::prefix_macro_now(p, read.id);

    /* its group ran in the record: so it does in the unit when the macro is
       not defined; when it is, by a file whose same group ran */
    if (read.declares_once) {
        if (!now)
            return true;
        if (s->unit_macros[read.id >> 6] >> (read.id & 63) & 1)
            return false;
        for (const pp::PrefixDeclaredOnce &once : s->declared_once)
            if (once.id == read.id)
                return !once.otherwise && !now->builtin && once.macro &&
                       pp::macro_is_same(now, once.macro);
        return false;
    }
    /* not defined then, defined now, and all the condition decided was
       whether the record defined it: the same if it defined it as it is
       now (the lines run again define it the same, or are skipped) */
    if (now && !read.macro && read.defines_only) {
        bool defined = false;
        for (uint32_t k = s->files[read.reader].macros; k;
             k = s->effects[k - 1].next) {
            const pp::PrefixMacroEffect &effect = s->effects[k - 1];

            if (effect.id != read.id || effect.step != read.step)
                continue;
            if (!effect.macro || now->builtin || effect.macro->builtin ||
                !pp::macro_is_same(now, effect.macro))
                return false;
            defined = true;
        }
        return defined;
    }
    if (now && !read.macro && read.group)
        return pp::prefix_group_is_done(p, read);
    if (now && !read.macro && read.mark)
        return pp::prefix_read_is_undone(s, read, now);
    /* (what they expand to is where the prefix was read) */
    if (read.macro && (read.macro->builtin == pp::PpBuiltinIncludeLevel ||
                       read.macro->builtin == pp::PpBuiltinBaseFile))
        return false;
    if (!now || !read.macro || now == read.macro)
        return now == read.macro;
    return !now->builtin && !read.macro->builtin &&
           pp::macro_is_same(now, read.macro);
}

static bool prefix_read_before(const pp::PrefixMacroRead &a,
                               const pp::PrefixMacroRead &b)
{
    if (a.reader != b.reader)
        return a.reader < b.reader;
    return a.step < b.step;
}

/* the order of `reads` from prefix_hide on: equal ones are beside each
   other (but for those of two macros of one name and definer) */
static bool prefix_read_sorts(const pp::PrefixMacroRead &a,
                              const pp::PrefixMacroRead &b)
{
    if (a.reader != b.reader || a.step != b.step)
        return pp::prefix_read_before(a, b);
    if (a.id != b.id)
        return a.id < b.id;
    if (a.definer != b.definer)
        return a.definer < b.definer;
    return a.defines_only + 2 * a.declares_once <
           b.defines_only + 2 * b.declares_once;
}

static bool prefix_name_before(uint64_t a, uint64_t b)
{
    return a < b;
}

/* `reads` as they are looked at from now on: sorted, each once, and
   the names that no record defines in plain_names */
static void prefix_reads_sort(pp::PrefixState *s)
{
    common::vector<uint64_t> plain; /* reader, name */
    uint32_t kept = 0;
    for (const pp::PrefixMacroRead read : s->reads) {
        if (!read.macro && !read.group && !read.mark &&
            (read.id >= s->touched.size() || !s->touched[read.id]))
            plain.push_back(uint64_t{read.reader} << 32 | read.id);
        else
            s->reads[kept++] = read;
    }
    s->reads.resize(kept);
    std::sort(s->reads.begin(), s->reads.end(), pp::prefix_read_sorts);
    s->reads.resize(static_cast<uint32_t>(
        std::unique(s->reads.begin(), s->reads.end()) - s->reads.begin()));
    s->read_start.resize(s->files.size() + 1, 0);
    for (const pp::PrefixMacroRead &read : s->reads)
        s->read_start[read.reader + 1]++;

    std::sort(plain.begin(), plain.end(), pp::prefix_name_before);
    s->plain_start.resize(s->files.size() + 1, 0);
    uint64_t last = UINT64_MAX;
    for (uint64_t name : plain) {
        if (name == last)
            continue;
        last = name;
        s->plain_names.push_back(static_cast<uint32_t>(name));
        s->plain_start[(name >> 32) + 1]++;
    }
    for (uint32_t i = 0; i < s->files.size(); i++) {
        s->read_start[i + 1] += s->read_start[i];
        s->plain_start[i + 1] += s->plain_start[i];
    }
}

/* the reads record i made after `step` of its #include lines: the first
   that is not the unit's is noted */
static void prefix_reads_hold(pp::Context *p, uint32_t i, uint32_t step)
{
    pp::PrefixState *s = p->prefix;

    if (s->misread)
        return;
    const pp::PrefixMacroRead *end = s->reads.data() + s->read_start[i + 1];
    const pp::PrefixMacroRead *read = std::lower_bound(
        end - (s->read_start[i + 1] - s->read_start[i]), end,
        pp::PrefixMacroRead{.reader = i, .step = step}, pp::prefix_read_before);
    for (; read < end && read->step == step; read++) {
        if (!pp::prefix_read_same(p, *read)) {
            s->misread = read->id;
            return;
        }
        if (read->mark && pp::prefix_macro_now(p, read->id))
            s->kept.push_back(read->id);
    }
}

static bool prefix_keeps(const pp::PrefixState *s, uint32_t id)
{
    for (uint32_t kept : s->kept)
        if (kept == id)
            return true;
    return false;
}

/* what record i defined and undefined after `step` of its #include lines */
static void prefix_effects_apply(pp::Context *p, uint32_t i, uint32_t step)
{
    pp::PrefixState *s = p->prefix;
    uint32_t serial = ++s->apply_serial;

    /* a #define of what the unit has as another macro: the compile alone warns
       of it ([cpp.replace]/2), whatever becomes of the macro after it */
    for (uint32_t k = s->files[i].macros; k && !s->misread;
         k = s->effects[k - 1].next) {
        const pp::PrefixMacroEffect &effect = s->effects[k - 1];

        if (effect.step != step || !effect.first || !effect.macro ||
            s->guards[effect.id])
            continue;
        const pp::Macro *now = pp::prefix_macro_now(p, effect.id);
        if (now && now != effect.macro &&
            (now->builtin || effect.macro->builtin ||
             !pp::macro_is_same(now, effect.macro)))
            s->misread = effect.id;
    }

    uint32_t &order = s->orders[s->files[i].orders + step];
    ++s->order_count;
    if (!order)
        order = s->order_count;

    for (uint32_t k = s->files[i].macros; k; k = s->effects[k - 1].next) {
        const pp::PrefixMacroEffect &effect = s->effects[k - 1];

        /* (the list has the last first: the first met is what stays) */
        if (effect.step != step || s->applied[effect.id] == serial)
            continue;
        s->applied[effect.id] = serial;
        if (pp::prefix_keeps(s, effect.id))
            continue;
        /* (a guard is in the table throughout: prefix_file_mark) */
        if (s->guards[effect.id]) {
            pp::prefix_hidden_set(s, effect.id, !effect.macro);
            continue;
        }
        if (effect.macro)
            pp::macro_table_set(p, effect.id, effect.macro);
        else
            *pp::macro_table_slot(p, effect.id) = pp::MacroEntry{};
    }
}

/* record `definer` ran while record k was read, or was skipped then: showing k
   may define what it defined */
static bool prefix_record_runs(pp::PrefixState *s, uint32_t k, uint32_t definer)
{
    if (k == definer)
        return true;
    if (s->files[k].visited == s->visit_serial)
        return false;
    s->files[k].visited = s->visit_serial;
    for (uint32_t link = s->files[k].includes; link;
         link = s->links[link - 1].next)
        if (s->links[link - 1].item != pp::prefix_no_record &&
            pp::prefix_record_runs(s, s->links[link - 1].item, definer))
            return true;
    return false;
}

/* record k can be what the unit does here: what it read before its first
   #include line is the unit's now, and so is what it read later, or may be
   once the files it includes are shown.  It may not when the macro is
   defined now and was not, or was defined by another record of this same
   file, which the unit has not reached (its first inclusion's
   `#define FILE_H`, read at its second), or by one that is none of the files
   k included (its includer's __need_wchar_t) */
static bool prefix_record_fits(const pp::Context *p, uint32_t k,
                               const pp::PrefixWithin &within)
{
    pp::PrefixState *s = p->prefix;

    if (pp::prefix_within_differs(p, s->files[k], within))
        return false;

    for (uint32_t r = s->read_start[k]; r < s->read_start[k + 1]; r++) {
        const pp::PrefixMacroRead &read = s->reads[r];

        if (pp::prefix_read_same(p, read))
            continue;
        if (read.step == 0 || !read.macro)
            return false;
        if (!read.definer)
            continue;
        if (s->files[read.definer - 1].file == s->files[k].file)
            return false;
        s->visit_serial++;
        if (!pp::prefix_record_runs(s, k, read.definer - 1))
            return false;
    }
    return true;
}

/* the record to show where an #include names the file of record i.
   entered: the files of the -include read the file there, at record i,
   which is the one when it fits; when it does not, another record of the
   file that does (the unit reaches the file's second inclusion and not its
   first: here is the unit's first).  Not entered: the file was skipped
   there, its guard known; so it is for a unit that has a record of it
   shown, and another reads it here, as a record that fits.  The choice is
   a guess that costs nothing when wrong: what the record chosen read is
   held against the unit as it is shown (prefix_reads_hold).  Of two that fit,
   one not shown yet is taken: it has the declarations. */
static uint32_t prefix_record_for(const pp::Context *p, uint32_t i,
                                  const pp::PrefixWithin &within, bool entered)
{
    const pp::PrefixState *s = p->prefix;

    const uint32_t first = s->files[i].first;
    if (!entered)
        for (uint32_t k = first; k; k = s->files[k - 1].next)
            if (s->files[k - 1].order)
                return pp::prefix_no_record;
    if (pp::prefix_record_fits(p, i, within))
        return i;
    uint32_t shown = i;
    for (uint32_t k = first; k; k = s->files[k - 1].next) {
        const pp::PrefixFile &other = s->files[k - 1];

        if (k - 1 == i || (!other.hidden && (!other.unguarded || shown != i)) ||
            !pp::prefix_record_fits(p, k - 1, within))
            continue;
        if (other.hidden)
            return k - 1;
        shown = k - 1;
    }
    return shown;
}

/* the files of the list from link k on, which record `reader` included,
   the first included first (the list has the last first); how many */
static uint32_t prefix_show_included(pp::Context *p, uint32_t reader,
                                     uint32_t k)
{
    if (!k)
        return 0;
    const pp::PrefixLink link = p->prefix->links[k - 1];

    if (link.item == pp::prefix_no_record) {
        uint32_t before = pp::prefix_show_included(p, reader, link.next);
        if (p->options->deps)
            pp::dependency_add(p, link.path, link.entered);
        return before;
    }
    uint32_t step = pp::prefix_show_included(p, reader, link.next);
    pp::prefix_reads_hold(p, reader, step);
    pp::prefix_effects_apply(p, reader, step);
    /* (what was in effect there is so in the unit: it was for `reader`, but
       for what is nothing to `reader`) */
    const pp::PrefixFile &from = p->prefix->files[reader];
    const pp::PrefixWithin within = pp::prefix_within_shown(from, link.within);
    uint32_t record = pp::prefix_record_for(p, link.item, within, link.entered);
    const char *path = pp::prefix_link_path(p, from, link);
    if (record != pp::prefix_no_record)
        pp::prefix_show(p, record, path, within);
    else if (p->options->deps)
        pp::dependency_add(p, path, p->prefix->files[link.item].system);
    return step + 1;
}

/* every macro record i read is to the unit what it was to the record */
static bool prefix_reads_same(const pp::Context *p, uint32_t i)
{
    const pp::PrefixState *s = p->prefix;

    for (uint32_t r = s->read_start[i]; r < s->read_start[i + 1]; r++)
        if (!pp::prefix_read_same(p, s->reads[r]))
            return false;
    return true;
}

/* the unit reads the file of record i, which makes no token, as it would
   without the prefix: what the file defines goes by what is defined by now
   (libstdc++'s bits/version.h, read by each header for its own macros) */
static void prefix_read_again(pp::Context *p, uint32_t i)
{
    const pp::PrefixFile file = p->prefix->files[i];
    const int depth = p->context_depth;

    p->prefix->files[i].showing = 1;
    pp::file_enter(p, file.file, file.shown_path,
                   file.shown_within.search_directory);
    if (p->context_depth > depth) {
        pp::Ptok t{};
        const uint32_t included_from =
            p->files[p->contexts[depth].file_index].included_from;
        p->contexts[depth].barrier = 1;
        pp::token_raw_next(p, &t);
        if (t.kind != lex::LexTokenEof)
            p->prefix->path_misread = file.path;
        pp::context_pop_to(p, depth);
        if (p->diagnostics.pragma_transition_count)
            diag::pragma_file_end(&p->diagnostics, included_from);
    }
    p->prefix->files[i].showing = 0;
}

/* what the file did at record i: what it read, included and defined */
static void prefix_record_run(pp::Context *p, uint32_t i)
{
    if (p->prefix->files[i].unguarded && p->prefix->files[i].only_macros &&
        !p->prefix->files[i].asks_next && !pp::prefix_reads_same(p, i)) {
        pp::prefix_read_again(p, i);
        return;
    }
    p->prefix->files[i].showing = 1;
    const uint32_t kept = p->prefix->kept.size();
    uint32_t step =
        pp::prefix_show_included(p, i, p->prefix->files[i].includes);
    pp::prefix_reads_hold(p, i, step);
    pp::prefix_effects_apply(p, i, step);
    p->prefix->files[i].showing = 0;
    p->prefix->kept.resize(kept);
}

/* record i met a name that was no macro and is one of the unit's own now: the
   file was read without the unit's directive.  (One that a record defines is
   compared where it was met, prefix_reads_hold.) */
static bool prefix_text_has_unit_macro(const pp::Context *p, uint32_t i)
{
    const pp::PrefixState *s = p->prefix;

    if (!s->unit_macros_any)
        return false;
    for (uint32_t k = s->plain_start[i]; k < s->plain_start[i + 1]; k++) {
        const uint32_t id = s->plain_names[k];
        if ((s->unit_macros[id >> 6] >> (id & 63) & 1) &&
            pp::prefix_macro_now(p, id))
            return true;
    }
    return false;
}

/* record i of a file the unit includes, spelled `path` there, is shown.
   skipped: the unit does not read the file, which was read at that record,
   and all it included there is shown: in the order, and by the names, a
   unit that read them itself would have entered them */
static void prefix_show(pp::Context *p, uint32_t i, const char *path,
                        const pp::PrefixWithin &within, bool skipped)
{
    pp::PrefixState *s = p->prefix;
    pp::PrefixFile *file = &s->files[i];

    if (!file->hidden) {
        /* (a depfile names a file by each path that reaches it) */
        if (skipped && p->options->deps)
            pp::dependency_add(p, path, file->system);
        /* (one without a guard is read each time: what it defines, and what
           it reads then, it does again) */
        if (skipped && file->unguarded && !file->showing) {
            if (pp::prefix_path_matters(*file, path))
                s->path_misread = file->path;
            file->shown_path = path;
            pp::prefix_record_run(p, i);
        }
        return;
    }
    /* (read where it was skipped, its guard is defined where the record
       defined it: prefix_effects_apply) */
    if (skipped)
        file->hidden = 0;
    else
        pp::prefix_file_mark(p, i, false);
    file->order = ++s->shown_count;
    file->shown_within = within;
    file->shown_path = path;
    if (skipped && p->options->deps)
        pp::dependency_add(p, path, file->system);
    /* (one the unit reads itself is not told: what the unit has of the
       file is what its own reading declares, and a dependence on what the
       record declared is one on a file it has not reached) */
    if (s->shown && skipped)
        file->position = s->shown(s->shown_context, file->path,
                                  pp::prefix_text_has_unit_macro(p, i),
                                  pp::prefix_path_matters(*file, path),
                                  pp::prefix_within_differs(p, *file, within));
    /* (one the unit reads itself reads and defines its macros there) */
    if (skipped)
        pp::prefix_record_run(p, i);
}

/* the unit includes f: not read, its guard or #pragma once known
   (skipped), or read by the unit itself, which then has what each of its
   records has */
void prefix_reached(pp::Context *p, const lex::File *f, const char *path,
                    uint8_t sys, int32_t sdir, bool skipped)
{
    pp::PrefixState *s = p->prefix;

    if (!s->hiding)
        return;
    uint32_t found = pp::prefix_file_find(s, f);
    if (!found)
        return;
    const pp::PrefixWithin within = pp::prefix_within(p, sys, sdir);
    if (skipped) {
        uint32_t record = pp::prefix_record_for(p, found - 1, within, false);
        if (record != pp::prefix_no_record)
            pp::prefix_show(p, record, path, within);
        return;
    }
    for (uint32_t k = s->files[found - 1].first; k; k = s->files[k - 1].next)
        pp::prefix_show(p, k - 1, path, within, false);
}

/* the tokens made since the last #include line or end of a file are record
   `file`'s own (0: none's), up to what there is `now` */
static void prefix_declares(pp::PrefixState *s, uint32_t file,
                            const pp::PrefixWithin &now)
{
    if (file && now.tokens != s->tokens_seen) {
        pp::PrefixFile &of = s->files[file - 1];
        uint32_t own = 0;
        if (s->linkages_seen > of.within.linkages)
            own = s->linkages_seen - of.within.linkages;
        const pp::PrefixDeclares some =
            s->around.declares(s->around.context, s->tokens_seen, own);
        pp::PrefixDeclares &all = of.declares;
        all.linkage = all.linkage || some.linkage;
        all.visibility = all.visibility || some.visibility;
        all.templates = all.templates || some.templates;
    }
    s->tokens_seen = now.tokens;
    s->linkages_seen = now.linkages;
}

/* an #include of `to` in the file of `from` is run */
void prefix_included(pp::Context *p, const pp::PpContext *from,
                     const lex::File *to, const char *path, uint8_t sys,
                     int32_t sdir)
{
    pp::PrefixState *s = p->prefix;

    if (s->hiding)
        return;
    s->included_within = pp::prefix_within(p, sys, sdir);
    pp::prefix_declares(s, p->files[from->file_index].prefix_file,
                        s->included_within);
    s->included_system = sys;
    uint32_t found = pp::prefix_file_find(s, to);
    if (!found) {
        s->files.push_back({.file = to,
                            .path = pp::string_copy(p, path, strlen(path)),
                            .includes = 0,
                            .macros = 0,
                            .system = sys,
                            .hidden = 0,
                            .entered = 0});
        found = s->files.size();
        s->files[found - 1].first = s->files[found - 1].last = found;
    }
    s->last_link = 0;
    if (uint32_t includer = p->files[from->file_index].prefix_file) {
        s->files[includer - 1].include_count++;
        pp::prefix_link(p, &s->files[includer - 1].includes, found - 1,
                        pp::string_copy(p, path, strlen(path)));
        s->last_link = s->links.size();
        s->links[s->last_link - 1].at =
            from->location + from->lexed_tokens[from->index - 1].off;
    }
}

/* a file is looked for in the file of `from` and found, but not included: a
   dependency of whatever includes that one */
void prefix_named(pp::Context *p, const pp::PpContext *from, const char *path,
                  uint8_t sys)
{
    pp::PrefixState *s = p->prefix;

    if (s->hiding)
        return;
    if (uint32_t includer = p->files[from->file_index].prefix_file) {
        pp::prefix_link(p, &s->files[includer - 1].includes,
                        pp::prefix_no_record,
                        pp::string_copy(p, path, strlen(path)));
        pp::PrefixLink &link = s->links[s->links.size() - 1];
        link.entered = sys;
        /* (it may be beside the file: that is not kept) */
        s->files[includer - 1].names_path = 1;
        link.at = from->location + from->lexed_tokens[from->index - 1].off;
    }
}

/* ... and the file is entered, in context c: its first record's, or a
   record of its own when the file was entered before */
void prefix_entered(pp::Context *p, const pp::PpContext *c)
{
    pp::PrefixState *s = p->prefix;

    if (s->hiding)
        return;
    uint32_t found = pp::prefix_file_find(s, c->lex_file);
    if (!found)
        return;
    if (s->files[found - 1].entered) {
        pp::PrefixFile again = s->files[found - 1];

        again.includes = 0;
        again.macros = 0;
        again.include_count = 0;
        again.declares = {};
        again.path =
            pp::string_copy(p, c->spelled_path, strlen(c->spelled_path));
        again.next = 0;
        s->files.push_back(again);
        found = s->files.size();
        pp::PrefixFile &first = s->files[again.first - 1];
        s->files[first.last - 1].next = found;
        first.last = found;
        if (s->last_link)
            s->links[s->last_link - 1].item = found - 1;
    }
    if (s->last_link)
        s->links[s->last_link - 1].entered = 1;
    s->files[found - 1].entered = 1;
    s->files[found - 1].within = s->included_within;
    s->files[found - 1].within_system = s->included_system;
    s->files[found - 1].pushed = p->pushed_macro_count;
    if (strcmp(s->files[found - 1].path, c->spelled_path) != 0)
        s->files[found - 1].path =
            pp::string_copy(p, c->spelled_path, strlen(c->spelled_path));
    s->last_link = 0;
    p->files[c->file_index].prefix_file = found;
}

/* (what its includer has after it would be another in a unit that does not
   reach the file, or reaches the includer's other files alone) */
void prefix_left(pp::Context *p, const pp::PpContext *c)
{
    pp::PrefixState *s = p->prefix;
    const uint32_t record = p->files[c->file_index].prefix_file;

    if (s->hiding || !record)
        return;
    pp::PrefixFile &file = s->files[record - 1];
    const pp::PrefixWithin now = pp::prefix_within(p, file.within_system, 0);
    if (now.in_effect != file.within.in_effect ||
        now.c_linkage != file.within.c_linkage ||
        now.visibility != file.within.visibility ||
        now.diagnostics != file.within.diagnostics ||
        p->pushed_macro_count != file.pushed)
        s->unbalanced = true;
    file.only_macros = now.tokens == file.within.tokens;
    pp::prefix_declares(s, record, now);
}

void prefix_asks_next(pp::Context *p)
{
    const pp::PpContext *c = pp::file_context_current(p);

    if (c && !p->prefix->hiding)
        if (uint32_t record = p->files[c->file_index].prefix_file)
            p->prefix->files[record - 1].asks_next = 1;
}

void prefix_pops(pp::Context *p, uint32_t id)
{
    const pp::PpContext *c = pp::file_context_current(p);

    if (!c || p->prefix->hiding || !p->files[c->file_index].prefix_file)
        return;
    pp::PrefixFile &file =
        p->prefix->files[p->files[c->file_index].prefix_file - 1];
    for (uint32_t i = file.pushed; i < p->pushed_macro_count; i++)
        if (p->pushed_macros[i].id == id)
            return;
    file.pops = 1;
}

void prefix_around_set(pp::Context *p, const pp::PrefixAround &around)
{
    p->prefix->around = around;
}

bool prefix_unbalanced(const pp::Context *p)
{
    return p->prefix && p->prefix->unbalanced;
}

/* macro id is about to be defined as `now`, or undefined (null) */
void prefix_macro_defined(pp::Context *p, uint32_t id, const pp::Macro *now)
{
    pp::PrefixState *s = p->prefix;
    const pp::PpContext *c = pp::file_context_current(p);

    if (s->hiding) {
        pp::prefix_hidden_set(s, id, false); /* the unit's own now */
        /* (a file of the prefix that the unit enters again, having no
           guard, defines what it defined there) */
        if (id < s->hidden_ids &&
            (!c || !pp::prefix_file_find(s, c->lex_file))) {
            s->unit_macros[id >> 6] |= uint64_t{1} << (id & 63);
            s->unit_macros_any = true;
        }
        return;
    }
    if (!c)
        return;
    for (pp::PrefixDeclaredOnce &once : s->declared_once) {
        if (once.id != id)
            continue;
        if (s->group_declares == id && now)
            once.macro = now;
        else
            once.otherwise = true;
    }
    if (s->group_declares == id)
        s->group_declares = 0;
    uint32_t file = p->files[c->file_index].prefix_file;
    if (id >= s->definer.size()) {
        s->definer.resize(id + 1, 0);
        s->touched.resize(id + 1, 0);
        s->last_effect.resize(id + 1, 0);
    }
    /* (between two of a record's steps other records run) */
    const bool first = s->definer[id] != file || !s->last_effect[id] ||
                       s->effects[s->last_effect[id] - 1].step !=
                           s->files[file - 1].include_count;
    s->definer[id] = file;
    if (!file)
        return;
    if (!s->touched[id]) {
        s->touched[id] = 1;
        const pp::Macro *before = nullptr;
        if (pp::MacroEntry e = pp::macro_table_get(p, id))
            before = e.macro();
        s->before.push_back({.id = id, .macro = before});
    }
    s->effects.push_back({.id = id,
                          .next = s->files[file - 1].macros,
                          .step = s->files[file - 1].include_count,
                          .macro = now,
                          .first = first});
    s->files[file - 1].macros = s->effects.size();
    s->last_effect[id] = s->effects.size();
}

/* the hash of the group of d, `#ifndef id`, when it is only typedefs of
   names and one `#define id`, or `#define id 1`, outside any inner #if; 0: another group */
static uint64_t prefix_declaring_group(const pp::PpContext *c,
                                       const pp::DirectiveSpan *d, uint32_t id)
{
    const pp::DirectiveSpan *end = &c->skeleton->directives[d->next_in_group];
    const pp::DirectiveSpan *line = d + 1;
    uint64_t hash = 0;
    uint32_t depth = 0, defines = 0, typedefs = 0;
    bool within = false; /* a typedef */

    if (end->kind != pp::PpDirectiveEndif)
        return 0;
    for (uint32_t k = d->end_token; k < end->hash_token; k++) {
        const lex::Token *t = &c->lexed_tokens[k];

        if (line < end && k == line->hash_token) {
            if (within)
                return 0;
            switch (line->kind) {
            case pp::PpDirectiveIf:
            case pp::PpDirectiveIfdef:
            case pp::PpDirectiveIfndef:
                depth++;
                break;
            case pp::PpDirectiveElse:
                break;
            case pp::PpDirectiveEndif:
                depth--;
                break;
            case pp::PpDirectiveDefine:
                if (depth || line->end_token > k + 4 || t[2].id != id)
                    return 0;
                /* (glibc's __have_pthread_attr_t is 1: a digit, no more) */
                if (line->end_token == k + 4) {
                    if (t[3].kind != lex::LexTokenNumber || t[3].len != 1)
                        return 0;
                    hash = common::hash_combine(
                        hash, static_cast<uint8_t>(c->source[t[3].off]));
                }
                defines++;
                break;
            default:
                return 0;
            }
            for (; k < line->end_token; k++) {
                const lex::Token *word = &c->lexed_tokens[k];
                if (word->kind == lex::LexTokenNumber &&
                    line->kind != pp::PpDirectiveDefine)
                    return 0;
                hash = common::hash_combine(hash, word->kind ^
                                                      uint64_t{word->id} << 8);
            }
            k--;
            line++;
            continue;
        }
        if (!within) {
            if (t->kind != lex::LexTokenIdentifier || t->len != 7 ||
                memcmp(c->source + t->off, "typedef", 7))
                return 0;
            within = true;
            typedefs++;
        } else if (t->kind == lex::LexTokenSemicolon) {
            within = false;
        } else if (t->kind != lex::LexTokenIdentifier &&
                   t->kind != lex::LexTokenStar) {
            return 0;
        }
        hash = common::hash_combine(hash, t->kind ^ uint64_t{t->id} << 8);
    }
    if (within || defines != 1 || !typedefs)
        return 0;
    return hash | 1;
}

/* the X of `#ifndef X`, and of `#if defined A && !defined X` where A is
   defined (a read of A like any other: glibc's __off64_t_defined); null:
   d is neither */
static const lex::Token *prefix_not_defined_name(const pp::Context *p,
                                                 const pp::PpContext *c,
                                                 const pp::DirectiveSpan *d)
{
    const lex::Token *t = &c->lexed_tokens[d->hash_token];

    if (d->kind == pp::PpDirectiveIfndef && d->hash_token + 3 == d->end_token)
        return &t[2];
    if (d->kind == pp::PpDirectiveIf && d->hash_token + 8 == d->end_token &&
        t[2].id == cc::KW_defined && t[3].id &&
        pp::macro_table_get(p, t[3].id) &&
        t[4].kind == lex::LexTokenAmpersandAmpersand &&
        t[5].kind == lex::LexTokenExclamation && t[6].id == cc::KW_defined)
        return &t[7];
    return nullptr;
}

/* d is the condition of a PrefixDeclaredOnce, whose group is to be run */
static bool prefix_declares_once(pp::Context *p, const pp::PpContext *c,
                                 const pp::DirectiveSpan *d)
{
    pp::PrefixState *s = p->prefix;
    const lex::Token *name = pp::prefix_not_defined_name(p, c, d);

    if (!name || !name->id || name->id == c->skeleton->guard_macro ||
        !p->files[c->file_index].prefix_file)
        return false;
    uint64_t text = pp::prefix_declaring_group(c, d, name->id);
    if (!text)
        return false;
    const pp::Macro *now = nullptr;
    if (pp::MacroEntry e = pp::macro_table_get(p, name->id))
        now = e.macro();
    pp::PrefixDeclaredOnce *found = nullptr;
    for (pp::PrefixDeclaredOnce &once : s->declared_once)
        if (once.id == name->id)
            found = &once;
    if (!found) {
        /* (defined by something else: its value is that one's) */
        if (now || (name->id < s->touched.size() && s->touched[name->id]))
            return false;
        s->declared_once.push_back({.id = name->id,
                                    .text = text,
                                    .macro = nullptr,
                                    .otherwise = false});
    } else if (found->otherwise || found->text != text) {
        return false;
    }
    uint32_t once = 0;
    while (s->declared_once[once].id != name->id)
        once++;
    const pp::DirectiveSpan *end = &c->skeleton->directives[d->next_in_group];
    s->once_groups.push_back(
        {.once = once,
         .from = c->location + c->lexed_tokens[d->hash_token].off,
         .to = c->location + c->lexed_tokens[end->hash_token].off});
    s->condition_declares = s->group_declares = name->id;
    return true;
}

void prefix_declared_in_scope(const pp::Context *p, uint32_t loc)
{
    pp::PrefixState *s = p->prefix;

    if (!s || s->hiding)
        return;
    for (const pp::PrefixOnceGroup &group : s->once_groups)
        if (loc >= group.from && loc < group.to)
            s->declared_once[group.once].otherwise = true;
}

/* `#ifndef X`, `#if !defined X` or `#if !defined(X)` */
static bool prefix_asks_undefined(const pp::PpContext *c,
                                  const pp::DirectiveSpan *d)
{
    const lex::Token *first = &c->lexed_tokens[d->hash_token + 2];
    const uint32_t count = d->end_token - d->hash_token;

    if (d->kind == pp::PpDirectiveIfndef)
        return count == 3;
    return d->kind == pp::PpDirectiveIf &&
           first->kind == lex::LexTokenExclamation &&
           (count == 5 ||
            (count == 7 && first[2].kind == lex::LexTokenLeftParen));
}

/* condition_group, for d; its group may have conditions, whose own reads are
   held against the unit too */
static void prefix_defining_group(pp::Context *p, const pp::PpContext *c,
                                  const pp::DirectiveSpan *d)
{
    pp::PrefixState *s = p->prefix;
    const pp::DirectiveSpan *end = &c->skeleton->directives[d->next_in_group];
    const uint32_t first = s->group_names.size();
    uint32_t at = d->end_token;

    if (!pp::prefix_asks_undefined(c, d))
        return;
    for (const pp::DirectiveSpan *line = d + 1; line <= end; line++) {
        const bool defines = line->kind == pp::PpDirectiveDefine &&
                             line->hash_token + 2 < line->end_token;
        const bool asks = line->kind == pp::PpDirectiveIf ||
                          line->kind == pp::PpDirectiveIfdef ||
                          line->kind == pp::PpDirectiveIfndef ||
                          line->kind == pp::PpDirectiveElse ||
                          line->kind == pp::PpDirectiveEndif;
        if (line->hash_token != at || (!defines && !asks)) {
            s->group_names.resize(first);
            return;
        }
        if (defines)
            s->group_names.push_back(c->lexed_tokens[line->hash_token + 2].id);
        at = line->end_token;
    }
    if (first == s->group_names.size())
        return;
    s->group_names.push_back(0);
    s->condition_group = first + 1;
}

bool prefix_condition(pp::Context *p, const pp::PpContext *c,
                      const pp::DirectiveSpan *d)
{
    pp::PrefixState *s = p->prefix;
    const pp::DirectiveSpan *end = &c->skeleton->directives[d->next_in_group];
    uint32_t defined = 0;

    s->condition_defines = s->condition_mark = s->condition_group = 0;
    if (s->hiding || end->kind != pp::PpDirectiveEndif)
        return false;
    if (pp::prefix_declares_once(p, c, d))
        return true;
    pp::prefix_defining_group(p, c, d);
    /* each line of the group a #define of one name, nothing between */
    uint32_t mark = 0;
    uint32_t at = d->end_token;
    for (const pp::DirectiveSpan *line = d + 1; line < end; line++) {
        const lex::Token *name = &c->lexed_tokens[line->hash_token + 2];

        if (line->kind != pp::PpDirectiveDefine || line->hash_token != at ||
            line->hash_token + 2 >= line->end_token ||
            name->kind != lex::LexTokenIdentifier)
            return false;
        if (!defined)
            defined = name->id;
        else if (name->id != defined) {
            /* (the second line and the last) */
            if (line != d + 2 || line + 1 != end)
                return false;
            mark = name->id;
        }
        at = line->end_token;
    }
    if (!defined || at != end->hash_token)
        return false;
    if (!mark) {
        s->condition_defines = defined;
        s->condition_group = 0;
    } else if (pp::prefix_asks_undefined(c, d)) {
        s->condition_mark = mark;
        s->condition_group = 0;
    }
    return false;
}

bool prefix_macro_is_hidden(const pp::Context *p, uint32_t id)
{
    const pp::PrefixState *s = p->prefix;

    return s->hiding && id < s->hidden_ids &&
           (s->hidden_macros[id >> 6] >> (id & 63) & 1);
}

/* the file being read reads macro id, which is `macro` (null: not defined):
   expanded, or asked whether defined */
void prefix_macro_read(pp::Context *p, uint32_t id, const pp::Macro *macro)
{
    pp::PrefixState *s = p->prefix;

    if (s->hiding) {
        if (!s->first_macro && pp::prefix_macro_is_hidden(p, id))
            s->first_macro = id;
        return;
    }
    const pp::PpContext *c = pp::file_context_current(p);
    if (!c)
        return;
    uint32_t reader = p->files[c->file_index].prefix_file;
    if (!reader)
        return;
    uint32_t definer = 0;
    if (id < s->definer.size())
        definer = s->definer[id];
    /* (its own: defined or undefined where the record is shown, as it was
       here) */
    if (definer == reader)
        return;
    if (!macro)
        definer = 0;
    pp::PrefixMacroRead read = {.reader = reader - 1,
                                .id = id,
                                .step = s->files[reader - 1].include_count,
                                .definer = definer,
                                .macro = macro,
                                .defines_only = s->condition_defines == id,
                                .mark = s->condition_mark,
                                .group = s->condition_group,
                                .declares_once = s->condition_declares == id};
    pp::PrefixMacroRead *recent = &s->recent[(id * 31 + reader * 7) % 256];
    if (recent->reader == read.reader && recent->id == read.id &&
        recent->step == read.step && recent->macro == read.macro &&
        recent->defines_only == read.defines_only &&
        recent->mark == read.mark && recent->group == read.group &&
        recent->declares_once == read.declares_once)
        return;
    *recent = read;
    s->reads.push_back(read);
}

void prefix_name_read(pp::Context *p, uint32_t id, const pp::Macro *macro)
{
    if (!p->prefix->hiding)
        pp::prefix_macro_read(p, id, macro);
}

void prefix_track(pp::Context *p)
{
    p->identifier_hooks = true;
    p->prefix = static_cast<pp::PrefixState *>(
        common::region_alloc(&p->permanent_region, sizeof(pp::PrefixState)));
    common::RegionAllocator permanent = {&p->permanent_region};
    *p->prefix = pp::PrefixState{};
    p->prefix->files = decltype(p->prefix->files)(permanent);
    p->prefix->links = decltype(p->prefix->links)(permanent);
    p->prefix->definer = decltype(p->prefix->definer)(permanent);
    p->prefix->last_effect = decltype(p->prefix->last_effect)(permanent);
    p->prefix->effects = decltype(p->prefix->effects)(permanent);
    p->prefix->before = decltype(p->prefix->before)(permanent);
    p->prefix->touched = decltype(p->prefix->touched)(permanent);
    p->prefix->reads = decltype(p->prefix->reads)(permanent);
    p->prefix->orders = decltype(p->prefix->orders)(permanent);
    p->prefix->declared_once = decltype(p->prefix->declared_once)(permanent);
    p->prefix->once_groups = decltype(p->prefix->once_groups)(permanent);
    p->prefix->read_start = decltype(p->prefix->read_start)(permanent);
    p->prefix->plain_names = decltype(p->prefix->plain_names)(permanent);
    p->prefix->plain_start = decltype(p->prefix->plain_start)(permanent);
    p->prefix->read = decltype(p->prefix->read)(permanent);
    p->prefix->kept = decltype(p->prefix->kept)(permanent);
    p->prefix->group_names = decltype(p->prefix->group_names)(permanent);
}

void prefix_hide(pp::Context *p)
{
    pp::PrefixState *s = p->prefix;
    common::vector<const char *> names;

    pp::file_names(p, &names, 0);
    for (const char *name : names)
        s->read.push_back(name);
    s->hiding = true;
    p->identifier_hooks = p->options->cxx >= 20 && p->options->cxx < 98;
    s->hidden_ids = port::intern_count() + 1;
    size_t words = (s->hidden_ids + 63) / 64;
    s->hidden_macros = static_cast<uint64_t *>(
        common::region_alloc(&p->permanent_region, words * sizeof(uint64_t)));
    memset(s->hidden_macros, 0, words * sizeof(uint64_t));
    s->unit_macros = static_cast<uint64_t *>(
        common::region_alloc(&p->permanent_region, words * sizeof(uint64_t)));
    memset(s->unit_macros, 0, words * sizeof(uint64_t));
    s->applied = static_cast<uint32_t *>(common::region_alloc(
        &p->permanent_region, s->hidden_ids * sizeof(uint32_t)));
    memset(s->applied, 0, s->hidden_ids * sizeof(uint32_t));
    s->guards = static_cast<uint8_t *>(
        common::region_alloc(&p->permanent_region, s->hidden_ids));
    memset(s->guards, 0, s->hidden_ids);
    for (uint32_t i = 0; i < s->files.size(); i++) {
        bool fresh = false;
        uint32_t guard =
            pp::skeleton_get(s->files[i].file, &fresh)->guard_macro;

        if (guard && guard < s->hidden_ids)
            s->guards[guard] = 1;
        s->files[i].unguarded =
            !guard && pp::once_file_find(p, s->files[i].file) < 0;
    }
    for (uint32_t i = 0; i < s->files.size(); i++)
        pp::prefix_file_mark(p, i, true);
    for (pp::PrefixFile &file : s->files) {
        file.orders = s->orders.size();
        s->orders.resize(s->orders.size() + file.include_count + 1, 0);
    }
    pp::prefix_reads_sort(s);
    /* the macros as they were before the first record; a guard stays */
    for (const pp::PrefixMacroBefore &before : s->before) {
        if (s->guards[before.id])
            continue;
        if (before.macro)
            pp::macro_table_set(p, before.id, before.macro);
        else
            *pp::macro_table_slot(p, before.id) = pp::MacroEntry{};
    }
    for (uint32_t k = 0; k < p->file_count; k++) {
        /* no dependency until the unit reaches it (prefix_show): the files
           read, and those named again and not read (dependency_add) */
        p->files[k].spelled_path = nullptr;
        if (!p->files[k].lex_file)
            continue;
        if (!p->files[k].prefix_file)
            p->files[k].prefix_file =
                pp::prefix_file_find(s, p->files[k].lex_file);
    }
}

void prefix_file_names(const pp::Context *p,
                       common::vector<const char *> *names)
{
    if (!pp::prefix_hides(p)) {
        pp::file_names(p, names, 0);
        return;
    }
    for (const char *name : p->prefix->read)
        names->push_back(name);
}

bool pragmas_in_effect(const pp::Context *p)
{
    return p->pushed_macro_count || p->diagnostics.pragma_state;
}

bool prefix_hides(const pp::Context *p)
{
    return p->prefix && p->prefix->hiding;
}

uint64_t prefix_section_at(const pp::Context *p, uint32_t loc)
{
    if (!pp::prefix_hides(p))
        return UINT64_MAX;
    const pp::FileEntry *e = pp::location_file_entry(p, loc);

    if (!e || !e->prefix_file)
        return UINT64_MAX;
    const pp::PrefixState *s = p->prefix;
    const pp::PrefixFile &file = s->files[e->prefix_file - 1];
    uint32_t step = file.include_count;
    for (uint32_t k = file.includes; k && s->links[k - 1].at > loc;
         k = s->links[k - 1].next)
        if (s->links[k - 1].item != pp::prefix_no_record)
            step--;
    return uint64_t{e->prefix_file - 1} << 32 | step;
}

uint64_t prefix_order(const pp::Context *p, uint64_t section)
{
    const pp::PrefixState *s = p->prefix;
    const pp::PrefixFile &file = s->files[section >> 32];
    uint32_t order = s->orders[file.orders + static_cast<uint32_t>(section)];
    if (!order)
        return UINT64_MAX;
    return uint64_t{file.position} << 32 | order;
}

const char *prefix_macro_read_otherwise(pp::Context *p)
{
    uint32_t found = p->prefix->misread;

    if (!found)
        return "";
    const port::Vident &name = port::intern_ents[found];
    return pp::string_copy(p, name.s, name.len);
}

void prefix_shown_set(pp::Context *p, pp::PrefixShown shown, void *context)
{
    p->prefix->shown = shown;
    p->prefix->shown_context = context;
}

const char *prefix_file_at(const pp::Context *p, uint32_t loc)
{
    if (!pp::prefix_hides(p))
        return nullptr;
    const pp::FileEntry *e = pp::location_file_entry(p, loc);

    if (!e || !e->prefix_file)
        return nullptr;
    return p->prefix->files[e->prefix_file - 1].path;
}

const char *prefix_hidden_macro(pp::Context *p)
{
    if (!p->prefix || !p->prefix->first_macro)
        return "";
    const port::Vident &name = port::intern_ents[p->prefix->first_macro];
    return pp::string_copy(p, name.s, name.len);
}

unsigned counter_value(const pp::Context *p)
{
    return p->counter_value;
}

bool names_time_or_main(const pp::Context *p)
{
    return p->time_or_main_named;
}

} // namespace pp

} // extern "C++"
