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
static void heap_poison_ahead(Context *c, char *end)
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

void *heap_allocate(Context *c, size_t n)
{
    char *r = nullptr;
    n = (n + 15) & ~static_cast<size_t>(15);
    if (c->hp + n > c->hend) [[unlikely]]
        report_fatal(c, c->previous.loc,
                     "translation unit too large (front-end heap full)");
    r = c->hp;
    c->hp += n;
    common::asan_unpoison(
        r, n); /* (a declaration-cache snapshot copies the padding) */
    heap_poison_ahead(c, c->hp);
    return r;
}

void *HeapTableAllocator::allocate(size_t bytes) const
{
    return heap_allocate(context_of(context), bytes);
}

void *HeapTableAllocator::allocate_zeroed(size_t bytes) const
{
    void *p = heap_allocate(context_of(context), bytes);
    memset(p, 0, bytes);
    return p;
}

/* ---------------- driver ---------------- */

void translation_unit_init(Context *c, pp::Context *p, const Options *o)
{
    memset(static_cast<void *>(c), 0, sizeof(*c));
    c->ptr_lo = 1;
    c->p = p;
    c->ext_off = -1; /* (cc_extension_is_enabled: computed at its first use) */
    c->o = o;
    /* a set this thread's last TU still holds: that job failed out of
       translation_unit_run (job_fail's longjmp) before translation_unit_free.
       Back to the pool, its regions marked busy are mapped afresh */
    if (regions)
        port::job_region_pool_give(&region_pool, regions);
    regions = port::job_region_pool_take(&region_pool);
    c->types.ty = static_cast<Ctype *>(port::job_region_acquire(
        &regions[0], static_cast<size_t>(1) << 30, "cc.ty"));
    c->types.params = static_cast<AstQualifiedType *>(port::job_region_acquire(
        &regions[1], static_cast<size_t>(1) << 28, "cc.params"));
    c->types.tags = static_cast<Tag *>(port::job_region_acquire(
        &regions[2], static_cast<size_t>(1) << 28, "cc.tags"));
    c->syms = static_cast<Sym *>(port::job_region_acquire(
        &regions[3], static_cast<size_t>(1) << 30, "cc.syms"));
    c->nodes = static_cast<Node *>(port::job_region_acquire(
        &regions[4], static_cast<size_t>(1) << 32, "cc.nodes"));
    c->lists = static_cast<uint32_t *>(port::job_region_acquire(
        &regions[5], static_cast<size_t>(1) << 30, "cc.lists"));
    c->ipool = static_cast<I128 *>(port::job_region_acquire(
        &regions[6], static_cast<size_t>(1) << 30, "cc.ipool"));
    c->fpool = static_cast<double *>(port::job_region_acquire(
        &regions[7], static_cast<size_t>(1) << 26, "cc.fpool"));
    c->strs = static_cast<Cstr *>(port::job_region_acquire(
        &regions[8], static_cast<size_t>(1) << 28, "cc.strs"));
    c->labels = static_cast<Label *>(port::job_region_acquire(
        &regions[9], static_cast<size_t>(1) << 26, "cc.labels"));
    c->attr = static_cast<Attrs *>(port::job_region_acquire(
        &regions[10], static_cast<size_t>(1) << 28, "cc.attr"));
    c->asms = static_cast<AstAsmStatement *>(port::job_region_acquire(
        &regions[11], static_cast<size_t>(1) << 28, "cc.asms"));
    c->sstack = static_cast<uint32_t *>(port::job_region_acquire(
        &regions[12], static_cast<size_t>(1) << 28, "cc.sstack"));
    c->toplevel = static_cast<uint32_t *>(port::job_region_acquire(
        &regions[13], static_cast<size_t>(1) << 26, "cc.toplevel"));
    c->tlasm = static_cast<uint32_t *>(port::job_region_acquire(
        &regions[14], static_cast<size_t>(1) << 24, "cc.tlasm"));
    c->heap = c->hp = static_cast<char *>(port::job_region_acquire(
        &regions[15], static_cast<size_t>(1) << 31, "cc.heap"));
    c->ptrc = static_cast<uint32_t *>(port::job_region_acquire(
        &regions[16], static_cast<size_t>(1) << 30, "cc.ptrc"));
    c->span = static_cast<diag::Span *>(port::job_region_acquire(
        &regions[17], static_cast<size_t>(1) << 31, "cc.span"));
    c->lzt = static_cast<LazyToken *>(port::job_region_acquire(
        &regions[18], static_cast<size_t>(1) << 32, "cc.lzt"));
    c->lzf = static_cast<LazyFunction *>(port::job_region_acquire(
        &regions[19], static_cast<size_t>(1) << 28, "cc.lzf"));
    c->lzs = static_cast<char *>(port::job_region_acquire(
        &regions[20], static_cast<size_t>(1) << 31, "cc.lzs"));
    c->paren = static_cast<NodeParentheses *>(port::job_region_acquire(
        &regions[21], static_cast<size_t>(1) << 30, "cc.paren"));
    c->hend = c->heap + (static_cast<size_t>(1) << 31);
#if VCC_ASAN
    c->heap_poisoned = c->heap;
#endif
    heap_poison_ahead(c, c->heap);
    c->capdops = 4096;
    c->dops = static_cast<DeclaratorOperation *>(
        heap_allocate(c, c->capdops * sizeof(DeclaratorOperation)));
    c->ndops = 0;
    record_scratch_thread.n = 0;
    const HeapTableAllocator heap{c};
    c->string_index = HeapIndex(heap);
    c->psabi_calls = decltype(c->psabi_calls)(heap);
    c->prototype_tags = decltype(c->prototype_tags)(heap);
    c->type_index = HeapIndex(heap);
    c->type_index.reserve(1 << 13);
    c->function_type_index = HeapIndex(heap);
    c->function_type_index.reserve(1 << 11);
    /* index 0 of every table is "none" */
    c->nsym = c->nnode = c->types.ntag = c->nlabel = c->nattr = c->nstr = 1;
    memset(c->cplx, 0, sizeof(c->cplx));
    c->nlist = 1;
    /* basic types: index == kind */
    for (int k = 0; k < AstTypePointer; k++) {
        Ctype t = {.kind = static_cast<uint8_t>(k),
                   .align = basic_types[k].align,
                   .size = basic_types[k].size};

        /* Microsoft x64 represents long double as binary64, like Darwin;
           MinGW x64 keeps x87's extended representation. */
        if (k == AstTypeLongDouble &&
            (o->target == pp::PpDarwin || o->microsoft_abi))
            t.size = 8, t.align = 8;
        if (k == AstTypeLongDouble && pp::target_is_wasm(o->target) &&
            o->emscripten)
            t.align = 8; /* emscripten: binary128, 8-byte aligned */
        if ((k == AstTypeLong || k == AstTypeUnsignedLong) &&
            (pp::target_is_windows(o->target) || o->target == pp::PpWasm32))
            t.size = 4, t.align = 4; /* LLP64, ILP32 */
        c->types.ty[k] = t;
        c->types.ty[k].canon = static_cast<uint32_t>(k);
        c->types.nty++;
    }
    for (uint32_t k = 1; k < AstTypePointer;
         k++) /* make them findable by cc_type_intern */
        c->type_index.insert(type_hash(&c->types.ty[k]), k);
    int selected = 0;
    if (pp::target_is_windows(o->target)) {
        selected = AstTypeUnsignedLongLong;
    } else {
        selected = AstTypeUnsignedLong;
    }
    c->t_size = type_basic(selected); /* LLP64: unsigned long long */
    int selected_2 = 0;
    if (pp::target_is_windows(o->target)) {
        selected_2 = AstTypeLongLong;
    } else {
        selected_2 = AstTypeLong;
    }
    c->t_ptrdiff = type_basic(selected_2);
    if (o->short_wchar || pp::target_is_windows(o->target)) {
        c->t_wchar = type_basic(AstTypeUnsignedShort);
    } else if (o->target != pp::PpLinuxAarch64) {
        c->t_wchar = type_basic(AstTypeInt);
    } else {
        c->t_wchar = type_basic(AstTypeUnsignedInt);
    }
    c->t_char16 = type_basic(AstTypeUnsignedShort);
    c->t_char32 = type_basic(AstTypeUnsignedInt);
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
        AstQualifiedType vl = 0;

        if (o->target == pp::PpDarwin || pp::target_is_windows(o->target)) {
            vl = type_pointer(
                c, type_basic(
                       AstTypeChar)); /* Windows x64: the Microsoft va_list */
        } else if (pp::target_is_wasm(o->target)) {
            vl = type_pointer(c, type_basic(AstTypeVoid));
        } else if (o->target == pp::PpLinuxX8664) {
            /* System V: struct __va_list_tag { unsigned gp_offset, fp_offset; void *overflow_arg_area,
			   *reg_save_area; } __builtin_va_list[1] */
            uint32_t ti = tag_new(
                c, AstTypeStruct,
                port::intern_copy(
                    "__va_list_tag\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0", 13),
                0);
            Tag *r = &c->types.tags[ti];
            AstQualifiedType vp = type_pointer(c, type_basic(AstTypeVoid));

            r->f = static_cast<Field *>(heap_allocate(c, 4 * sizeof(Field)));
            memset(r->f, 0, 4 * sizeof(Field));
            r->nfield = 4;
            r->f[0].ty = r->f[1].ty = type_basic(AstTypeUnsignedInt);
            r->f[2].ty = r->f[3].ty = vp;
            layout_record(c, r, nullptr, nullptr);
            r->flags |= AstRecordFlagComplete;
            c->valist_tag = ti;
            vl = type_array(c, ast_qualified_type(r->ty, 0), 1, 0);
        } else {
            /* struct __va_list { void *__stack, *__gr_top, *__vr_top; int __gr_offs, __vr_offs; } */
            uint32_t ti =
                tag_new(c, AstTypeStruct,
                        port::intern_copy(
                            "__va_list\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0", 9),
                        0);
            Tag *r = &c->types.tags[ti];
            AstQualifiedType vp = type_pointer(c, type_basic(AstTypeVoid));

            r->f = static_cast<Field *>(heap_allocate(c, 5 * sizeof(Field)));
            memset(r->f, 0, 5 * sizeof(Field));
            r->nfield = 5;
            r->f[0].ty = r->f[1].ty = r->f[2].ty = vp;
            r->f[3].ty = r->f[4].ty = type_basic(AstTypeInt);
            layout_record(c, r, nullptr, nullptr);
            r->flags |= AstRecordFlagComplete;
            c->valist_tag = ti;
            vl = ast_qualified_type(r->ty, 0);
        }
        c->t_valist = vl;
        s = symbol_new(
            c, AstSymbolTypedef,
            port::intern_copy(
                "__builtin_va_list\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0", 17),
            vl, 0);
        symbol_bind(c, s);
        if (pp::target_is_windows(
                o->target)) { /* clang: the Microsoft va_list on every x86-64 OS (Linux: ms_valist_typedef) */
            s = symbol_new(
                c, AstSymbolTypedef,
                port::intern_copy(
                    "__builtin_ms_va_list\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0", 20),
                type_pointer(c, type_basic(AstTypeChar)), 0);
            symbol_bind(c, s);
        }
        s = symbol_new(
            c, AstSymbolTypedef,
            port::intern_copy("__int128_t\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0", 10),
            type_basic(AstTypeInt128), 0);
        symbol_bind(c, s);
        s = symbol_new(c, AstSymbolTypedef,
                       port::intern_copy(
                           "__uint128_t\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0", 11),
                       type_basic(AstTypeUint128), 0);
        symbol_bind(c, s);
        /* WebAssembly's reference to a value of the host's: sizeless too */
        if (pp::target_is_wasm(o->target)) {
            symbol_bind(c, symbol_new(c, AstSymbolTypedef,
                                      port::intern_cstr("__externref_t"),
                                      type_externref(c), 0));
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
                Ctype t = {.kind = AstTypeSveBuiltin,
                           .align = selected_3,
                           .size = selected_4,
                           .aux = name};

                s = symbol_new(c, AstSymbolTypedef, name,
                               ast_qualified_type(type_intern(c, &t), 0), 0);
                symbol_bind(c, s);
            }
        }
    }
}

