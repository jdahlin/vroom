/* vcc front end: scopes, binding and lookup of symbols and tags */
#include "cc-internal.h"

namespace cc
{

/* ---------------- scopes and symbols ---------------- */

CC_PRIVATE uint32_t *scope_slot(cc::Context *c, uint32_t **dir, uint32_t id)
{
    uint32_t **pg = &dir[id >> CC_DIRECTORY_BITS];

    if (unlikely(!*pg)) {
        *pg = static_cast<uint32_t *>(
            cc::heap_allocate(c, CC_DIRECTORY_PAGE * sizeof(uint32_t)));
        memset(*pg, 0, CC_DIRECTORY_PAGE * sizeof(uint32_t));
    }
    return &(*pg)[id & (CC_DIRECTORY_PAGE - 1)];
}

CC_PRIVATE void scope_open(cc::Context *c)
{
    if (c->depth >= 4095)
        cc::report_fatal(c, cc::tok(c)->loc, "scopes nested too deeply");
    c->smark[++c->depth] = c->nsstack;
}

/* the scope's bindings undone; chk: warn of its unused variables */
static inline __attribute__((always_inline)) void scope_pop(cc::Context *c,
                                                            bool chk)
{
    uint32_t m = c->smark[c->depth];

    /* (clang: none after an uncompilable error in the function, DefaultError warnings aside) */
    if (chk && c->depth > 0 && c->nsstack > m &&
        static_cast<uint32_t>(c->errors - c->fnerr) <= c->nconv - c->fnconv)
        cc::unused_variables_report(c, m);

    while (c->nsstack > m) {
        uint32_t s = c->sstack[--c->nsstack];
        cc::sym *y = &c->syms[s];

        /* (bind allocated the page) */
        uint32_t **selected;
        if (y->kind == cc::CC_SYMBOL_NAMESPACE_TAG) {
            selected = c->tdir;
        } else {
            selected = c->odir;
        }
        selected[y->name >> CC_DIRECTORY_BITS]
                [y->name & (CC_DIRECTORY_PAGE - 1)] = y->shadow;
    }
    c->depth--;
}

CC_PRIVATE void scope_close(cc::Context *c)
{
    cc::scope_pop(c, true);
}

/* a prototype's scope: parameters and tags, nothing to warn of */
CC_PRIVATE void scope_close_prototype(cc::Context *c)
{
    cc::scope_pop(c, false);
}

/* Save bindings from the defining parameter list for its function body. */
CC_PRIVATE void scope_prototype_bindings_save(cc::Context *c, uint32_t s)
{
    if (c->in_proto != 1)
        return;
    if (c->nptag == c->cptag) {
        uint32_t cap;
        if (c->cptag) {
            cap = c->cptag * 2;
        } else {
            cap = 16;
        }
        uint32_t *p = static_cast<uint32_t *>(
            cc::heap_allocate(c, static_cast<size_t>(cap) * sizeof(*p)));

        if (c->nptag)
            memcpy(p, c->ptag, static_cast<size_t>(c->nptag) * sizeof(*p));
        c->ptag = p;
        c->cptag = cap;
    }
    c->ptag[c->nptag++] = s;
}

CC_PRIVATE uint32_t symbol_new(cc::Context *c, int kind, uint32_t name,
                               cc::ast_qualified_type ty, uint32_t loc)
{
    uint32_t i = c->nsym++;
    cc::sym *s = &c->syms[i];

    memset(s, 0, sizeof(*s));
    s->kind = static_cast<uint8_t>(kind);
    s->name = name;
    s->ty = ty;
    s->loc = loc;
    s->depth = c->depth;
    return i;
}

/* bind s in the current scope */
CC_PRIVATE void symbol_bind(cc::Context *c, uint32_t s)
{
    cc::sym *y = &c->syms[s];
    uint32_t *slot;

    if (!y->name)
        return;
#ifdef VCC_REFACTOR
    if (unlikely(c->o->refactor) && y->kind == AST_SYMBOL_VARIABLE &&
        c->depth && !(y->flags & AST_SYMBOL_FLAG_GLOBAL) &&
        y->sc != AST_STORAGE_EXTERN)
        pp_refactor_binding(c->p, c->o->outfd,
                            y->flags & AST_SYMBOL_FLAG_PARAMETER ? 'P' : 'V',
                            y->loc, y->loc, y->name, false);
    if (unlikely(c->o->refactor) && !c->depth && y->kind == AST_SYMBOL_VARIABLE)
        pp_refactor_binding(c->p, c->o->outfd, 'D', y->loc, y->loc, y->name,
                            false);
    if (unlikely(c->o->refactor) && !c->depth &&
        y->kind == AST_SYMBOL_FUNCTION && y->sc == AST_STORAGE_STATIC)
        pp_refactor_binding(c->p, c->o->outfd, 'F', y->loc, y->loc, y->name,
                            false);
#endif
    uint32_t **selected;
    if (y->kind == cc::CC_SYMBOL_NAMESPACE_TAG) {
        selected = c->tdir;
    } else {
        selected = c->odir;
    }
    slot = cc::scope_slot(c, selected, y->name);
    y->shadow = *slot;
    y->depth = c->depth;
    *slot = s;
    c->sstack[c->nsstack++] = s;
}

/* in a lazy body (lazy.c): the file-scope binding visible at its definition */
static __attribute__((noinline)) uint32_t
lazy_body_visible_symbol(cc::Context *c, uint32_t s)
{
    while (s >= c->lz_wm && c->syms[s].depth == 0)
        s = c->syms[s].shadow;
    return s;
}

/* a lookup in a lazy body or while recording a region (frontend/c/replay.cpp) */
static __attribute__((noinline)) uint32_t symbol_lookup_slow(cc::Context *c,
                                                             int ns,
                                                             uint32_t id,
                                                             uint32_t s)
{
    if (c->dr_on)
        cc::replay_symbol_read(c, ns, id, s);
    if (c->lz_wm && s >= c->lz_wm) {
        return cc::lazy_body_visible_symbol(c, s);
    } else {
        return s;
    }
}

CC_PRIVATE uint32_t symbol_lookup(cc::Context *c, uint32_t id)
{
    uint32_t s = cc::scope_get(c->odir, id);

    return unlikely(c->lz_wm | c->dr_on) ? cc::symbol_lookup_slow(c, 0, id, s)
                                         : s;
}

CC_PRIVATE uint32_t tag_lookup(cc::Context *c, uint32_t id)
{
    uint32_t s = cc::scope_get(c->tdir, id);

    return unlikely(c->lz_wm | c->dr_on) ? cc::symbol_lookup_slow(c, 1, id, s)
                                         : s;
}

/*
 * x86-64 Linux: __builtin_ms_va_list, the Microsoft va_list (char *) of ms_abi functions, declared
 * where it is first named (cc_symbol_is_typedef_identifier) rather than with the TU's other builtin types, so that the
 * symbol numbers of a TU without it, and with them the code generator's local names, stay as they
 * were.  Windows declares it with __builtin_va_list (translation-unit.c).
 */
CC_PRIVATE __attribute__((noinline, cold)) bool
ms_valist_typedef(cc::Context *c, uint32_t id)
{
    uint32_t s;

    if (c->o->target != pp::PP_LINUX_X86_64 ||
        memcmp(common::intern_ents[id].s, "__builtin_ms_va_list", 20))
        return false;
    if (unlikely(c->dr_on))
        cc::replay_pragma_log(
            c, 2); /* (a declaration-cache region does not replay this) */
    s = cc::symbol_new(c, cc::AST_SYMBOL_TYPEDEF, id,
                       cc::type_pointer(c, cc::type_basic(cc::AST_TYPE_CHAR)),
                       0);
    cc::symbol_bind(c, s);
    return true;
}

} // namespace cc
