/* vcc front end: the per-TU tables and the entry points (cc_translation_unit_init, cc_translation_unit_run, cc_translation_unit_free), the translation unit */
#include <array>
#include <atomic>

#include "cc-internal.h"

namespace cc
{

/* the per-TU tables, mapped once and reused (cc_translation_unit_init takes a set, cc_translation_unit_free gives it back) */
static port::JobRegionPool region_pool = VJOB_REGION_POOL_INIT(22);
static _Thread_local port::JobRegion *regions;

/* ASan: keep at least half a window past end poisoned (common/region.h does the same) */
static void heap_poison_ahead(cc::Context *c, char *end)
{
#if VCC_ASAN
    char *stop = c->hend;

    if (end + VASAN_WINDOW / 2 <= c->heap_poisoned)
        return;
    if ((size_t)(c->hend - end) > VASAN_WINDOW)
        stop = end + VASAN_WINDOW;
    if (c->heap_poisoned < end)
        c->heap_poisoned = end;
    if (stop > c->heap_poisoned)
        VASAN_POISON(c->heap_poisoned, (size_t)(stop - c->heap_poisoned));
    c->heap_poisoned = stop;
#else
    (void)c, (void)end;
#endif
}

CC_PRIVATE void *heap_allocate(cc::Context *c, size_t n)
{
    char *r;
    n = (n + 15) & ~static_cast<size_t>(15);
    if (c->hp + n > c->hend) [[unlikely]]
        cc::report_fatal(c, c->prevloc,
                         "translation unit too large (front-end heap full)");
    r = c->hp;
    c->hp += n;
    VASAN_UNPOISON(r,
                   n); /* (a declaration-cache snapshot copies the padding) */
    cc::heap_poison_ahead(c, c->hp);
    return r;
}

/* ---------------- driver ---------------- */

CC_PRIVATE void translation_unit_init(cc::Context *c, pp::Context *p,
                                      const cc::Options *o)
{
    memset(c, 0, sizeof(*c));
    c->ptr_lo = 1;
    c->p = p;
    c->ext_off = -1; /* (cc_extension_is_enabled: computed at its first use) */
    c->o = o;
    cc::regions = port::job_region_pool_take(&cc::region_pool);
    c->ty = static_cast<cc::ctype *>(port::job_region_acquire(
        &cc::regions[0], static_cast<size_t>(1) << 30, "cc.ty"));
    c->params = static_cast<cc::ast_qualified_type *>(port::job_region_acquire(
        &cc::regions[1], static_cast<size_t>(1) << 28, "cc.params"));
    c->tags = static_cast<cc::tag *>(port::job_region_acquire(
        &cc::regions[2], static_cast<size_t>(1) << 28, "cc.tags"));
    c->syms = static_cast<cc::sym *>(port::job_region_acquire(
        &cc::regions[3], static_cast<size_t>(1) << 30, "cc.syms"));
    c->nodes = static_cast<cc::node *>(port::job_region_acquire(
        &cc::regions[4], static_cast<size_t>(1) << 32, "cc.nodes"));
    c->lists = static_cast<uint32_t *>(port::job_region_acquire(
        &cc::regions[5], static_cast<size_t>(1) << 30, "cc.lists"));
    c->ipool = static_cast<i128 *>(port::job_region_acquire(
        &cc::regions[6], static_cast<size_t>(1) << 30, "cc.ipool"));
    c->fpool = static_cast<double *>(port::job_region_acquire(
        &cc::regions[7], static_cast<size_t>(1) << 26, "cc.fpool"));
    c->strs = static_cast<cstr *>(port::job_region_acquire(
        &cc::regions[8], static_cast<size_t>(1) << 28, "cc.strs"));
    c->labels = static_cast<label *>(port::job_region_acquire(
        &cc::regions[9], static_cast<size_t>(1) << 26, "cc.labels"));
    c->attr = static_cast<attrs *>(port::job_region_acquire(
        &cc::regions[10], static_cast<size_t>(1) << 28, "cc.attr"));
    c->asms = static_cast<ast_asm_statement *>(port::job_region_acquire(
        &cc::regions[11], static_cast<size_t>(1) << 28, "cc.asms"));
    c->sstack = static_cast<uint32_t *>(port::job_region_acquire(
        &cc::regions[12], static_cast<size_t>(1) << 28, "cc.sstack"));
    c->toplevel = static_cast<uint32_t *>(port::job_region_acquire(
        &cc::regions[13], static_cast<size_t>(1) << 26, "cc.toplevel"));
    c->tlasm = static_cast<uint32_t *>(port::job_region_acquire(
        &cc::regions[14], static_cast<size_t>(1) << 24, "cc.tlasm"));
    c->heap = c->hp = static_cast<char *>(port::job_region_acquire(
        &cc::regions[15], static_cast<size_t>(1) << 32, "cc.heap"));
    c->ptrc = static_cast<uint32_t *>(port::job_region_acquire(
        &cc::regions[16], static_cast<size_t>(1) << 30, "cc.ptrc"));
    c->span = static_cast<pp::diag_span *>(port::job_region_acquire(
        &cc::regions[17], static_cast<size_t>(1) << 31, "cc.span"));
    c->lzt = static_cast<cc::LazyToken *>(port::job_region_acquire(
        &cc::regions[18], static_cast<size_t>(1) << 32, "cc.lzt"));
    c->lzf = static_cast<cc::LazyFunction *>(port::job_region_acquire(
        &cc::regions[19], static_cast<size_t>(1) << 28, "cc.lzf"));
    c->lzs = static_cast<char *>(port::job_region_acquire(
        &cc::regions[20], static_cast<size_t>(1) << 31, "cc.lzs"));
    c->paren = static_cast<cc::NodeParentheses *>(port::job_region_acquire(
        &cc::regions[21], static_cast<size_t>(1) << 30, "cc.paren"));
    c->hend = c->heap + (static_cast<size_t>(1) << 32);
#if VCC_ASAN
    c->heap_poisoned = c->heap;
#endif
    cc::heap_poison_ahead(c, c->heap);
    c->capdops = 4096;
    c->dops = static_cast<cc::DeclaratorOperation *>(
        cc::heap_allocate(c, c->capdops * sizeof(cc::DeclaratorOperation)));
    c->ndops = 0;
    cc::record_scratch_thread.n = 0;
    c->tyhcap = 1 << 16;
    c->tyhash = static_cast<uint32_t *>(
        cc::heap_allocate(c, c->tyhcap * sizeof(uint32_t)));
    memset(c->tyhash, 0, c->tyhcap * sizeof(uint32_t));
    c->fnhcap = 1 << 14;
    c->fnhash = static_cast<uint32_t *>(
        cc::heap_allocate(c, c->fnhcap * sizeof(uint32_t)));
    memset(c->fnhash, 0, c->fnhcap * sizeof(uint32_t));
    /* index 0 of every table is "none" */
    c->nsym = c->nnode = c->ntag = c->nlabel = c->nattr = c->nstr = 1;
    memset(c->cplx, 0, sizeof(c->cplx));
    c->nlist = 1;
    /* basic types: index == kind */
    for (int k = 0; k < cc::AST_TYPE_POINTER; k++) {
        cc::ctype t = {.kind = static_cast<uint8_t>(k),
                       .align = cc::basic_types[k].align,
                       .size = cc::basic_types[k].size};

        if (k == cc::AST_TYPE_LONG_DOUBLE && o->target == pp::PP_DARWIN)
            t.size = 8, t.align = 8;
        if (k == cc::AST_TYPE_LONG_DOUBLE && PP_IS_WASM(o->target))
            t.align = 8; /* emscripten: binary128, 8-byte aligned */
        if ((k == cc::AST_TYPE_LONG || k == cc::AST_TYPE_UNSIGNED_LONG) &&
            (o->target == pp::PP_WASM32 || o->target == pp::PP_WIN64))
            t.size = 4, t.align = 4; /* ILP32, LLP64 */
        c->ty[k] = t;
        c->ty[k].canon = static_cast<uint32_t>(k);
        c->nty++;
    }
    for (int k = 0; k < cc::AST_TYPE_POINTER;
         k++) { /* make them findable by cc_type_intern */
        uint32_t h = cc::type_hash(&c->ty[k]), m = c->tyhcap - 1, i;

        for (i = h & m; c->tyhash[i]; i = (i + 1) & m)
            ;
        if (k)
            c->tyhash[i] = static_cast<uint32_t>(k);
    }
    int selected;
    if (o->target == pp::PP_WIN64) {
        selected = cc::AST_TYPE_UNSIGNED_LONG_LONG;
    } else {
        selected = cc::AST_TYPE_UNSIGNED_LONG;
    }
    c->t_size = cc::type_basic(selected); /* LLP64: unsigned long long */
    int selected_2;
    if (o->target == pp::PP_WIN64) {
        selected_2 = cc::AST_TYPE_LONG_LONG;
    } else {
        selected_2 = cc::AST_TYPE_LONG;
    }
    c->t_ptrdiff = cc::type_basic(selected_2);
    if (o->short_wchar || o->target == pp::PP_WIN64) {
        c->t_wchar = cc::type_basic(cc::AST_TYPE_UNSIGNED_SHORT);
    } else if (o->target != pp::PP_LINUX_AARCH64) {
        c->t_wchar = cc::type_basic(cc::AST_TYPE_INT);
    } else {
        c->t_wchar = cc::type_basic(cc::AST_TYPE_UNSIGNED_INT);
    }
    c->t_char16 = cc::type_basic(cc::AST_TYPE_UNSIGNED_SHORT);
    c->t_char32 = cc::type_basic(cc::AST_TYPE_UNSIGNED_INT);
    c->id_func =
        common::intern_copy("__func__\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0", 8);
    c->id_FUNCTION =
        common::intern_copy("__FUNCTION__\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0", 12);
    c->id_PRETTY = common::intern_copy(
        "__PRETTY_FUNCTION__\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0", 19);
    c->id_null[0] =
        common::intern_copy("_Nonnull\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0", 8);
    c->id_null[1] =
        common::intern_copy("_Nullable\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0", 9);
    c->id_null[2] = common::intern_copy(
        "_Null_unspecified\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0", 17);
    c->id_null[3] = common::intern_copy(
        "_Nullable_result\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0", 16);
    c->depth = 0;
    /* predeclared: __builtin_va_list, __int128_t, __uint128_t */
    {
        uint32_t s;
        cc::ast_qualified_type vl;

        if (o->target == pp::PP_DARWIN || o->target == pp::PP_WIN64) {
            vl = cc::type_pointer(
                c,
                cc::type_basic(
                    cc::AST_TYPE_CHAR)); /* Windows x64: the Microsoft va_list */
        } else if (PP_IS_WASM(o->target)) {
            vl = cc::type_pointer(c, cc::type_basic(cc::AST_TYPE_VOID));
        } else if (o->target == pp::PP_LINUX_X86_64) {
            /* System V: struct __va_list_tag { unsigned gp_offset, fp_offset; void *overflow_arg_area,
			   *reg_save_area; } __builtin_va_list[1] */
            uint32_t ti = cc::tag_new(
                c, cc::AST_TYPE_STRUCT,
                common::intern_copy(
                    "__va_list_tag\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0", 13),
                0);
            cc::tag *r = &c->tags[ti];
            cc::ast_qualified_type vp =
                cc::type_pointer(c, cc::type_basic(cc::AST_TYPE_VOID));

            r->f = static_cast<cc::field *>(
                cc::heap_allocate(c, 4 * sizeof(cc::field)));
            memset(r->f, 0, 4 * sizeof(cc::field));
            r->nfield = 4;
            r->f[0].ty = r->f[1].ty = cc::type_basic(cc::AST_TYPE_UNSIGNED_INT);
            r->f[2].ty = r->f[3].ty = vp;
            cc::layout_record(c, r, nullptr, nullptr);
            r->flags |= cc::AST_RECORD_FLAG_COMPLETE;
            c->valist_tag = ti;
            vl = cc::type_array(c, AST_QUALIFIED_TYPE(r->ty, 0), 1, 0);
        } else {
            /* struct __va_list { void *__stack, *__gr_top, *__vr_top; int __gr_offs, __vr_offs; } */
            uint32_t ti =
                cc::tag_new(c, cc::AST_TYPE_STRUCT,
                            common::intern_copy(
                                "__va_list\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0", 9),
                            0);
            cc::tag *r = &c->tags[ti];
            cc::ast_qualified_type vp =
                cc::type_pointer(c, cc::type_basic(cc::AST_TYPE_VOID));

            r->f = static_cast<cc::field *>(
                cc::heap_allocate(c, 5 * sizeof(cc::field)));
            memset(r->f, 0, 5 * sizeof(cc::field));
            r->nfield = 5;
            r->f[0].ty = r->f[1].ty = r->f[2].ty = vp;
            r->f[3].ty = r->f[4].ty = cc::type_basic(cc::AST_TYPE_INT);
            cc::layout_record(c, r, nullptr, nullptr);
            r->flags |= cc::AST_RECORD_FLAG_COMPLETE;
            c->valist_tag = ti;
            vl = AST_QUALIFIED_TYPE(r->ty, 0);
        }
        c->t_valist = vl;
        s = cc::symbol_new(
            c, cc::AST_SYMBOL_TYPEDEF,
            common::intern_copy(
                "__builtin_va_list\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0", 17),
            vl, 0);
        cc::symbol_bind(c, s);
        if (o->target ==
            pp::PP_WIN64) { /* clang: the Microsoft va_list on every x86-64 OS (Linux: ms_valist_typedef) */
            s = cc::symbol_new(
                c, cc::AST_SYMBOL_TYPEDEF,
                common::intern_copy(
                    "__builtin_ms_va_list\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0", 20),
                cc::type_pointer(c, cc::type_basic(cc::AST_TYPE_CHAR)), 0);
            cc::symbol_bind(c, s);
        }
        s = cc::symbol_new(
            c, cc::AST_SYMBOL_TYPEDEF,
            common::intern_copy("__int128_t\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0",
                                10),
            cc::type_basic(cc::AST_TYPE_INT128), 0);
        cc::symbol_bind(c, s);
        s = cc::symbol_new(
            c, cc::AST_SYMBOL_TYPEDEF,
            common::intern_copy("__uint128_t\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0",
                                11),
            cc::type_basic(cc::AST_TYPE_UINT128), 0);
        cc::symbol_bind(c, s);
        /* Clang exposes these builtin types even without +sve: libc uses them
		   in declarations. They are distinct sizeless types, not fixed vectors. */
        if (o->target == pp::PP_LINUX_AARCH64 || o->target == pp::PP_DARWIN) {
            static const auto names = std::to_array<const char *const>(
                {"__SVInt8_t", "__SVInt16_t", "__SVInt32_t", "__SVInt64_t",
                 "__SVUint8_t", "__SVUint16_t", "__SVUint32_t", "__SVUint64_t",
                 "__SVFloat16_t", "__SVFloat32_t", "__SVFloat64_t",
                 "__SVBfloat16_t", "__SVMfloat8_t", "__SVBool_t",
                 "__SVCount_t"});

            for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
                uint32_t name = common::intern_cstr(names[i]);
                /* Sizeless to the language (sizeof is an error); the size is the
				   emitter's frame slot: the architectural maximum, a 2048-bit Z
				   register or its 256-bit predicate. */
                bool pred = i >= 13;
                unsigned int selected_3;
                if (pred) {
                    selected_3 = 2u;
                } else {
                    selected_3 = 16u;
                }
                unsigned int selected_4;
                if (pred) {
                    selected_4 = 32u;
                } else {
                    selected_4 = 256u;
                }
                cc::ctype t = {.kind = cc::AST_TYPE_SVE_BUILTIN,
                               .align = selected_3,
                               .size = selected_4,
                               .aux = name};

                s = cc::symbol_new(
                    c, cc::AST_SYMBOL_TYPEDEF, name,
                    AST_QUALIFIED_TYPE(cc::type_intern(c, &t), 0), 0);
                cc::symbol_bind(c, s);
            }
        }
    }
}