/* the tables back to the thread, zeroed up to what the TU used (+ one element) */
void translation_unit_free(Context *c)
{
#define CC_TRANSLATION_UNIT_USED_BYTES(n, a) (((size_t)(n) + 2) * sizeof(*(a)))
    port::job_region_release(
        &regions[0], CC_TRANSLATION_UNIT_USED_BYTES(c->types.nty, c->types.ty));
    port::job_region_release(
        &regions[1],
        CC_TRANSLATION_UNIT_USED_BYTES(c->types.nparams, c->types.params));
    port::job_region_release(&regions[2], CC_TRANSLATION_UNIT_USED_BYTES(
                                              c->types.ntag, c->types.tags));
    port::job_region_release(&regions[3],
                             CC_TRANSLATION_UNIT_USED_BYTES(c->nsym, c->syms));
    port::job_region_release(
        &regions[4], CC_TRANSLATION_UNIT_USED_BYTES(c->nnode, c->nodes));
    /* cc_id_list_freeze copies 16-byte blocks: up to 3 words past nlist */
    port::job_region_release(
        &regions[5], CC_TRANSLATION_UNIT_USED_BYTES(c->nlist + 1, c->lists));
    port::job_region_release(
        &regions[6], CC_TRANSLATION_UNIT_USED_BYTES(c->nipool, c->ipool));
    port::job_region_release(
        &regions[7], CC_TRANSLATION_UNIT_USED_BYTES(c->nfpool, c->fpool));
    port::job_region_release(&regions[8],
                             CC_TRANSLATION_UNIT_USED_BYTES(c->nstr, c->strs));
    port::job_region_release(
        &regions[9], CC_TRANSLATION_UNIT_USED_BYTES(c->nlabel, c->labels));
    port::job_region_release(&regions[10],
                             CC_TRANSLATION_UNIT_USED_BYTES(c->nattr, c->attr));
    port::job_region_release(&regions[11],
                             CC_TRANSLATION_UNIT_USED_BYTES(c->nasm, c->asms));
    port::job_region_release(
        &regions[12], VJOB_REGION_SCRATCH); /* a stack: written before read */
    port::job_region_release(&regions[13], CC_TRANSLATION_UNIT_USED_BYTES(
                                               c->ntoplevel, c->toplevel));
    port::job_region_release(
        &regions[14], CC_TRANSLATION_UNIT_USED_BYTES(c->ntlasm, c->tlasm));
#if VCC_ASAN
    common::asan_unpoison(c->heap, (size_t)(c->heap_poisoned - c->heap));
#endif
    port::job_region_release(&regions[15],
                             static_cast<size_t>(c->hp - c->heap) + 64);
    port::job_region_release(&regions[16],
                             (static_cast<size_t>(c->types.nty) + 2) * 8 *
                                 sizeof(*c->ptrc)); /* indexed by qty */
    port::job_region_release(&regions[17],
                             CC_TRANSLATION_UNIT_USED_BYTES(
                                 c->nnode, c->span)); /* indexed by node */
    port::job_region_release(&regions[18],
                             CC_TRANSLATION_UNIT_USED_BYTES(c->nlzt, c->lzt));
    port::job_region_release(&regions[19],
                             CC_TRANSLATION_UNIT_USED_BYTES(c->nlzf, c->lzf));
    port::job_region_release(&regions[20], static_cast<size_t>(c->nlzs) + 64);
    port::job_region_release(&regions[21],
                             CC_TRANSLATION_UNIT_USED_BYTES(
                                 c->nnode, c->paren)); /* indexed by node */
    c->cases.release();
    c->pweak.release();
    c->rtq.release();
#undef CC_TRANSLATION_UNIT_USED_BYTES
    port::job_region_pool_give(&region_pool, regions);
    regions = nullptr;
}

