/*
 * obj.c: the in-memory object (sections, frags, symbols, fixups; see obj.h)
 * and its layout.  Resolving fixups is per CPU (arch/<cpu>/obj/fixup.c),
 * writing the file per format (platform/linux/elf.cpp, platform/darwin/macho.cpp).
 */
#include <array>
#include "port/memory.h"
#include "common/literal.h"
#include "objimpl.h"
#include "port/job-regions.h"

constexpr auto FRAG_CAP =
    1u << 20; /* frag ids: sections grow up, subsections down */
#define ARENA_CAP ((size_t)1 << 32)
#define SYMS_CAP ((size_t)256 << 20)
#define FIX_CAP ((size_t)1 << 30)
#define SEC_CAP ((size_t)64 << 20)

namespace obj
{

void elf_error(obj::ElfObj *o, const char *fmt, ...)
{
    if (o->has_err)
        return;
    o->has_err = 1;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(o->err, sizeof o->err, fmt, ap);
    va_end(ap);
}

obj::ElfObj *elf_new()
{
    auto *o = static_cast<obj::ElfObj *>(obj::reserve(sizeof(obj::ElfObj)));
    o->arena.base = static_cast<uint8_t *>(obj::reserve(ARENA_CAP));
    o->arena.cap = ARENA_CAP;
    common::region_asan_start(&o->arena); /* (used: 0, a fresh mapping) */
    o->secs.base = static_cast<uint8_t *>(obj::reserve(SEC_CAP));
    o->secs.cap = SEC_CAP;
    common::region_asan_start(&o->secs); /* (used: 0, a fresh mapping) */
    o->frags.base =
        static_cast<uint8_t *>(obj::reserve(FRAG_CAP * sizeof(obj::ElfFrag)));
    o->frags.cap = FRAG_CAP * sizeof(obj::ElfFrag);
    o->syms.base = static_cast<uint8_t *>(obj::reserve(SYMS_CAP));
    o->syms.cap = SYMS_CAP;
    common::region_asan_start(&o->syms); /* (used: 0, a fresh mapping) */
    o->fixes.base = static_cast<uint8_t *>(obj::reserve(FIX_CAP));
    o->fixes.cap = FIX_CAP;
    common::region_asan_start(&o->fixes); /* (used: 0, a fresh mapping) */
    o->regs.base = static_cast<uint8_t *>(obj::reserve(SYMS_CAP));
    o->regs.cap = SYMS_CAP;
    common::region_asan_start(&o->regs); /* (used: 0, a fresh mapping) */
    o->machine = obj::EmAarch64;
    obj::elf_reset(o);
    return o;
}

void elf_free(obj::ElfObj *o)
{
    vregion_unpoison(&o->arena);
    vregion_unpoison(&o->secs);
    vregion_unpoison(&o->syms);
    vregion_unpoison(&o->fixes);
    vregion_unpoison(&o->regs);
    port::memory_unmap(o->arena.base, o->arena.cap);
    port::memory_unmap(o->secs.base, o->secs.cap);
    port::memory_unmap(o->frags.base, o->frags.cap);
    port::memory_unmap(o->syms.base, o->syms.cap);
    port::memory_unmap(o->fixes.base, o->fixes.cap);
    port::memory_unmap(o->regs.base, o->regs.cap);
    port::memory_unmap(o, sizeof *o);
}

void elf_reset(obj::ElfObj *o)
{
    if (port::job_region_trim_scratch) {
        size_t page = port::page_size();
        size_t keep = (port::job_region_keep_bytes + page - 1) & ~(page - 1);
        for (common::Region *r : {&o->arena, &o->syms, &o->secs, &o->fixes}) {
            if (r->used > keep) {
                size_t drop = ((r->used - keep) + page - 1) & ~(page - 1);
                if (keep + drop <= r->cap)
                    port::vaddress_drop(r->base + keep, drop);
            }
        }
    }
    vregion_truncate(&o->arena, 0);
    vregion_truncate(&o->syms, sizeof(obj::ElfSym)); /* entry 0 of each: null */
    vregion_truncate(&o->secs, sizeof(obj::ElfSec));
    vregion_truncate(&o->fixes, sizeof(obj::ElfFix));
    common::asan_unpoison(o->syms.base, sizeof(obj::ElfSym));
    common::asan_unpoison(o->secs.base, sizeof(obj::ElfSec));
    common::asan_unpoison(o->fixes.base, sizeof(obj::ElfFix));
    o->nsec = 1;
    o->nfrag = FRAG_CAP - 1;
    o->nsym = 1;
    o->nfix = 1;
    o->nreg = 0;
    vregion_truncate(&o->regs, 0);
    o->expr = nullptr;
    o->expr_tail = &o->expr;
    memset(o->secs.base, 0, sizeof(obj::ElfSec));
    memset(o->syms.base, 0, sizeof(obj::ElfSym));
    memset(o->fixes.base, 0, sizeof(obj::ElfFix));
    o->hmask = 1023;
    o->hcount = 0;
    o->htab =
        static_cast<uint32_t *>(obj::rpush(&o->arena, (o->hmask + 1) * 4, 64));
    memset(o->htab, 0, (o->hmask + 1) * 4);
    o->shmask = 63;
    o->shead =
        static_cast<uint32_t *>(obj::rpush(&o->arena, (o->shmask + 1) * 4, 64));
    memset(o->shead, 0, (o->shmask + 1) * 4);
    o->has_err = 0;
    o->err[0] = 0;
    o->addrsig = nullptr;
    o->naddrsig = 0;
    o->has_addrsig = 0;
    o->coff = nullptr;
}

static const char *copyname(obj::ElfObj *o, const char *s, uint32_t n)
{
    char *p = static_cast<char *>(obj::rpush(&o->arena, n + 1, 1));
    memcpy(p, s, n);
    p[n] = 0;
    return p;
}

/* ---- symbols ---- */

static uint32_t newsym(obj::ElfObj *o, const char *name, uint32_t len,
                       uint32_t h)
{
    auto *y = static_cast<obj::ElfSym *>(
        obj::rpush(&o->syms, sizeof(obj::ElfSym), 8));
    memset(y, 0, sizeof *y);
    y->name = copyname(o, name, len);
    y->len = len;
    y->hash = h;
    return o->nsym++;
}

static void hgrow(obj::ElfObj *o)
{
    uint32_t nm = o->hmask * 2 + 1;
    auto *t = static_cast<uint32_t *>(obj::rpush(&o->arena, (nm + 1) * 4, 64));
    memset(t, 0, (nm + 1) * 4);
    for (uint32_t i = 0; i <= o->hmask; i++) {
        uint32_t s = o->htab[i];
        if (!s)
            continue;
        uint32_t j = obj::elf_symp(o, s)->hash & nm;
        while (t[j])
            j = (j + 1) & nm;
        t[j] = s;
    }
    o->htab = t;
    o->hmask = nm;
}

uint32_t elf_sym_lookup(obj::ElfObj *o, const char *name, uint32_t len)
{
    uint32_t h = common::hash_string(name, len);
    for (uint32_t i = h & o->hmask;; i = (i + 1) & o->hmask) {
        uint32_t s = o->htab[i];
        if (!s)
            return 0;
        obj::ElfSym *y = obj::elf_symp(o, s);
        if (y->hash == h && y->len == len && !memcmp(y->name, name, len))
            return s;
    }
}

uint32_t elf_sym(obj::ElfObj *o, const char *name, uint32_t len)
{
    uint32_t h = common::hash_string(name, len), i;
    for (i = h & o->hmask;; i = (i + 1) & o->hmask) {
        uint32_t s = o->htab[i];
        if (!s)
            break;
        obj::ElfSym *y = obj::elf_symp(o, s);
        if (y->hash == h && y->len == len && !memcmp(y->name, name, len))
            return s;
    }
    uint32_t s = newsym(o, name, len, h);
    o->htab[i] = s;
    if (++o->hcount * 2 > o->hmask)
        hgrow(o);
    return s;
}

uint32_t elf_sym_anon(obj::ElfObj *o, const char *name, uint32_t len)
{
    return newsym(o, name, len, 0);
}

void elf_reg_slow(obj::ElfObj *o, uint32_t s)
{
    obj::elf_symp(o, s)->reg = 1;
    *static_cast<uint32_t *>(obj::rpush(&o->regs, 4, 4)) = s;
    o->nreg++;
}

void elf_define(obj::ElfObj *o, uint32_t s, uint32_t frag, uint64_t off)
{
    obj::elf_reg(o, s);
    obj::ElfSym *y = obj::elf_symp(o, s);
    if (y->flags & obj::EsymDefined) {
        obj::elf_error(o, "symbol '%s' is already defined", y->name);
        return;
    }
    y->flags |= obj::EsymDefined;
    y->frag = frag;
    y->value = off;
}

void elf_define_abs(obj::ElfObj *o, uint32_t s, uint64_t v)
{
    obj::ElfSym *y = obj::elf_symp(o, s);
    y->flags |= obj::EsymDefined | obj::EsymAbs;
    y->frag = 0;
    y->value = v;
}

struct ElfExpr {
    uint32_t sym;
    int op;
    obj::ElfVal x, y;
    ElfExpr *next;
};

void elf_expr_sym(obj::ElfObj *o, uint32_t s, int op, obj::ElfVal x,
                  obj::ElfVal y)
{
    auto *e = static_cast<ElfExpr *>(obj::rpush(&o->arena, sizeof(ElfExpr), 8));

    *e = VCC_LITERAL(ElfExpr, s, op, x, y, 0);
    if (!o->expr_tail)
        o->expr_tail = &o->expr;
    *o->expr_tail = e;
    o->expr_tail = &e->next;
}

/* the expression that defines temporary s (elf_expr_sym): 1, else 0 */
int elf_expr_get(obj::ElfObj *o, uint32_t s, int *op, obj::ElfVal *x,
                 obj::ElfVal *y)
{
    for (ElfExpr *e = o->expr; e; e = e->next)
        if (e->sym == s) {
            *op = e->op, *x = e->x, *y = e->y;
            return 1;
        }
    return 0;
}

/* p op q as GNU as computes it (comparisons: -1 true); 0 for an operator it does not know */
int elf_expr_op(int op, int64_t p, int64_t q, int64_t *r)
{
    switch (op) {
    case '+':
        *r = static_cast<int64_t>(static_cast<uint64_t>(p) +
                                  static_cast<uint64_t>(q));
        break;
    case '-':
        *r = static_cast<int64_t>(static_cast<uint64_t>(p) -
                                  static_cast<uint64_t>(q));
        break;
    case '*':
        *r = static_cast<int64_t>(static_cast<uint64_t>(p) *
                                  static_cast<uint64_t>(q));
        break;
    case '/':
        if (!q)
            return 0;
        *r = p / q;
        break;
    case '%':
        if (!q)
            return 0;
        *r = p % q;
        break;
    case 'L':
        *r = static_cast<int64_t>(static_cast<uint64_t>(p) << (q & 63));
        break;
    case 'R':
        *r = static_cast<int64_t>(static_cast<uint64_t>(p) >> (q & 63));
        break;
    case '&':
        *r = p & q;
        break;
    case '|':
        *r = p | q;
        break;
    case '^':
        *r = p ^ q;
        break;
    case '!':
        *r = p | ~q;
        break;
    case 'A':
        *r = p && q;
        break;
    case 'O':
        *r = p || q;
        break;
    case 'E': {
        if (p == q) {
            *r = -1;
        } else {
            *r = 0;
        }
    } break;
    case 'N': {
        if (p != q) {
            *r = -1;
        } else {
            *r = 0;
        }
    } break;
    case '<': {
        if (p < q) {
            *r = -1;
        } else {
            *r = 0;
        }
    } break;
    case '>': {
        if (p > q) {
            *r = -1;
        } else {
            *r = 0;
        }
    } break;
    case 'l': {
        if (p <= q) {
            *r = -1;
        } else {
            *r = 0;
        }
    } break;
    case 'g': {
        if (p >= q) {
            *r = -1;
        } else {
            *r = 0;
        }
    } break;
    default:
        return 0;
    }
    return 1;
}

void elf_size_expr(obj::ElfObj *o, uint32_t s, obj::ElfVal v)
{
    obj::ElfSym *y = obj::elf_symp(o, s);
    y->flags |= obj::EsymSizeExpr;
    y->size_add = v.add;
    y->size_sub = v.sub;
    y->size_c = v.c;
}

/* ---- sections and frags ---- */

static uint32_t newfrag(obj::ElfObj *o, uint32_t id, uint32_t sec, int32_t sub)
{
    obj::ElfFrag *f = obj::elf_frag(o, id);
    memset(f, 0, sizeof *f);
    f->sec = sec;
    f->sub = sub;
    return id;
}

static uint32_t &section_chain(const obj::ElfObj *o, const char *name,
                               uint32_t len, uint32_t group)
{
    return o->shead[(common::hash_string(name, len) ^ group * 0x9e3779b1U) &
                    o->shmask];
}

static void section_enter(obj::ElfObj *o, uint32_t i)
{
    obj::ElfSec *s = obj::elf_sec(o, i);
    uint32_t &head = section_chain(o, s->name, s->len, s->group);
    s->hnext = head;
    head = i;
}

/* the new section i in its chain, the table doubled when it has one a chain */
static void section_index_add(obj::ElfObj *o, uint32_t i)
{
    if (i <= o->shmask) {
        section_enter(o, i);
        return;
    }
    o->shmask = o->shmask * 2 + 1;
    o->shead =
        static_cast<uint32_t *>(obj::rpush(&o->arena, (o->shmask + 1) * 4, 64));
    memset(o->shead, 0, (o->shmask + 1) * 4);
    for (uint32_t k = 1; k <= i; k++)
        section_enter(o, k);
}

/* the first section made with this name and group that wanted() takes, 0
   none */
template <typename Wanted>
static uint32_t section_first(obj::ElfObj *o, const char *name, uint32_t len,
                              uint32_t group, Wanted wanted)
{
    uint32_t found = 0;
    for (uint32_t i = section_chain(o, name, len, group); i;
         i = obj::elf_sec(o, i)->hnext) {
        const obj::ElfSec *s = obj::elf_sec(o, i);
        if (s->len == len && s->group == group && wanted(*s) &&
            !memcmp(s->name, name, len))
            found = i;
    }
    return found;
}

uint32_t elf_find_section(obj::ElfObj *o, const char *name, uint32_t len,
                          uint32_t group)
{
    return obj::section_first(o, name, len, group, [](const obj::ElfSec &s) {
        return !s.linksec && !s.unique;
    });
}

uint32_t elf_section_lo(obj::ElfObj *o, const char *name, uint32_t len,
                        uint32_t type, uint64_t flags, uint32_t entsize,
                        uint32_t group, uint32_t linksec, uint32_t linksym)
{
    uint32_t linked = obj::section_first(
        o, name, len, group, [linksym](const obj::ElfSec &s) {
            return s.linksec && s.linksym == linksym;
        });
    if (linked)
        return linked;
    if (!linksec)
        return obj::elf_section(o, name, len, type, flags, entsize, group);
    /* (a fresh one: elf_section finds none with linksec 0 of this name only if there is none) */
    uint32_t i = obj::section_first(
        o, name, len, group, [](const obj::ElfSec &s) { return !s.linksec; });
    if (i) { /* hide a same-named unlinked section while creating this one */
        obj::ElfSec *s = obj::elf_sec(o, i);
        s->linksec = UINT32_MAX;
        uint32_t n =
            obj::elf_section(o, name, len, type, flags, entsize, group);
        s->linksec = 0;
        obj::elf_sec(o, n)->linksec = linksec,
                        obj::elf_sec(o, n)->linksym = linksym;
        return n;
    }
    uint32_t n = obj::elf_section(o, name, len, type, flags, entsize, group);
    obj::elf_sec(o, n)->linksec = linksec,
                    obj::elf_sec(o, n)->linksym = linksym;
    return n;
}

uint32_t elf_section(obj::ElfObj *o, const char *name, uint32_t len,
                     uint32_t type, uint64_t flags, uint32_t entsize,
                     uint32_t group)
{
    uint32_t i = obj::elf_find_section(o, name, len, group);
    if (i)
        return i;
    return obj::elf_section_create(o, name, len, type, flags, entsize, group);
}

uint32_t elf_section_create(obj::ElfObj *o, const char *name, uint32_t len,
                            uint32_t type, uint64_t flags, uint32_t entsize,
                            uint32_t group)
{
    uint32_t i = o->nsec++;
    auto *s = static_cast<obj::ElfSec *>(
        obj::rpush(&o->secs, sizeof(obj::ElfSec), 8));
    (void)s;
    s = obj::elf_sec(o, i);
    memset(s, 0, sizeof *s);
    s->name = copyname(o, name, len);
    s->len = len;
    s->type = type;
    s->flags = flags;
    s->entsize = entsize;
    s->group = group;
    obj::section_index_add(o, i);
    if (o->nsec >= o->nfrag)
        common::job_fail("too many sections in the object");
    newfrag(o, i, i, 0);
    /* MC registers the section symbol under the section's name unless a
	 * defined symbol has it; an undefined one becomes the section symbol */
    uint32_t y = obj::elf_sym_lookup(
        o, name,
        len); /* (COFF too: .secrel32 .debug_abbrev names the section) */
    if (!y)
        y = obj::elf_sym(o, name, len);
    else if (obj::elf_symp(o, y)->flags & obj::EsymDefined)
        y = obj::elf_sym_anon(o, s->name, len);
    obj::ElfSym *ys = obj::elf_symp(o, y);
    ys->flags = static_cast<uint8_t>(obj::EsymDefined | obj::EsymSection |
                                     (ys->flags & obj::EsymUsed));
    ys->type = obj::SttSection;
    ys->frag = i;
    ys->value = 0;
    ys->bind = obj::StbLocal;
    obj::elf_reg(o, y);
    s->sym = y;
    return i;
}

uint32_t elf_subsection(obj::ElfObj *o, uint32_t sec, int32_t sub)
{
    if (sub == 0)
        return sec;
    uint32_t prev = sec, f = obj::elf_frag(o, sec)->next;
    while (f && obj::elf_frag(o, f)->sub < sub) {
        prev = f;
        f = obj::elf_frag(o, f)->next;
    }
    if (f && obj::elf_frag(o, f)->sub == sub)
        return f;
    if (sub < 0) {
        obj::elf_error(o, "negative subsection");
        return sec;
    }
    uint32_t n = newfrag(o, o->nfrag--, sec, sub);
    obj::elf_frag(o, n)->next = f;
    obj::elf_frag(o, prev)->next = n;
    return n;
}

uint32_t elf_split(obj::ElfObj *o, uint32_t frag)
{
    if (o->nsec >= o->nfrag)
        common::job_fail("too many fragments in the object");
    obj::ElfFrag *f = obj::elf_frag(o, frag);
    uint32_t n = newfrag(o, o->nfrag--, f->sec, f->sub);
    obj::ElfFrag *nf = obj::elf_frag(o, n);
    f = obj::elf_frag(o, frag);
    nf->next = f->next;
    f->next = n;
    f->cont = n;
    nf->split = 1;
    return n;
}

/* ---- emission ---- */

uint8_t *elf_grow_slow(obj::ElfObj *o, uint32_t frag, size_t n)
{
    obj::ElfFrag *f = obj::elf_frag(o, frag);
    if (obj::elf_sec(o, f->sec)->type == obj::ShtNobits) {
        obj::elf_error(o, "cannot emit data into NOBITS section '%s'",
                       obj::elf_sec(o, f->sec)->name);
        static std::array<uint8_t, 1 << 16> sink;
        if (n <= sizeof sink) {
            return sink.data();
        }
        return static_cast<uint8_t *>(obj::rpush(&o->arena, n, 8));
    }
    size_t cap;
    if (f->tail) {
        cap = static_cast<size_t>(f->tail->cap) * 2;
    } else {
        /* small, then doubled: most fragments of a unit with a section per
           function are short, and what a chunk leaves unused is not touched
           but still puts what the arena holds next on another page */
        cap = 256 - sizeof(obj::ElfChunk);
    }
    if (cap > (1u << 20))
        cap = 1u << 20;
    if (cap < n)
        cap = n;
    auto *c = static_cast<obj::ElfChunk *>(
        obj::rpush(&o->arena, sizeof(obj::ElfChunk) + cap, 16));
    c->next = nullptr;
    c->used = static_cast<uint32_t>(n);
    c->cap = static_cast<uint32_t>(cap);
    if (f->tail)
        f->tail->next = c;
    else
        f->head = c;
    f->tail = c;
    f->size += n;
    return obj::elf_chunk_data(c);
}

void elf_bytes(obj::ElfObj *o, uint32_t frag, const void *p, size_t n)
{
    while (n) {
        size_t k;
        if (n > (1u << 20)) {
            k = (1u << 20);
        } else {
            k = n;
        }
        memcpy(obj::elf_grow(o, frag, k), p, k);
        p = static_cast<const uint8_t *>(p) + k;
        n -= k;
    }
}

void elf_fill(obj::ElfObj *o, uint32_t frag, uint64_t n, uint8_t v)
{
    obj::ElfFrag *f = obj::elf_frag(o, frag);
    if (obj::elf_sec(o, f->sec)->type == obj::ShtNobits) {
        if (v)
            obj::elf_error(o, "non-zero fill in NOBITS section");
        f->size += n;
        return;
    }
    if (n >
        o->arena.cap -
            o->arena
                .used) /* fail now, not after zeroing the whole arena (.space 512G) */
        common::job_fail(
            "object too large (an output section or table is full)");
    while (n) {
        size_t k;
        if (n > (1u << 20)) {
            k = (1u << 20);
        } else {
            k = n;
        }
        memset(obj::elf_grow(o, frag, k), v, k);
        n -= k;
    }
}

void elf_align(obj::ElfObj *o, uint32_t frag, unsigned p2, int code,
               uint8_t fill, uint64_t max)
{
    obj::ElfFrag *f = obj::elf_frag(o, frag);
    obj::ElfSec *s = obj::elf_sec(o, f->sec);
    if (p2 > s->align)
        s->align = p2;
    if (f->sub || f->split)
        f->has_align |= 1u << p2; /* checked against the base at layout */
    uint64_t a = static_cast<uint64_t>(1) << p2,
             pad = (a - (f->size & (a - 1))) & (a - 1);
    if (!pad || (max && pad > max))
        return;
    if (s->type == obj::ShtNobits) {
        f->size += pad;
        return;
    }
    uint8_t *p = obj::elf_grow(o, frag, pad);
    if (!code) {
        memset(p, fill, pad);
        return;
    }
    if (o->machine == obj::EmX8664) {
        obj::elf_x86_nops(p, pad);
        return;
    }
    uint64_t z = pad & 3;
    memset(p, 0, z);
    for (p += z, pad -= z; pad; pad -= 4, p += 4) {
        p[0] = 0x1f;
        p[1] = 0x20;
        p[2] = 0x03;
        p[3] = 0xd5;
    }
}

static void mapsym(obj::ElfObj *o, uint32_t frag, const char *n)
{
    uint32_t y = obj::elf_sym_anon(o, n, 2);
    obj::elf_define(o, y, frag, obj::elf_frag(o, frag)->size);
}
/* x86-64 nops as MC's writeNopData: the longest of up to 10 bytes, repeated */
void elf_x86_nops(uint8_t *p, uint64_t n)
{
    static constexpr uint8_t nop[11][10] = {
        {0},
        {0x90},
        {0x66, 0x90},
        {0x0f, 0x1f, 0x00},
        {0x0f, 0x1f, 0x40, 0x00},
        {0x0f, 0x1f, 0x44, 0x00, 0x00},
        {0x66, 0x0f, 0x1f, 0x44, 0x00, 0x00},
        {0x0f, 0x1f, 0x80, 0x00, 0x00, 0x00, 0x00},
        {0x0f, 0x1f, 0x84, 0x00, 0x00, 0x00, 0x00, 0x00},
        {0x66, 0x0f, 0x1f, 0x84, 0x00, 0x00, 0x00, 0x00, 0x00},
        {0x66, 0x2e, 0x0f, 0x1f, 0x84, 0x00, 0x00, 0x00, 0x00, 0x00},
    };
    while (n) {
        uint64_t k;
        if (n > 10) {
            k = 10;
        } else {
            k = n;
        }

        memcpy(p, nop[k], k);
        p += k, n -= k;
    }
}

void elf_code_slow(obj::ElfObj *o, uint32_t frag)
{
    obj::ElfSec *s = obj::elf_sec(o, obj::elf_frag(o, frag)->sec);
    if (o->machine == obj::EmX8664) {
        s->map = 1;
        return;
    } /* (no mapping symbols, no minimum alignment) */
    s->map = 1;
    if (s->align < 2)
        s->align = 2;
    mapsym(o, frag, "$x");
}
void elf_data_slow(obj::ElfObj *o, uint32_t frag)
{
    obj::elf_sec(o, obj::elf_frag(o, frag)->sec)->map = 2;
    if (o->machine == obj::EmX8664)
        return;
    mapsym(o, frag, "$d");
}

/* ---- fixups ---- */

void elf_fixup_value(obj::ElfObj *o, uint32_t frag, uint64_t off, uint8_t *p,
                     uint32_t type, const obj::ElfVal *v)
{
    auto *x = static_cast<obj::ElfFix *>(
        obj::rpush(&o->fixes, sizeof(obj::ElfFix), 8));
    uint32_t id = o->nfix++;
    x->frag = frag;
    x->next = 0;
    x->type = type;
    x->pad = 0;
    x->off = off;
    x->p = p;
    x->v = *v;
    obj::ElfFrag *f = obj::elf_frag(o, frag);
    if (f->fix_tail)
        (reinterpret_cast<obj::ElfFix *>(o->fixes.base))[f->fix_tail].next = id;
    else
        f->fix_head = id;
    f->fix_tail = id;
    obj::elf_reg(o, v->add);
    obj::elf_reg(o, v->sub);
}

void elf_fixup(obj::ElfObj *o, uint32_t frag, uint64_t off, uint8_t *p,
               uint32_t type, obj::ElfVal v)
{
    obj::elf_fixup_value(o, frag, off, p, type, &v);
}

int pcrel_resolves_locally(obj::ElfObj *o, const obj::ElfSym *y)
{
    if (o->format ==
        obj::
            ObjCoff) /* MC keeps relocations to functions (incremental linking, /GUARD:CF) */
        return y->coff_type >> 4 != obj::CoffTypeFunction >> 4;
    return y->bind == obj::StbLocal;
}

int elf_sym_frag_off(obj::ElfObj *o, uint32_t s, uint32_t *frag, uint64_t *off)
{
    obj::ElfSym *y = obj::elf_symp(o, s);
    if (!(y->flags & obj::EsymDefined) || (y->flags & obj::EsymAbs))
        return 0;
    *frag = y->frag;
    *off = y->value;
    return 1;
}

/* frag bases, section sizes, .size expressions */
void elf_layout(obj::ElfObj *o)
{
    uint32_t ns = o->nsec;
    /* layout */
    for (uint32_t s = 1; s < ns; s++) {
        uint64_t off = 0;
        for (uint32_t f = s; f; f = obj::elf_frag(o, f)->next) {
            obj::ElfFrag *fr = obj::elf_frag(o, f);
            if (fr->has_align) {
                for (unsigned p2 = 0; p2 < 32; p2++)
                    if ((fr->has_align >> p2 & 1) &&
                        (off & ((static_cast<uint64_t>(1) << p2) - 1)))
                        obj::elf_error(o, "unsupported: alignment inside a "
                                          "subsection that starts unaligned");
            }
            fr->base = off;
            off += fr->size;
        }
        obj::elf_sec(o, s)->size = off;
    }
    /* symbol sizes */
    for (uint32_t i = 1; i < o->nsym; i++) {
        obj::ElfSym *y = obj::elf_symp(o, i);
        if (!(y->flags & obj::EsymSizeExpr))
            continue;
        int64_t v = y->size_c;
        if (y->size_add) {
            obj::ElfSym *a = obj::elf_symp(o, y->size_add);
            if (a->flags & obj::EsymAbs)
                v += static_cast<int64_t>(a->value);
            else if (obj::insec(a))
                v += static_cast<int64_t>(obj::symoff(o, a));
            else {
                obj::elf_error(o, ".size expression for '%s' is not absolute",
                               y->name);
                continue;
            }
        }
        if (y->size_sub) {
            obj::ElfSym *b = obj::elf_symp(o, y->size_sub);
            if (b->flags & obj::EsymAbs)
                v -= static_cast<int64_t>(b->value);
            else if (obj::insec(b))
                v -= static_cast<int64_t>(obj::symoff(o, b));
            else {
                obj::elf_error(o, ".size expression for '%s' is not absolute",
                               y->name);
                continue;
            }
            if (y->size_add && obj::insec(obj::elf_symp(o, y->size_add)) &&
                obj::insec(b) &&
                obj::symsec(o, obj::elf_symp(o, y->size_add)) !=
                    obj::symsec(o, b))
                obj::elf_error(o, ".size expression for '%s' is not absolute",
                               y->name);
        }
        y->size = static_cast<uint64_t>(v);
    }
    /* symbols defined as expressions over label differences: in creation order (later ones may use earlier ones) */
    for (ElfExpr *e = o->expr; e; e = e->next) {
        std::array<int64_t, 2> v;
        std::array<const obj::ElfVal *, 2> xv = {&e->x, &e->y};
        int ok = 1;
        for (int k = 0; k < 2 && ok; k++) {
            obj::ElfSym *a = xv[static_cast<size_t>(k)]->add
                                 ? obj::elf_symp(
                                       o, xv[static_cast<size_t>(k)]->add)
                                 : nullptr,
                        *b = xv[static_cast<size_t>(k)]->sub
                                 ? obj::elf_symp(
                                       o, xv[static_cast<size_t>(k)]->sub)
                                 : nullptr;
            v[static_cast<size_t>(k)] = xv[static_cast<size_t>(k)]->c;
            if (a) {
                if (a->flags & obj::EsymAbs)
                    v[static_cast<size_t>(k)] += static_cast<int64_t>(a->value);
                else if (obj::insec(a) && b && obj::insec(b) &&
                         obj::symsec(o, a) == obj::symsec(o, b))
                    v[static_cast<size_t>(k)] +=
                        static_cast<int64_t>(obj::symoff(o, a));
                else
                    ok = 0;
            }
            if (b && ok) {
                if (b->flags & obj::EsymAbs)
                    v[static_cast<size_t>(k)] -= static_cast<int64_t>(b->value);
                else if (obj::insec(b) && a)
                    v[static_cast<size_t>(k)] -=
                        static_cast<int64_t>(obj::symoff(o, b));
                else
                    ok = 0;
            }
        }
        if (!ok) {
            obj::elf_error(o, "expected absolute expression");
            continue;
        }
        int64_t r = 0;
        if (!obj::elf_expr_op(e->op, v[0], v[1], &r)) {
            obj::elf_error(o, e->op == '/' || e->op == '%'
                                  ? "division by zero"
                                  : "bad operator in deferred expression");
            continue;
        }
        obj::elf_define_abs(o, e->sym, static_cast<uint64_t>(r));
    }
}

} // namespace obj