/* the tables back to the thread, zeroed up to what the TU used (+ one element) */
CC_PRIVATE void translation_unit_free(cc::Context *c)
{
#define CC_TRANSLATION_UNIT_USED_BYTES(n, a) (((size_t)(n) + 2) * sizeof(*(a)))
    port::job_region_release(&cc::regions[0],
                             CC_TRANSLATION_UNIT_USED_BYTES(c->nty, c->ty));
    port::job_region_release(
        &cc::regions[1], CC_TRANSLATION_UNIT_USED_BYTES(c->nparams, c->params));
    port::job_region_release(&cc::regions[2],
                             CC_TRANSLATION_UNIT_USED_BYTES(c->ntag, c->tags));
    port::job_region_release(&cc::regions[3],
                             CC_TRANSLATION_UNIT_USED_BYTES(c->nsym, c->syms));
    port::job_region_release(
        &cc::regions[4], CC_TRANSLATION_UNIT_USED_BYTES(c->nnode, c->nodes));
    /* cc_id_list_freeze copies 16-byte blocks: up to 3 words past nlist */
    port::job_region_release(&cc::regions[5], CC_TRANSLATION_UNIT_USED_BYTES(
                                                  c->nlist + 1, c->lists));
    port::job_region_release(
        &cc::regions[6], CC_TRANSLATION_UNIT_USED_BYTES(c->nipool, c->ipool));
    port::job_region_release(
        &cc::regions[7], CC_TRANSLATION_UNIT_USED_BYTES(c->nfpool, c->fpool));
    port::job_region_release(&cc::regions[8],
                             CC_TRANSLATION_UNIT_USED_BYTES(c->nstr, c->strs));
    port::job_region_release(
        &cc::regions[9], CC_TRANSLATION_UNIT_USED_BYTES(c->nlabel, c->labels));
    port::job_region_release(&cc::regions[10],
                             CC_TRANSLATION_UNIT_USED_BYTES(c->nattr, c->attr));
    port::job_region_release(&cc::regions[11],
                             CC_TRANSLATION_UNIT_USED_BYTES(c->nasm, c->asms));
    port::job_region_release(
        &cc::regions[12],
        VJOB_REGION_SCRATCH); /* a stack: written before read */
    port::job_region_release(&cc::regions[13], CC_TRANSLATION_UNIT_USED_BYTES(
                                                   c->ntoplevel, c->toplevel));
    port::job_region_release(
        &cc::regions[14], CC_TRANSLATION_UNIT_USED_BYTES(c->ntlasm, c->tlasm));
#if VCC_ASAN
    VASAN_UNPOISON(c->heap, (size_t)(c->heap_poisoned - c->heap));
#endif
    port::job_region_release(&cc::regions[15],
                             static_cast<size_t>(c->hp - c->heap) + 64);
    port::job_region_release(&cc::regions[16],
                             (static_cast<size_t>(c->nty) + 2) * 8 *
                                 sizeof(*c->ptrc)); /* indexed by qty */
    port::job_region_release(&cc::regions[17],
                             CC_TRANSLATION_UNIT_USED_BYTES(
                                 c->nnode, c->span)); /* indexed by node */
    port::job_region_release(&cc::regions[18],
                             CC_TRANSLATION_UNIT_USED_BYTES(c->nlzt, c->lzt));
    port::job_region_release(&cc::regions[19],
                             CC_TRANSLATION_UNIT_USED_BYTES(c->nlzf, c->lzf));
    port::job_region_release(&cc::regions[20],
                             static_cast<size_t>(c->nlzs) + 64);
    port::job_region_release(&cc::regions[21],
                             CC_TRANSLATION_UNIT_USED_BYTES(
                                 c->nnode, c->paren)); /* indexed by node */
    free(c->cases);
    free(c->pweak);
    free(c->utd);
    free(c->rtq);
#undef CC_TRANSLATION_UNIT_USED_BYTES
    port::job_region_pool_give(&cc::region_pool, cc::regions);
    cc::regions = nullptr;
}

