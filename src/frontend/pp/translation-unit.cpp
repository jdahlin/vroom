/* vcc preprocessor: opening, closing and describing one translation unit (pp_open, pp_close) */
#include <sys/stat.h>
#include "pp-internal.h"
#include "port/reserve.h"

/* address space, backed as touched: NORESERVE, or Linux's heuristic overcommit
   refuses the 16 GB shared region on a machine with less RAM + swap */
VPRIV void *pp_address_space_reserve(size_t n)
{
    void *p = vaddress_reserve(n);

    if (!p)
        vjob_fail_errno("cannot reserve the preprocessor's memory");
    return p;
}

/* the builtin macros: process-wide, so equal in every TU */
static const struct {
    const char *n;
    int b;
} pp_builtin_macro_names[] = {
    {"__FILE__", PP_BUILTIN_FILE},
    {"__LINE__", PP_BUILTIN_LINE},
    {"__COUNTER__", PP_BUILTIN_COUNTER},
    {"__DATE__", PP_BUILTIN_DATE},
    {"__TIME__", PP_BUILTIN_TIME},
    {"__TIMESTAMP__", PP_BUILTIN_TIMESTAMP},
    {"__BASE_FILE__", PP_BUILTIN_BASE_FILE},
    {"__FILE_NAME__", PP_BUILTIN_FILE_NAME},
    {"__INCLUDE_LEVEL__", PP_BUILTIN_INCLUDE_LEVEL},
    {"_Pragma", PP_BUILTIN_PRAGMA},
    {"__FLT_EVAL_METHOD__", PP_BUILTIN_FLT_EVAL_METHOD},
    {"__has_attribute", PP_BUILTIN_HAS_ATTRIBUTE},
    {"__has_builtin", PP_BUILTIN_HAS_BUILTIN},
    {"__has_feature", PP_BUILTIN_HAS_FEATURE},
    {"__has_extension", PP_BUILTIN_HAS_EXTENSION},
    {"__has_c_attribute", PP_BUILTIN_HAS_C_ATTRIBUTE},
    {"__has_cpp_attribute",
     PP_BUILTIN_HAS_CPP_ATTRIBUTE}, /* one per language, as clang */
    {"__has_declspec_attribute", PP_BUILTIN_HAS_DECLSPEC_ATTRIBUTE},
    {"__has_warning", PP_BUILTIN_HAS_WARNING},
    {"__is_identifier", PP_BUILTIN_IS_IDENTIFIER},
    {"__has_include", PP_BUILTIN_HAS_INCLUDE},
    {"__has_include_next", PP_BUILTIN_HAS_INCLUDE_NEXT},
    {"__has_embed", PP_BUILTIN_HAS_EMBED},
    {"__has_constexpr_builtin", PP_BUILTIN_HAS_CONSTEXPR_BUILTIN},
    {"__is_target_arch", PP_BUILTIN_IS_TARGET_ARCHITECTURE},
    {"__is_target_os", PP_BUILTIN_IS_TARGET_OS},
    {"__is_target_vendor", PP_BUILTIN_IS_TARGET_VENDOR},
    {"__is_target_environment", PP_BUILTIN_IS_TARGET_ENVIRONMENT},
    {"__is_target_variant_os", PP_BUILTIN_IS_TARGET_VARIANT_OS},
    {"__is_target_variant_environment",
     PP_BUILTIN_IS_TARGET_VARIANT_ENVIRONMENT},
    {"__building_module", PP_BUILTIN_BUILDING_MODULE},
};

static const pp_macro *pp_builtin_macros[sizeof(pp_builtin_macro_names) /
                                         sizeof(pp_builtin_macro_names[0])];

static void pp_builtin_macros_init(void)
{
    for (size_t i = 0;
         i < sizeof(pp_builtin_macro_names) / sizeof(pp_builtin_macro_names[0]);
         i++) {
        pp_macro *m = static_cast<pp_macro *>(pp_shared_allocate(sizeof(*m)));

        memset(m, 0, sizeof(*m));
        m->kind = PP_MACRO_BUILTIN;
        m->builtin = static_cast<uint8_t>(pp_builtin_macro_names[i].b);
        m->name = vintern_cstr(pp_builtin_macro_names[i].n);
        m->body = pp_macro_empty_body;
        pp_builtin_macros[i] = m;
    }
}

/* a TU's tables, reused from one TU to the next (pp_open takes a set, pp_close gives it back) */
static vjob_region_pool pp_translation_unit_pool = VJOB_REGION_POOL_INIT(8);
static _Thread_local vjob_region *pp_translation_unit_regions;

