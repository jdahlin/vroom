/* vcc front end: the per-TU tables and the entry points (cc_translation_unit_init, cc_translation_unit_run, cc_translation_unit_free), the translation unit */
module;

#include "port/jump.h"
#include <array>
#include <setjmp.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "common/asan.h"
#include "common/fail.h"
#include "port/job-regions.h"
#include "port/sync.h"

module cc;

import :internal;

extern "C++" {

namespace cc
{

/* the per-TU tables, mapped once and reused (cc_translation_unit_init takes a set, cc_translation_unit_free gives it back) */
static port::JobRegionPool region_pool = VJOB_REGION_POOL_INIT(22);
static thread_local port::JobRegion *regions;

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
        common::asan_poison(c->heap_poisoned,
                            (size_t)(stop - c->heap_poisoned));
    c->heap_poisoned = stop;
#else
    (void)c, (void)end;
#endif
}

void *heap_allocate(cc::Context *c, size_t n)
{
    char *r = nullptr;
    n = (n + 15) & ~static_cast<size_t>(15);
    if (c->hp + n > c->hend) [[unlikely]]
        cc::report_fatal(c, c->previous.loc,
                         "translation unit too large (front-end heap full)");
    r = c->hp;
    c->hp += n;
    common::asan_unpoison(
        r, n); /* (a declaration-cache snapshot copies the padding) */
    cc::heap_poison_ahead(c, c->hp);
    return r;
}

void *HeapTableAllocator::allocate(size_t bytes) const
{
    return cc::heap_allocate(cc::context_of(context), bytes);
}

void *HeapTableAllocator::allocate_zeroed(size_t bytes) const
{
    void *p = cc::heap_allocate(cc::context_of(context), bytes);
    memset(p, 0, bytes);
    return p;
}

/* ---------------- driver ---------------- */

void translation_unit_init(cc::Context *c, pp::Context *p, const cc::Options *o)
{
    memset(static_cast<void *>(c), 0, sizeof(*c));
    c->ptr_lo = 1;
    c->p = p;
    c->ext_off = -1; /* (cc_extension_is_enabled: computed at its first use) */
    c->o = o;
    /* a set this thread's last TU still holds: that job failed out of
       translation_unit_run (job_fail's longjmp) before translation_unit_free.
       Back to the pool, its regions marked busy are mapped afresh */
    if (cc::regions)
        port::job_region_pool_give(&cc::region_pool, cc::regions);
    cc::regions = port::job_region_pool_take(&cc::region_pool);
    c->types.ty = static_cast<cc::Ctype *>(port::job_region_acquire(
        &cc::regions[0], static_cast<size_t>(1) << 30, "cc.ty"));
    c->types.params =
        static_cast<cc::AstQualifiedType *>(port::job_region_acquire(
            &cc::regions[1], static_cast<size_t>(1) << 28, "cc.params"));
    c->types.tags = static_cast<cc::Tag *>(port::job_region_acquire(
        &cc::regions[2], static_cast<size_t>(1) << 28, "cc.tags"));
    c->syms = static_cast<cc::Sym *>(port::job_region_acquire(
        &cc::regions[3], static_cast<size_t>(1) << 30, "cc.syms"));
    c->nodes = static_cast<cc::Node *>(port::job_region_acquire(
        &cc::regions[4], static_cast<size_t>(1) << 32, "cc.nodes"));
    c->lists = static_cast<uint32_t *>(port::job_region_acquire(
        &cc::regions[5], static_cast<size_t>(1) << 30, "cc.lists"));
    c->ipool = static_cast<I128 *>(port::job_region_acquire(
        &cc::regions[6], static_cast<size_t>(1) << 30, "cc.ipool"));
    c->fpool = static_cast<double *>(port::job_region_acquire(
        &cc::regions[7], static_cast<size_t>(1) << 26, "cc.fpool"));
    c->strs = static_cast<Cstr *>(port::job_region_acquire(
        &cc::regions[8], static_cast<size_t>(1) << 28, "cc.strs"));
    c->labels = static_cast<Label *>(port::job_region_acquire(
        &cc::regions[9], static_cast<size_t>(1) << 26, "cc.labels"));
    c->attr = static_cast<Attrs *>(port::job_region_acquire(
        &cc::regions[10], static_cast<size_t>(1) << 28, "cc.attr"));
    c->asms = static_cast<AstAsmStatement *>(port::job_region_acquire(
        &cc::regions[11], static_cast<size_t>(1) << 28, "cc.asms"));
    c->sstack = static_cast<uint32_t *>(port::job_region_acquire(
        &cc::regions[12], static_cast<size_t>(1) << 28, "cc.sstack"));
    c->toplevel = static_cast<uint32_t *>(port::job_region_acquire(
        &cc::regions[13], static_cast<size_t>(1) << 26, "cc.toplevel"));
    c->tlasm = static_cast<uint32_t *>(port::job_region_acquire(
        &cc::regions[14], static_cast<size_t>(1) << 24, "cc.tlasm"));
    c->heap = c->hp = static_cast<char *>(port::job_region_acquire(
        &cc::regions[15], static_cast<size_t>(1) << 31, "cc.heap"));
    c->ptrc = static_cast<uint32_t *>(port::job_region_acquire(
        &cc::regions[16], static_cast<size_t>(1) << 30, "cc.ptrc"));
    c->span = static_cast<diag::Span *>(port::job_region_acquire(
        &cc::regions[17], static_cast<size_t>(1) << 31, "cc.span"));
    c->lzt = static_cast<cc::LazyToken *>(port::job_region_acquire(
        &cc::regions[18], static_cast<size_t>(1) << 32, "cc.lzt"));
    c->lzf = static_cast<cc::LazyFunction *>(port::job_region_acquire(
        &cc::regions[19], static_cast<size_t>(1) << 28, "cc.lzf"));
    c->lzs = static_cast<char *>(port::job_region_acquire(
        &cc::regions[20], static_cast<size_t>(1) << 31, "cc.lzs"));
    c->paren = static_cast<cc::NodeParentheses *>(port::job_region_acquire(
        &cc::regions[21], static_cast<size_t>(1) << 30, "cc.paren"));
    c->hend = c->heap + (static_cast<size_t>(1) << 31);
#if VCC_ASAN
    c->heap_poisoned = c->heap;
#endif
    cc::heap_poison_ahead(c, c->heap);
    c->capdops = 4096;
    c->dops = static_cast<cc::DeclaratorOperation *>(
        cc::heap_allocate(c, c->capdops * sizeof(cc::DeclaratorOperation)));
    c->ndops = 0;
    cc::record_scratch_thread.n = 0;
    const cc::HeapTableAllocator heap{c};
    c->string_index = cc::HeapIndex(heap);
    c->psabi_calls = decltype(c->psabi_calls)(heap);
    c->prototype_tags = decltype(c->prototype_tags)(heap);
    c->type_index = cc::HeapIndex(heap);
    c->type_index.reserve(1 << 13);
    c->function_type_index = cc::HeapIndex(heap);
    c->function_type_index.reserve(1 << 11);
    /* index 0 of every table is "none" */
    c->nsym = c->nnode = c->types.ntag = c->nlabel = c->nattr = c->nstr = 1;
    memset(c->cplx, 0, sizeof(c->cplx));
    c->nlist = 1;
    /* basic types: index == kind */
    for (int k = 0; k < cc::AstTypePointer; k++) {
        cc::Ctype t = {.kind = static_cast<uint8_t>(k),
                       .align = cc::basic_types[k].align,
                       .size = cc::basic_types[k].size};

        /* Microsoft x64 represents long double as binary64, like Darwin;
           MinGW x64 keeps x87's extended representation. */
        if (k == cc::AstTypeLongDouble &&
            (o->target == pp::PpDarwin || o->microsoft_abi))
            t.size = 8, t.align = 8;
        if (k == cc::AstTypeLongDouble && pp::target_is_wasm(o->target) &&
            o->emscripten)
            t.align = 8; /* emscripten: binary128, 8-byte aligned */
        if ((k == cc::AstTypeLong || k == cc::AstTypeUnsignedLong) &&
            (pp::target_is_windows(o->target) || o->target == pp::PpWasm32))
            t.size = 4, t.align = 4; /* LLP64, ILP32 */
        c->types.ty[k] = t;
        c->types.ty[k].canon = static_cast<uint32_t>(k);
        c->types.nty++;
    }
    for (uint32_t k = 1; k < cc::AstTypePointer;
         k++) /* make them findable by cc_type_intern */
        c->type_index.insert(cc::type_hash(&c->types.ty[k]), k);
    int selected = 0;
    if (pp::target_is_windows(o->target)) {
        selected = cc::AstTypeUnsignedLongLong;
    } else {
        selected = cc::AstTypeUnsignedLong;
    }
    c->t_size = cc::type_basic(selected); /* LLP64: unsigned long long */
    int selected_2 = 0;
    if (pp::target_is_windows(o->target)) {
        selected_2 = cc::AstTypeLongLong;
    } else {
        selected_2 = cc::AstTypeLong;
    }
    c->t_ptrdiff = cc::type_basic(selected_2);
    if (o->short_wchar || pp::target_is_windows(o->target)) {
        c->t_wchar = cc::type_basic(cc::AstTypeUnsignedShort);
    } else if (o->target != pp::PpLinuxAarch64) {
        c->t_wchar = cc::type_basic(cc::AstTypeInt);
    } else {
        c->t_wchar = cc::type_basic(cc::AstTypeUnsignedInt);
    }
    c->t_char16 = cc::type_basic(cc::AstTypeUnsignedShort);
    c->t_char32 = cc::type_basic(cc::AstTypeUnsignedInt);
    c->id_func =
        port::intern_copy("__func__\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0", 8);
    c->id_ms_va_start =
        port::intern_copy("__va_start\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0", 10);
    c->id_function =
        port::intern_copy("__FUNCTION__\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0", 12);
    c->id_pretty = port::intern_copy(
        "__PRETTY_FUNCTION__\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0", 19);
    c->id_null[0] =
        port::intern_copy("_Nonnull\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0", 8);
    c->id_null[1] =
        port::intern_copy("_Nullable\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0", 9);
    c->id_null[2] = port::intern_copy(
        "_Null_unspecified\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0", 17);
    c->id_null[3] = port::intern_copy(
        "_Nullable_result\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0", 16);
    c->depth = 0;
    /* predeclared: __builtin_va_list, __int128_t, __uint128_t */
    {
        uint32_t s = 0;
        cc::AstQualifiedType vl = 0;

        if (o->target == pp::PpDarwin || pp::target_is_windows(o->target)) {
            vl = cc::type_pointer(
                c,
                cc::type_basic(
                    cc::AstTypeChar)); /* Windows x64: the Microsoft va_list */
        } else if (pp::target_is_wasm(o->target)) {
            vl = cc::type_pointer(c, cc::type_basic(cc::AstTypeVoid));
        } else if (o->target == pp::PpLinuxX8664) {
            /* System V: struct __va_list_tag { unsigned gp_offset, fp_offset; void *overflow_arg_area,
			   *reg_save_area; } __builtin_va_list[1] */
            uint32_t ti = cc::tag_new(
                c, cc::AstTypeStruct,
                port::intern_copy(
                    "__va_list_tag\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0", 13),
                0);
            cc::Tag *r = &c->types.tags[ti];
            cc::AstQualifiedType vp =
                cc::type_pointer(c, cc::type_basic(cc::AstTypeVoid));

            r->f = static_cast<cc::Field *>(
                cc::heap_allocate(c, 4 * sizeof(cc::Field)));
            memset(r->f, 0, 4 * sizeof(cc::Field));
            r->nfield = 4;
            r->f[0].ty = r->f[1].ty = cc::type_basic(cc::AstTypeUnsignedInt);
            r->f[2].ty = r->f[3].ty = vp;
            cc::layout_record(c, r, nullptr, nullptr);
            r->flags |= cc::AstRecordFlagComplete;
            c->valist_tag = ti;
            vl = cc::type_array(c, cc::ast_qualified_type(r->ty, 0), 1, 0);
        } else {
            /* struct __va_list { void *__stack, *__gr_top, *__vr_top; int __gr_offs, __vr_offs; } */
            uint32_t ti =
                cc::tag_new(c, cc::AstTypeStruct,
                            port::intern_copy(
                                "__va_list\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0", 9),
                            0);
            cc::Tag *r = &c->types.tags[ti];
            cc::AstQualifiedType vp =
                cc::type_pointer(c, cc::type_basic(cc::AstTypeVoid));

            r->f = static_cast<cc::Field *>(
                cc::heap_allocate(c, 5 * sizeof(cc::Field)));
            memset(r->f, 0, 5 * sizeof(cc::Field));
            r->nfield = 5;
            r->f[0].ty = r->f[1].ty = r->f[2].ty = vp;
            r->f[3].ty = r->f[4].ty = cc::type_basic(cc::AstTypeInt);
            cc::layout_record(c, r, nullptr, nullptr);
            r->flags |= cc::AstRecordFlagComplete;
            c->valist_tag = ti;
            vl = cc::ast_qualified_type(r->ty, 0);
        }
        c->t_valist = vl;
        s = cc::symbol_new(
            c, cc::AstSymbolTypedef,
            port::intern_copy(
                "__builtin_va_list\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0", 17),
            vl, 0);
        cc::symbol_bind(c, s);
        if (pp::target_is_windows(
                o->target)) { /* clang: the Microsoft va_list on every x86-64 OS (Linux: ms_valist_typedef) */
            s = cc::symbol_new(
                c, cc::AstSymbolTypedef,
                port::intern_copy(
                    "__builtin_ms_va_list\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0", 20),
                cc::type_pointer(c, cc::type_basic(cc::AstTypeChar)), 0);
            cc::symbol_bind(c, s);
        }
        s = cc::symbol_new(
            c, cc::AstSymbolTypedef,
            port::intern_copy("__int128_t\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0", 10),
            cc::type_basic(cc::AstTypeInt128), 0);
        cc::symbol_bind(c, s);
        s = cc::symbol_new(
            c, cc::AstSymbolTypedef,
            port::intern_copy("__uint128_t\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0",
                              11),
            cc::type_basic(cc::AstTypeUint128), 0);
        cc::symbol_bind(c, s);
        /* WebAssembly's reference to a value of the host's: sizeless too */
        if (pp::target_is_wasm(o->target)) {
            cc::symbol_bind(c,
                            cc::symbol_new(c, cc::AstSymbolTypedef,
                                           port::intern_cstr("__externref_t"),
                                           cc::type_externref(c), 0));
        }
        /* Clang exposes these builtin types even without +sve: libc uses them
		   in declarations. They are distinct sizeless types, not fixed vectors. */
        if (pp::target_is_arm64(o->target)) {
            static const auto names = std::to_array<const char *const>(
                {"__SVInt8_t", "__SVInt16_t", "__SVInt32_t", "__SVInt64_t",
                 "__SVUint8_t", "__SVUint16_t", "__SVUint32_t", "__SVUint64_t",
                 "__SVFloat16_t", "__SVFloat32_t", "__SVFloat64_t",
                 "__SVBfloat16_t", "__SVMfloat8_t", "__SVBool_t",
                 "__SVCount_t"});

            for (size_t i = 0; i < std::size(names); i++) {
                uint32_t name = port::intern_cstr(names[i]);
                /* Sizeless to the language (sizeof is an error); the size is the
				   emitter's frame slot: the architectural maximum, a 2048-bit Z
				   register or its 256-bit predicate. */
                bool pred = i >= 13;
                unsigned int selected_3 = 0;
                if (pred) {
                    selected_3 = 2u;
                } else {
                    selected_3 = 16u;
                }
                unsigned int selected_4 = 0;
                if (pred) {
                    selected_4 = 32u;
                } else {
                    selected_4 = 256u;
                }
                cc::Ctype t = {.kind = cc::AstTypeSveBuiltin,
                               .align = selected_3,
                               .size = selected_4,
                               .aux = name};

                s = cc::symbol_new(
                    c, cc::AstSymbolTypedef, name,
                    cc::ast_qualified_type(cc::type_intern(c, &t), 0), 0);
                cc::symbol_bind(c, s);
            }
        }
    }
}

/* the tables back to the thread, zeroed up to what the TU used (+ one element) */
void translation_unit_free(cc::Context *c)
{
#define CC_TRANSLATION_UNIT_USED_BYTES(n, a) (((size_t)(n) + 2) * sizeof(*(a)))
    port::job_region_release(&cc::regions[0], CC_TRANSLATION_UNIT_USED_BYTES(
                                                  c->types.nty, c->types.ty));
    port::job_region_release(
        &cc::regions[1],
        CC_TRANSLATION_UNIT_USED_BYTES(c->types.nparams, c->types.params));
    port::job_region_release(
        &cc::regions[2],
        CC_TRANSLATION_UNIT_USED_BYTES(c->types.ntag, c->types.tags));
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
    common::asan_unpoison(c->heap, (size_t)(c->heap_poisoned - c->heap));
#endif
    port::job_region_release(&cc::regions[15],
                             static_cast<size_t>(c->hp - c->heap) + 64);
    port::job_region_release(&cc::regions[16],
                             (static_cast<size_t>(c->types.nty) + 2) * 8 *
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
    c->cases.release();
    c->pweak.release();
    c->in_image.release();
    free(c->utd);
    c->rtq.release();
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

/* the tables once in a process, whichever front end is first: a second
   tables_init would change them under a thread that parses */
void tables_ready()
{
    static port::Once once = PORT_ONCE_INIT;
    port::once(&once, cc::tables_init);
}

/* a translation unit's tables for a front end that builds the AST itself
   (frontend/c/ast-builder.cpp): no tokens, no parse */
cc::Context *translation_unit_open(pp::Context *p, const cc::Options *o)
{
    auto *c = static_cast<cc::Context *>(malloc(sizeof(cc::Context)));

    if (!c)
        common::out_of_memory();
    tables_ready();
    cc::keyword_map = cc::keyword_map_gnu;
    cc::translation_unit_init(c, p, o);
    return c;
}

void translation_unit_close(cc::Context *c)
{
    cc::translation_unit_free(c);
    free(c->tyb);
    free(c);
}

int translation_unit_run(pp::Context *p, const cc::Options *o,
                         cc::UnitEmit *emit)
{
    auto *c = static_cast<cc::Context *>(malloc(sizeof(cc::Context)));
    int errors = 0;

    tables_ready();
    if (o->std == 23) {
        cc::keyword_map = cc::keyword_map_c23;
    } else if (o->std == 89 && o->strict_std) {
        cc::keyword_map = cc::keyword_map_c89;
    } else if (o->std == 89) {
        cc::keyword_map = cc::keyword_map_gnu89;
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
    c->drb = {};
    if (cc::replay_coverage_is_active())
        c->drb.reserve(4096); /* (its memory: the coverage is on) */
    cc::replay_region_begin(c);
    if (!setjmp(c->bail)) {
        cc::declaration_cache_begin(c);
        cc::token_fetch(c, &c->tk[0]);
        c->ntk = 1;
        cc::translation_unit_parse(c);
        cc::lazy_body_closure(c);
        if (!c->pweak.empty()) [[unlikely]]
            cc::pragma_weak_finish(c);
        /* clang: a tentative definition of a never completed struct/union/enum */
        for (uint32_t i = 1; i < c->nsym; i++) {
            const cc::Sym *y = &c->syms[i];

            if ((y->flags &
                 (cc::AstSymbolFlagTentative | cc::AstSymbolFlagDefined |
                  cc::AstSymbolFlagInvalid)) == cc::AstSymbolFlagTentative &&
                y->kind == cc::AstSymbolVariable &&
                (cc::type_is_record(c, y->ty) ||
                 cc::type_kind(c, y->ty) == cc::AstTypeEnum) &&
                !cc::type_complete(c, y->ty) &&
                cc::symbol_lookup(c, y->name) == i) {
                cc::report_error(c, y->loc,
                                 "tentative definition has type '%s' that is "
                                 "never completed",
                                 cc::tyname(c, y->ty));
                cc::report_note(
                    c, c->types.tags[cc::type_at(c, y->ty)->aux].loc,
                    "forward declaration of '%s'", cc::tyname(c, y->ty));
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
        c->errors += emit(c, o);
    errors = c->errors;
    if (c->drb.data())
        cc::replay_coverage_finish(c);
    cc::replay_region_end(c);
    cc::declaration_cache_end(c);
    cc::translation_unit_free(c);
    free(c->tyb);
    free(c);
    return errors;
}

/* ---------------- translation unit ---------------- */

void translation_unit_parse(cc::Context *c)
{
    cc::RecoveryPoint r{};

    cc::recovery_save(c, &r);
    if (VSETJMP(r.jb))
        cc::recovery_restore(
            c, &r,
            cc::CcRecoveryTopLevel); /* after a parse error: on with the next declaration */
    for (;;) {
        if (c->dr_on) [[unlikely]]
            cc::replay_region_close(
                c); /* (a recording open; before a snapshot can be taken) */
        cc::declaration_cache_boundary(c);
        if (c->drb.data()) [[unlikely]]
            cc::replay_coverage_boundary(c);
        if (c->dr && cc::replay_boundary(c)) [[unlikely]]
            continue; /* replayed: at a boundary again */
        if (cc::token_is(c, lex::LexTokenEof))
            break;
        if (cc::token_is(c, lex::LexTokenSemicolon)) {
            cc::report_extension(cc::at_removable_token(c, ";"), "extra-semi",
                                 cc::warning_group_pedantic, cc::tok(c)->loc,
                                 "extra ';' outside of a function");
            cc::next(c);
            continue;
        }
        if (cc::token_is(c, lex::LexTokenRightBrace)) [[unlikely]] {
            cc::report_error(c, cc::tok(c)->loc,
                             "extraneous closing brace ('}')");
            cc::next(c);
            continue;
        }
        if (cc::token_is_keyword(c, cc::KW___extension__)) {
            cc::next(c);
            c->in_extension = 1;
            continue;
        }
        if (cc::token_at_asm(c)) {
            c->tlasm[c->ntlasm++] = cc::asm_statement_parse(c, true);
            continue;
        }
        cc::declaration_parse(c, nullptr, true);
        c->in_extension = 0;
        c->ndops = 0;
    }
    cc::recovery_pop(c, &r);
}

} // namespace cc

} // extern "C++"