static void tables_init()
{
    cc::replay_coverage_init();
    cc::keyword_table_init();
    cc::builtin_table_init();
    cc::attribute_table_init();
}

/* a translation unit's tables for a front end that builds the AST itself
   (frontend/c/ast-builder.cpp): no tokens, no parse */
CC_PRIVATE cc::Context *translation_unit_open(pp::Context *p,
                                              const cc::Options *o)
{
    static pthread_once_t once = PTHREAD_ONCE_INIT;
    auto *c = static_cast<cc::Context *>(malloc(sizeof(cc::Context)));

    if (!c)
        common::out_of_memory();
    pthread_once(&once, cc::tables_init);
    cc::keyword_map = cc::keyword_map_gnu;
    cc::translation_unit_init(c, p, o);
    return c;
}

CC_PRIVATE void translation_unit_close(cc::Context *c)
{
    cc::translation_unit_free(c);
    free(c->tyb);
    free(c);
}

int translation_unit_run(pp::Context *p, const cc::Options *o)
{
    static pthread_once_t once = PTHREAD_ONCE_INIT;
    auto *c = static_cast<cc::Context *>(malloc(sizeof(cc::Context)));
    int errors;

    pthread_once(&once, cc::tables_init); /* vccd runs TUs on many threads */
    if (o->std == 23) {
        cc::keyword_map = cc::keyword_map_c23;
    } else if (o->strict_std) {
        cc::keyword_map = cc::keyword_map_iso;
    } else {
        cc::keyword_map = cc::keyword_map_gnu;
    } /* the TU's keywords (this thread parses it) */
    cc::translation_unit_init(c, p, o);
    if (getenv("VCC_TEST_DELAYED_BUG") != nullptr)
        [[unlikely]] /* test hook: vcc-driver.py */
        cc::report_delayed_bug(c, 0, "VCC_TEST_DELAYED_BUG");
    if (getenv("VCC_TEST_VBUG") != nullptr)
        [[unlikely]] /* test hook: vcc-driver.py, an internal error in a job */
        VBUG("VCC_TEST_VBUG");
    c->drb = nullptr, c->ndrb = c->cdrb = 0;
    if (cc::replay_coverage_is_active())
        cc::replay_coverage_boundary(c), c->ndrb = 0; /* (allocates) */
    cc::replay_region_begin(c);
    if (o->field_uses) [[unlikely]]
        cc::field_uses_begin(c, o->field_uses);
    if (!setjmp(c->bail)) {
        driver::declaration_cache_begin(c);
        cc::token_fetch(c, &c->tk[0]);
        c->ntk = 1;
        cc::translation_unit_parse(c);
        cc::lazy_body_closure(c);
        if (c->npweak) [[unlikely]]
            cc::pragma_weak_finish(c);
        /* clang: a tentative definition of a never completed struct/union/enum */
        for (uint32_t i = 1; i < c->nsym; i++) {
            const cc::sym *y = &c->syms[i];

            if ((y->flags &
                 (cc::AST_SYMBOL_FLAG_TENTATIVE | cc::AST_SYMBOL_FLAG_DEFINED |
                  cc::AST_SYMBOL_FLAG_INVALID)) ==
                    cc::AST_SYMBOL_FLAG_TENTATIVE &&
                y->kind == cc::AST_SYMBOL_VARIABLE &&
                (cc::type_is_record(c, y->ty) ||
                 AST_TYPE_KIND(c, y->ty) == cc::AST_TYPE_ENUM) &&
                !cc::type_complete(c, y->ty) &&
                cc::symbol_lookup(c, y->name) == i) {
                cc::report_error(c, y->loc,
                                 "tentative definition has type '%s' that is "
                                 "never completed",
                                 cc::tyname(c, y->ty));
                cc::report_note(c, c->tags[AST_TYPE(c, y->ty)->aux].loc,
                                "forward declaration of '%s'",
                                cc::tyname(c, y->ty));
            }
        }
        cc::unused_statics_report(c);
        cc::unused_typedefs_report(c);
        if (o->lint) [[unlikely]]
            cc::lint_naming_report(c);
    }
    cc::report_delayed_bug_check(c);
    if (o->dump_layouts && !c->errors)
        cc::layout_check(c);
    if (o->emit && !c->errors && !pp::error_count(p))
        c->errors += codegen_unit_emit(c, o);
    if (c->field_uses) [[unlikely]]
        cc::field_uses_finish(c);
    errors = c->errors;
    if (c->drb)
        cc::replay_coverage_finish(c);
    cc::replay_region_end(c);
    driver::declaration_cache_end(c);
    cc::translation_unit_free(c);
    free(c->tyb);
    free(c);
    return errors;
}