/* the main file from stdin (pp_opts.main_src): lexed here as <built-in> is, its bytes immortal like a cached file's */
static __attribute__((noinline, cold)) const lex::File *
pp_stdin_file_lex(pp *p, const pp_opts *o)
{
    size_t ml = o->main_len;
    char *ms = static_cast<char *>(pp_shared_allocate(ml + 129));
    lex::File *f = static_cast<lex::File *>(
        varena_alloc(&p->permanent_region, sizeof(*f)));
    lex::Token *mt = static_cast<lex::Token *>(
        varena_alloc(&p->permanent_region, (ml + 2) * sizeof(lex::Token)));
    void *lex_scratch =
        vjob_region_acquire(&pp_translation_unit_regions[7],
                            lex::scratch_size(ml) + 4096, "pp.lexscratch");

    memcpy(ms, o->main_src, ml);
    memset(ms + ml, 0, 129);
    memset(f, 0, sizeof(*f));
    f->path = o->main;
    f->src = ms;
    f->size = static_cast<uint32_t>(ml);
    f->ntok = lex::tokenize(ms, ml, mt, lex_scratch);
    f->tok = mt;
    vjob_region_release(&pp_translation_unit_regions[7], VJOB_REGION_SCRATCH);
    return f;
}

pp *pp_open(const pp_opts *o)
{
    pp *p = static_cast<pp *>(vjob_region_acquire(
        &(pp_translation_unit_regions =
              vjob_region_pool_take(&pp_translation_unit_pool))[0],
        sizeof(pp), "pp"));
    const lex::File *mf;
    size_t n = strlen(o->predef);
    char *src;
    lex::Token *tok;
    void *lex_scratch;

    vintern_init();
    p->options = o;
#ifdef VCC_REFACTOR
    p->refactor_fd = -1;
#endif
    p->warning_cache_options =
        nullptr; /* (the region may be a previous TU's) */
    p->keep_macro_text = false;
    {
        const char *t = getenv("VCC_TRACK_DIAG");

        p->diagnostic_track = t && *t && *t != '0';
    }
    p->diagnostic_color =
        o->diag_color > 0 ||
        (o->diag_color == 0 && isatty(o->errfd ? o->errfd : 2));
    p->contexts = static_cast<pp_context *>(
        vjob_region_acquire(&pp_translation_unit_regions[1],
                            PP_CONTEXT_MAX * sizeof(pp_context), "pp.cx"));
    vregion_init(&p->permanent_region,
                 vjob_region_acquire(&pp_translation_unit_regions[2],
                                     1ull << 30, "pp.perm"),
                 1ull << 30);
    vregion_init(&p->temporary_region,
                 vjob_region_acquire(&pp_translation_unit_regions[3],
                                     1ull << 32, "pp.tmp"),
                 1ull << 32);
    p->search_path_signatures = static_cast<uint32_t *>(
        varena_alloc(&p->permanent_region,
                     (static_cast<size_t>(o->ndirs) + 1) * sizeof(uint32_t)));
    if (!pp_header_cache_signatures_get(o, &p->options_signature,
                                        p->search_path_signatures))
        p->options_signature = PP_HEADER_CACHE_NONE;
    p->scratch_tokens = static_cast<ptok *>(
        vjob_region_acquire(&pp_translation_unit_regions[4],
                            PP_SCRATCH_TOKENS_MAX * sizeof(ptok), "pp.sv"));
    p->files = static_cast<pp_file_entry *>(
        vjob_region_acquire(&pp_translation_unit_regions[5],
                            (1u << 20) * sizeof(pp_file_entry), "pp.fe"));
    p->once_files = static_cast<const lex::File **>(
        varena_alloc(&p->permanent_region, 256 * sizeof(*p->once_files)));
    p->once_file_capacity = 256;
    p->pushed_macros = static_cast<__typeof__(p->pushed_macros)>(
        varena_alloc(&p->permanent_region, 4096 * sizeof(*p->pushed_macros)));
    p->line_marks = static_cast<pp_line_mark *>(
        vjob_region_acquire(&pp_translation_unit_regions[6],
                            65536 * sizeof(*p->line_marks), "pp.lm"));
    {
        static pthread_once_t once = PTHREAD_ONCE_INIT;

        pthread_once(&once, pp_builtin_macros_init);
        for (size_t i = 0; i < sizeof(pp_builtin_macro_names) /
                                   sizeof(pp_builtin_macro_names[0]);
             i++)
            if (pp_builtin_macro_names[i].b !=
                (o->cxx ? PP_BUILTIN_HAS_C_ATTRIBUTE
                        : PP_BUILTIN_HAS_CPP_ATTRIBUTE))
                pp_macro_table_set(p, pp_builtin_macros[i]->name,
                                   pp_builtin_macros[i]);
    }

    if (o->main_src) {
        mf = pp_stdin_file_lex(p, o);
        if (o->trigraphs)
            mf = lex::file_trigraphs_replace(mf);
        if (o->c89)
            mf = lex::file_c89_convert(mf);
        if (o->no_digraphs)
            mf = lex::file_without_digraphs(mf);
        if (pp_digit_separators(o))
            mf = lex::file_digit_separators_remove(mf);
    } else {
        /* the caller's string is unpadded; lex_file_get hashes by words (ASan) */
        size_t ml = strlen(o->main);
        char *mp =
            static_cast<char *>(varena_alloc(&p->permanent_region, ml + 16));

        memcpy(mp, o->main, ml);
        memset(mp + ml, 0, 16);
        mf = pp_path_try(o, mp, ml);
    }
    if (!mf) {
        char m[4200], fp[4200];
        struct stat st;
        bool big;

        /* the lexer takes files below 2 GB (32-bit offsets): say so rather than "cannot read" */
        snprintf(fp, sizeof(fp), "%s%s%s",
                 o->main[0] != '/' && o->cwd ? o->cwd : "",
                 o->main[0] != '/' && o->cwd ? "/" : "", o->main);
        big = !stat(fp, &st) && st.st_size >= (1ll << 31);
        int l = snprintf(m, sizeof(m),
                         big ? "vcc: error: %s: file too large (2 GB or more)\n"
                             : "vcc: error: %s: cannot read\n",
                         o->main);

        (void)!write(
            o->errfd ? o->errfd : 2, m,
            static_cast<size_t>(l < static_cast<int>(sizeof(m))
                                    ? l
                                    : static_cast<int>(sizeof(m)) - 1));
        pp_close(p);
        return nullptr;
    }
    {
        /* a fatal error here (unbalanced conditionals) ends the TU, not the process (vccd) */
        jmp_buf jb;

        p->fatal_jump = &jb;
        if (setjmp(jb)) {
            diag_summary_print(p); /* ("1 error generated.", as clang) */
            pp_close(p);
            return nullptr;
        }
        pp_file_enter(p, mf, o->main, -1);
        p->fatal_jump = nullptr;
    }
    p->base_file_name = p->files[0].name;
    p->base_file_name_length = p->files[0].name_length;

    /* "<built-in>": the predefines, -D/-U and -include, on top of the main file */
    src = static_cast<char *>(pp_shared_allocate(
        n + 129)); /* interned identifiers point into it: immortal */
    memcpy(src, o->predef, n);
    memset(src + n, 0, 129);
    tok = static_cast<lex::Token *>(
        varena_alloc(&p->permanent_region, (n + 2) * sizeof(lex::Token)));
    lex_scratch =
        vjob_region_acquire(&pp_translation_unit_regions[7],
                            lex::scratch_size(n) + 4096, "pp.lexscratch");
    p->builtin_file.path = "<built-in>";
    p->builtin_file.src = src;
    p->builtin_file.size = static_cast<uint32_t>(n);
    p->builtin_file.ntok = lex::tokenize(src, n, tok, lex_scratch);
    p->builtin_file.tok = tok;
    vjob_region_release(&pp_translation_unit_regions[7], VJOB_REGION_SCRATCH);
    if (o->no_digraphs)
        p->builtin_file = *lex::file_without_digraphs(&p->builtin_file);
    pp_file_enter(p, &p->builtin_file, "<built-in>", -1);
    return p;
}
int pp_error_count(const pp *p)
{
    return p->error_count;
}