static void tables_init()
{
    replay_coverage_init();
    keyword_table_init();
    builtin_table_init();
    attribute_table_init();
}

/* the tables once in a process, whichever front end is first: a second
   tables_init would change them under a thread that parses */
void tables_ready()
{
    static port::Once once = PORT_ONCE_INIT;
    port::once(&once, tables_init);
}

/* what a unit has besides its tables' regions, in one allocation (which is
   never constructed: translation_unit_new sets what is read before it is
   written) */
struct TranslationUnit : Context {
    DeclarationCacheState declaration_cache{};
    std::array<TypeName, 8> type_names{};
};

static Context *translation_unit_new(pp::Context *p, const Options *o)
{
    auto *unit = static_cast<TranslationUnit *>(
        common::HeapAllocator::allocate(sizeof(TranslationUnit)));

    translation_unit_init(unit, p, o);
    unit->tyb = unit->type_names.data();
    unit->declaration_cache = {};
    unit->dc = &unit->declaration_cache;
    return unit;
}

/* a translation unit's tables for a front end that builds the AST itself
   (frontend/cplusplus/c/ast-builder.cpp): no tokens, no parse */
Context *translation_unit_open(pp::Context *p, const Options *o)
{
    tables_ready();
    keyword_map = keyword_map_gnu;
    return translation_unit_new(p, o);
}