/* ---------------- translation unit ---------------- */

CC_PRIVATE void translation_unit_parse(cc::Context *c)
{
    cc::RecoveryPoint r;

    if (CC_RECOVERY_ARM(c, &r))
        cc::recovery_restore(
            c, &r,
            cc::CC_RECOVERY_TOP_LEVEL); /* after a parse error: on with the next declaration */
    for (;;) {
        if (c->dr_on) [[unlikely]]
            cc::replay_region_close(
                c); /* (a recording open; before a snapshot can be taken) */
        driver::declaration_cache_boundary(c);
        if (c->drb) [[unlikely]]
            cc::replay_coverage_boundary(c);
        if (c->dr && cc::replay_boundary(c)) [[unlikely]]
            continue; /* replayed: at a boundary again */
        if (cc::token_is(c, lex::LEX_TOKEN_EOF))
            break;
        if (cc::token_is(c, lex::LEX_TOKEN_SEMICOLON)) {
            CC_REPORT_EXTENSION_DELETE(c, ";", cc::tok(c)->flags, "extra-semi",
                                       cc::warning_group_pedantic,
                                       cc::tok(c)->loc,
                                       "extra ';' outside of a function");
            cc::next(c);
            continue;
        }
        if (cc::token_is(c, lex::LEX_TOKEN_RIGHT_BRACE)) [[unlikely]] {
            cc::report_error(c, cc::tok(c)->loc,
                             "extraneous closing brace ('}')");
            cc::next(c);
            continue;
        }
        if (cc::token_is_keyword(c, cc::KW___extension__)) {
            cc::next(c);
            continue;
        }
        if (cc::token_at_asm(c)) {
            c->tlasm[c->ntlasm++] = cc::asm_statement_parse(c, true);
            continue;
        }
        cc::declaration_parse(c, nullptr, true);
        c->ndops = 0;
    }
    CC_RECOVERY_POP(c, &r);
}

} // namespace cc