void pp_fatal_jump_set(pp *p, jmp_buf *jb)
{
    p->fatal_jump = jb;
}

/* the distinct file names in entry order (a hash set: TUs enter ~1000 files) */
size_t pp_file_names(const pp *p, const char **lex_token_kind_names, size_t max,
                     int nosys)
{
    uint32_t cap = 64, stk[1024], *tab;
    size_t n = 0;

    while (cap < 2 * p->file_count)
        cap *= 2;
    tab =
        static_cast<uint32_t *>(cap <= 1024 ? stk : malloc(cap * sizeof(*tab)));
    if (!tab)
        abort();
    memset(tab, 0, cap * sizeof(*tab));
    for (uint32_t i = 0; i < p->file_count; i++) {
        const char *s = p->files[i].spelled_path;
        uint64_t h = 14695981039346656037ull;
        size_t l = 0;
        uint32_t k;

        if (p->files[i].lex_file == &p->builtin_file ||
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

void pp_close(pp *p)
{
    diag_vcc_flush(
        p); /* a record still waiting for its notes (no summary ran) */
    /* back to the thread: the stacks and tmp (reused all along the TU) as they are */
    vjob_region_release(&pp_translation_unit_regions[1], VJOB_REGION_SCRATCH);
    vregion_unpoison(&p->permanent_region); /* (ASan: what it poisoned) */
    vregion_unpoison(&p->temporary_region);
    vjob_region_release(&pp_translation_unit_regions[2],
                        p->permanent_region.used + 64);
    vjob_region_release(&pp_translation_unit_regions[3], VJOB_REGION_SCRATCH);
    vjob_region_release(&pp_translation_unit_regions[4], VJOB_REGION_SCRATCH);
    vjob_region_release(&pp_translation_unit_regions[5],
                        (static_cast<size_t>(p->file_count) + 1) *
                            sizeof(pp_file_entry));
    vjob_region_release(&pp_translation_unit_regions[6],
                        (static_cast<size_t>(p->line_mark_count) + 1) *
                            sizeof(*p->line_marks));
    if (p->output) {
        if (pp_output_spare_capacity < p->output_capacity) {
            if (pp_output_spare)
                munmap(pp_output_spare, pp_output_spare_capacity);
            pp_output_spare = p->output,
            pp_output_spare_capacity = p->output_capacity;
        } else {
            munmap(p->output, p->output_capacity);
        }
    }
    if (p->recording.tokens) {
        if (!pp_recording_spare_tokens) {
            pp_recording_spare_tokens = p->recording.tokens,
            pp_recording_spare_spellings = p->recording.spellings;
        } else {
            munmap(p->recording.tokens,
                   PP_HEADER_CACHE_TOKEN_MAX * sizeof(ptok));
            munmap(p->recording.spellings, PP_HEADER_CACHE_SPELLING_BYTES_MAX);
        }
    }
    if (p->recording.touches && !pp_recording_spare_buffers.t) {
        pp_recording_spare_buffers.t = p->recording.touches,
        pp_recording_spare_buffers.ord = p->recording.once_marks,
        pp_recording_spare_buffers.ctr = p->recording.counter_positions;
        pp_recording_spare_buffers.crd = p->recording.counter_reads,
        pp_recording_spare_buffers.seg = p->recording.segments,
        pp_recording_spare_buffers.cp = p->recording.counter_provenance;
        pp_recording_spare_buffers.kid = p->recording.children,
        pp_recording_spare_buffers.kex = p->recording.child_exclusions,
        pp_recording_spare_buffers.lk = p->recording.lookups;
    } else if (p->recording.touches) {
        munmap(p->recording.touches, PP_HEADER_CACHE_TOUCH_MAX *
                                         sizeof(pp_header_cache_touch_record));
        munmap(p->recording.once_marks, PP_HEADER_CACHE_ONCE_MARK_MAX *
                                            sizeof(pp_header_cache_once_mark));
        munmap(p->recording.counter_positions,
               PP_HEADER_CACHE_COUNTER_PROVENANCE_MAX *
                   sizeof(pp_header_cache_counter_position));
        munmap(p->recording.counter_reads,
               PP_HEADER_CACHE_COUNTER_READ_MAX *
                   sizeof(pp_header_cache_counter_read));
        munmap(p->recording.segments,
               PP_HEADER_CACHE_SEGMENT_MAX *
                   sizeof(pp_header_cache_recorded_segment));
        munmap(p->recording.counter_provenance,
               (PP_HEADER_CACHE_COUNTER_PROVENANCE_MAX + 1) *
                   sizeof(pp_header_cache_counter_provenance));
        munmap(p->recording.lookups,
               PP_HEADER_CACHE_LOOKUP_MAX * sizeof(pp_header_cache_lookup));
    }
    vjob_region_release(&pp_translation_unit_regions[0], sizeof(pp));
    vjob_region_pool_give(&pp_translation_unit_pool,
                          pp_translation_unit_regions);
    pp_translation_unit_regions = nullptr;
}