void translation_unit_close(Context *c)
{
    translation_unit_free(c);
    common::HeapAllocator::release(static_cast<TranslationUnit *>(c));
}

int translation_unit_run(pp::Context *p, const Options *o, UnitEmit *emit)
{
    int errors = 0;

    tables_ready();
    if (o->std == 23) {
        keyword_map = keyword_map_c23;
    } else if (o->std == 89 && o->strict_std) {
        keyword_map = keyword_map_c89;
    } else if (o->std == 89) {
        keyword_map = keyword_map_gnu89;
    } else if (o->strict_std) {
        keyword_map = keyword_map_iso;
    } else {
        keyword_map = keyword_map_gnu;
    } /* the TU's keywords (this thread parses it) */
    Context *c = translation_unit_new(p, o);
    if (getenv("VCC_TEST_DELAYED_BUG") != nullptr)
        [[unlikely]] /* test hook: vcc-driver.py */
        report_delayed_bug(c, 0, "VCC_TEST_DELAYED_BUG");
    if (getenv("VCC_TEST_VBUG") != nullptr)
        [[unlikely]] /* test hook: vcc-driver.py, an internal error in a job */
        VBUG("VCC_TEST_VBUG");
    c->drb = {};
    if (replay_coverage_is_active())
        c->drb.reserve(4096); /* (its memory: the coverage is on) */
    replay_region_begin(c);
    if (!setjmp(c->bail)) {
        declaration_cache_begin(c);
        token_fetch(c, &c->tk[0]);
        c->ntk = 1;
        translation_unit_parse(c);
        lazy_body_closure(c);
        if (!c->pweak.empty()) [[unlikely]]
            pragma_weak_finish(c);
        /* clang: a tentative definition of a never completed struct/union/enum */
        for (uint32_t i = 1; i < c->nsym; i++) {
            const Sym *y = &c->syms[i];

            if ((y->flags & (AstSymbolFlagTentative | AstSymbolFlagDefined |
                             AstSymbolFlagInvalid)) == AstSymbolFlagTentative &&
                y->kind == AstSymbolVariable &&
                (type_is_record(c, y->ty) ||
                 type_kind(c, y->ty) == AstTypeEnum) &&
                !type_complete(c, y->ty) && symbol_lookup(c, y->name) == i) {
                report_error(c, y->loc,
                             "tentative definition has type '%s' that is "
                             "never completed",
                             tyname(c, y->ty));
                report_note(c, c->types.tags[type_at(c, y->ty)->aux].loc,
                            "forward declaration of '%s'", tyname(c, y->ty));
            }
        }
        unused_statics_report(c);
        unused_typedefs_report(c);
        if (o->lint) [[unlikely]]
            lint_naming_report(c);
    }
    report_delayed_bug_check(c);
    if (o->dump_layouts && !c->errors)
        layout_check(c);
    if (o->emit && !c->errors && !pp::error_count(p))
        c->errors += emit(c, o);
    errors = c->errors;
    if (c->drb.data())
        replay_coverage_finish(c);
    replay_region_end(c);
    declaration_cache_end(c);
    translation_unit_close(c);
    return errors;
}

/* ---------------- translation unit ---------------- */

void translation_unit_parse(Context *c)
{
    RecoveryPoint r{};

    recovery_save(c, &r);
    if (VSETJMP(r.jb))
        recovery_restore(
            c, &r,
            CcRecoveryTopLevel); /* after a parse error: on with the next declaration */
    for (;;) {
        if (c->dr_on) [[unlikely]]
            replay_region_close(
                c); /* (a recording open; before a snapshot can be taken) */
        declaration_cache_boundary(c);
        if (c->drb.data()) [[unlikely]]
            replay_coverage_boundary(c);
        if (c->dr && replay_boundary(c)) [[unlikely]]
            continue; /* replayed: at a boundary again */
        if (token_is(c, lex::LexTokenEof))
            break;
        if (token_is(c, lex::LexTokenSemicolon)) {
            report_extension(at_removable_token(c, ";"), "extra-semi",
                             warning_group_pedantic, tok(c)->loc,
                             "extra ';' outside of a function");
            next(c);
            continue;
        }
        if (token_is(c, lex::LexTokenRightBrace)) [[unlikely]] {
            report_error(c, tok(c)->loc, "extraneous closing brace ('}')");
            next(c);
            continue;
        }
        if (token_is_keyword(c, KW___extension__)) {
            next(c);
            c->in_extension = 1;
            continue;
        }
        if (token_at_asm(c)) {
            c->tlasm[c->ntlasm++] = asm_statement_parse(c, true);
            continue;
        }
        declaration_parse(c, nullptr, true);
        c->in_extension = 0;
        c->ndops = 0;
    }
    recovery_pop(c, &r);
}

} // namespace cc

} // extern "C++"
