/*
 * Mach-O (arm64, MH_OBJECT) writer for an ElfObj: the code generator and
 * the assembler build the same section/frag/symbol/fixup model as for ELF
 * (obj/obj.h); this lays it out as a Mach-O relocatable object for ld64.
 *
 *   sections  ELF names map to a fixed set of Mach-O sections (.text ->
 *             __TEXT,__text, .rodata* -> __TEXT,__const or __DATA,__const
 *             when it holds pointers, .data, .bss, .tdata/.tbss/.tlv ->
 *             the thread-local sections, .init_array -> __mod_init_func);
 *             several ELF sections may share one Mach-O section.  A name
 *             "seg,sect[,type[,attr+attr]]" (section("...") on Darwin) is
 *             a section of its own with that type and those attributes.
 *             Non-allocated sections are dropped.
 *   symbols   names are written as they are (the code generator adds
 *             the '_'); .L temporaries that a relocation needs become
 *             local 'l' symbols.  Order: locals, external definitions,
 *             undefined (both sorted by name), as LC_DYSYMTAB wants.
 *   fixups    pc-relative ones inside one Mach-O section are resolved in
 *             place (no MH_SUBSECTIONS_VIA_SYMBOLS: a section is one
 *             atom); the rest become ARM64_RELOC_* entries, always
 *             against a symbol, addends in ARM64_RELOC_ADDEND or in place.
 *
 * macho_finish returns the size (0 on error, o->err set, as elf_finish does) and macho_emit writes
 * the file into a buffer of that size; both run on the thread that owns the ElfObj.  Only arm64
 * is written.  vcc -S's Darwin output reaches here through the assembler after
 * apple-dialect-translate.c has turned it into the GNU dialect.
 */
#include <array>
#include <bit>
#include "common/literal.h"
#include <stdlib.h>
#include <string.h>

#include "obj/obj.h"
#include "common/span.h"

namespace obj
{

enum {
    Arm64RelocUnsigned,
    Arm64RelocSubtractor,
    Arm64RelocBranch26,
    Arm64RelocPage21,
    Arm64RelocPageoff12,
    Arm64RelocGotLoadPage21,
    Arm64RelocGotLoadPageoff12,
    Arm64RelocPointerToGot,
    Arm64RelocTlvpLoadPage21,
    Arm64RelocTlvpLoadPageoff12,
    Arm64RelocAddend,
};

enum {
    SRegular = 0,
    SZerofill = 1,
    SCstringLiterals = 2,
    SModInitFuncPointers = 9,
    SThreadLocalRegular = 0x11,
    SThreadLocalZerofill = 0x12,
    SThreadLocalVariables = 0x13,
    SAttrPureInstructions = 0x80000000u,
    SAttrSomeInstructions = 0x400,
};

enum { NExt = 1, NSect = 0xe, NPext = 0x10, NWeakRef = 0x40, NWeakDef = 0x80 };

/* the output sections; M_USER.. are section("seg,sect,...") names */
enum {
    MText,
    MConst,
    MDconst,
    MData,
    MTlv,
    MTdata,
    MInit,
    MBss,
    MTbss,
    MUser,
    MnCount = obj::MUser + 32
};
static const struct {
    const char *seg, *sect;
    uint32_t flags;
} mtab[obj::MUser] = {
    [obj::MText] = {.seg = "__TEXT",
                    .sect = "__text",
                    .flags = obj::SAttrPureInstructions |
                             obj::SAttrSomeInstructions},
    [obj::MConst] = {.seg = "__TEXT",
                     .sect = "__const",
                     .flags = obj::SRegular},
    [obj::MDconst] = {.seg = "__DATA",
                      .sect = "__const",
                      .flags = obj::SRegular},
    [obj::MData] = {.seg = "__DATA", .sect = "__data", .flags = obj::SRegular},
    [obj::MTlv] = {.seg = "__DATA",
                   .sect = "__thread_vars",
                   .flags = obj::SThreadLocalVariables},
    [obj::MTdata] = {.seg = "__DATA",
                     .sect = "__thread_data",
                     .flags = obj::SThreadLocalRegular},
    [obj::MInit] = {.seg = "__DATA",
                    .sect = "__mod_init_func",
                    .flags = obj::SModInitFuncPointers},
    [obj::MBss] = {.seg = "__DATA", .sect = "__bss", .flags = obj::SZerofill},
    [obj::MTbss] = {.seg = "__DATA",
                    .sect = "__thread_bss",
                    .flags = obj::SThreadLocalZerofill},
};

struct MRel {
    uint32_t addr;
    uint32_t word;
}; /* r_address, packed info */

struct Mo {
    int8_t *map;     /* per ELF section: M_* or -1 */
    uint64_t *vaddr; /* per ELF section: address in the object */
    uint64_t maddr[obj::MnCount], msize[obj::MnCount], moff[obj::MnCount];
    uint32_t malign[obj::MnCount],
        midx[obj::
                 MnCount]; /* midx: 1-based Mach-O section number, 0 = absent */
    uint32_t nmsec;
    std::array<MRel *, obj::MnCount> rel;
    std::array<uint32_t, obj::MnCount> nrel;
    std::array<uint32_t, obj::MnCount> reloff;
    uint32_t *nl;
    uint32_t nnl, nlocal, nextdef, nundef; /* symbol ids in nlist order */
    uint32_t *nlidx;                       /* per symbol: nlist index + 1 */
    char *str;
    uint32_t strsize;
    uint32_t *strx; /* per symbol */
    uint64_t cmdsize, dataoff, symoff, stroff, size;
    uint8_t *needsym; /* per symbol: a relocation names it */
    char seg[obj::MnCount][17],
        sect[obj::MnCount][17]; /* per output section: names and flags */
    std::array<uint32_t, obj::MnCount> flags;
    int nuser;
    std::array<int8_t, obj::MnCount>
        ord; /* output sections in file order: zero-fill last */
};

static void *zalloc(obj::ElfObj *o, size_t n)
{
    /* the object's arena: freed with the object */
    common::Region *r = &o->arena;
    size_t at = (r->used + 15) & ~static_cast<size_t>(15);
    if (at + n > r->cap) {
        obj::elf_error(o, "out of memory");
        return nullptr;
    }
    r->used = at + n;
    VASAN_UNPOISON(r->base + at, n);
    memset(r->base + at, 0, n);
    return r->base + at;
}

static int pfx(const obj::ElfSec *se, const char *p)
{
    size_t n = strlen(p);
    return se->len >= n && !memcmp(se->name, p, n) &&
           (se->len == n || se->name[n] == '.');
}

static int is_reloc_word(uint32_t t)
{
    return t == RAarch64Abs64 || t == RAarch64Abs32;
}

static int is_zerofill(uint32_t f)
{
    return (f & 0xff) == obj::SZerofill ||
           (f & 0xff) == obj::SThreadLocalZerofill;
}

/* "seg,sect[,type[,attr+attr...]]": a section of its own (0: not such a name, -1: error) */
static int user_sec(obj::ElfObj *o, Mo *m, const obj::ElfSec *se)
{
    static const struct {
        const char *n;
        uint32_t v;
    } types[] =
        {
            {.n = "regular", .v = 0},
            {.n = "zerofill", .v = 1},
            {.n = "cstring_literals", .v = 2},
            {.n = "4byte_literals", .v = 3},
            {.n = "8byte_literals", .v = 4},
            {.n = "literal_pointers", .v = 5},
            {.n = "mod_init_funcs", .v = 9},
            {.n = "mod_term_funcs", .v = 10},
            {.n = "coalesced", .v = 11},
            {.n = "16byte_literals", .v = 14},
            {.n = "thread_local_regular", .v = 0x11},
            {.n = "thread_local_zerofill", .v = 0x12},
            {.n = "thread_local_variables", .v = 0x13},
        },
      attrs[] = {
          {.n = "pure_instructions", .v = 0x80000000u},
          {.n = "no_toc", .v = 0x40000000},
          {.n = "strip_static_syms", .v = 0x20000000},
          {.n = "no_dead_strip", .v = 0x10000000},
          {.n = "live_support", .v = 0x08000000},
          {.n = "self_modifying_code", .v = 0x04000000},
          {.n = "debug", .v = 0x02000000},
      };
    const char *p = se->name, *e = se->name + se->len, *f[4];
    std::array<size_t, 4> fl;
    int nf = 0;
    if (!memchr(p, ',', se->len))
        return 0;
    while (nf < 4) {
        const char *q = static_cast<const char *>(
            memchr(p, ',', static_cast<size_t>(e - p)));
        const char *z;
        if (q) {
            z = q;
        } else {
            z = e;
        }
        while (p < z && *p == ' ')
            p++;
        const char *t = z;
        while (t > p && t[-1] == ' ')
            t--;
        f[nf] = p, fl[static_cast<size_t>(nf++)] = static_cast<size_t>(t - p);
        if (!q)
            break;
        p = q + 1;
    }
    if (nf < 2 || !fl[0] || !fl[1] || fl[0] > 16 || fl[1] > 16) {
        obj::elf_error(
            o,
            "Mach-O: section '%.*s' is not 'segment,section' with names "
            "of at most 16 characters",
            static_cast<int>(se->len), se->name);
        return -1;
    }
    uint32_t flags = 0;
    if (nf > 2 && fl[2]) {
        size_t k = 0;
        while (k < sizeof types / sizeof *types &&
               (strlen(types[k].n) != fl[2] || memcmp(types[k].n, f[2], fl[2])))
            k++;
        if (k == sizeof types / sizeof *types) {
            obj::elf_error(o, "Mach-O: unknown section type '%.*s'",
                           static_cast<int>(fl[2]), f[2]);
            return -1;
        }
        flags = types[k].v;
    }
    for (const char *a = nf > 3 ? f[3] : nullptr,
                    *ae = a ? f[3] + fl[3] : nullptr;
         a && a < ae;) {
        const char *z = static_cast<const char *>(
            memchr(a, '+', static_cast<size_t>(ae - a)));
        if (!z)
            z = ae;
        size_t k = 0;
        while (k < sizeof attrs / sizeof *attrs &&
               (strlen(attrs[k].n) != static_cast<size_t>(z - a) ||
                memcmp(attrs[k].n, a, static_cast<size_t>(z - a))))
            k++;
        if (k == sizeof attrs / sizeof *attrs) {
            obj::elf_error(o, "Mach-O: unknown section attribute '%.*s'",
                           static_cast<int>(z - a), a);
            return -1;
        }
        flags |= attrs[k].v;
        if (z < ae) {
            a = z + 1;
        } else {
            a = z;
        }
    }
    if (se->flags & obj::ShfExecinstr)
        flags |= obj::SAttrPureInstructions | obj::SAttrSomeInstructions;
    for (int k = obj::MUser; k < obj::MUser + m->nuser; k++)
        if (strlen(m->seg[k]) == fl[0] && !memcmp(m->seg[k], f[0], fl[0]) &&
            strlen(m->sect[k]) == fl[1] && !memcmp(m->sect[k], f[1], fl[1])) {
            m->flags[static_cast<size_t>(k)] |= flags;
            return k;
        }
    if (m->nuser == obj::MnCount - obj::MUser) {
        obj::elf_error(o, "Mach-O: more than %d section(\"...\") sections",
                       obj::MnCount - obj::MUser);
        return -1;
    }
    int k = obj::MUser + m->nuser++;
    memcpy(m->seg[k], f[0], fl[0]);
    memcpy(m->sect[k], f[1], fl[1]);
    m->flags[static_cast<size_t>(k)] = flags;
    return k;
}

static int sec_map(obj::ElfObj *o, Mo *m, uint32_t s)
{
    obj::ElfSec *se = obj::elf_sec(o, s);
    if (!(se->flags & obj::ShfAlloc))
        return -1;
    int u = user_sec(o, m, se);
    if (u)
        return u;
    if (pfx(se, ".text"))
        return obj::MText;
    if (pfx(se, ".tbss"))
        return obj::MTbss;
    if (pfx(se, ".tdata"))
        return obj::MTdata;
    if (pfx(se, ".tlv"))
        return obj::MTlv;
    if (pfx(se, ".bss"))
        return obj::MBss;
    if (pfx(se, ".init_array"))
        return obj::MInit;
    if (pfx(se, ".data"))
        return obj::MData;
    if (pfx(se, ".rodata")) {
        /* pointers need rebasing: __DATA,__const */
        auto *fx = reinterpret_cast<obj::ElfFix *>(o->fixes.base);
        for (uint32_t f = s; f; f = obj::elf_frag(o, f)->next)
            for (uint32_t i = obj::elf_frag(o, f)->fix_head; i; i = fx[i].next)
                if (is_reloc_word(fx[i].type) && fx[i].v.add &&
                    !(obj::elf_symp(o, fx[i].v.add)->flags & obj::EsymAbs) &&
                    !fx[i].v.sub)
                    return obj::MDconst;
        return obj::MConst;
    }
    if (se->flags & obj::ShfExecinstr)
        return obj::MText;
    if (se->type == obj::ShtNobits)
        return obj::MBss;
    if ((se->flags & obj::ShfWrite)) {
        return obj::MData;
    } else {
        return obj::MConst;
    }
}

static inline int defined(const obj::ElfSym *y)
{
    return (y->flags & (obj::EsymDefined | obj::EsymAbs)) == obj::EsymDefined;
}

static inline uint64_t sym_addr(obj::ElfObj *o, Mo *m, const obj::ElfSym *y)
{
    obj::ElfFrag *f = obj::elf_frag(o, y->frag);
    return m->vaddr[f->sec] + f->base + y->value;
}

static inline int sym_msec(obj::ElfObj *o, Mo *m, const obj::ElfSym *y)
{
    return m->map[obj::elf_frag(o, y->frag)->sec];
}

static void addrel(obj::ElfObj *o, Mo *m, int ms, uint32_t addr,
                   uint32_t symnum, int pcrel, int len, int ext, int type)
{
    (void)o;
    m->rel[static_cast<size_t>(ms)][m->nrel[static_cast<size_t>(ms)]++] =
        VCC_LITERAL(MRel, addr,
                    (symnum & 0xffffff) | (uint32_t)pcrel << 24 |
                        (uint32_t)len << 25 | (uint32_t)ext << 27 |
                        (uint32_t)type << 28);
}

static void symrel(obj::ElfObj *o, Mo *m, int ms, uint32_t addr, uint32_t sid,
                   int pcrel, int len, int type, int64_t add)
{
    obj::ElfSym *y = obj::elf_symp(o, sid);
    if ((y->flags & obj::EsymTemp) && !defined(y)) {
        obj::elf_error(o, "undefined temporary symbol '%.*s'",
                       static_cast<int>(y->len), y->name);
        return;
    }
    if (add) {
        if (add < -(1 << 23) || add >= (1 << 23)) {
            obj::elf_error(o, "relocation addend out of range");
            return;
        }
        addrel(o, m, ms, addr, static_cast<uint32_t>(add), 0, 2, 0,
               obj::Arm64RelocAddend);
    }
    m->needsym[sid] = 1;
    addrel(o, m, ms, addr, sid, pcrel, len, 1,
           type); /* symnum: the id, mapped when written */
}

static void put(uint8_t *p, uint64_t v, int n)
{
    for (int i = 0; i < n; i++)
        p[i] = static_cast<uint8_t>(v >> 8 * i);
}

static void resolve(obj::ElfObj *o, Mo *m, obj::ElfFix *x)
{
    obj::ElfFrag *f = obj::elf_frag(o, x->frag);
    int ms = m->map[f->sec];
    if (ms < 0)
        return; /* dropped section */
    uint64_t P = m->vaddr[f->sec] + f->base + x->off;
    auto raddr = static_cast<uint32_t>(P - m->maddr[static_cast<size_t>(ms)]);
    uint32_t aid = x->v.add, bid = x->v.sub;
    obj::ElfSym *a = aid ? obj::elf_symp(o, aid) : nullptr,
                *b = bid ? obj::elf_symp(o, bid) : nullptr;
    int64_t c = x->v.c;
    uint32_t t = x->type;

    if (a && (a->flags & obj::EsymAbs)) {
        c += static_cast<int64_t>(a->value);
        a = nullptr;
        aid = 0;
    }
    if (b && (b->flags & obj::EsymAbs)) {
        c -= static_cast<int64_t>(b->value);
        b = nullptr;
        bid = 0;
    }
    if (b) {
        if (!defined(b)) {
            obj::elf_error(
                o,
                "symbol '%s' can not be undefined in a subtraction expression",
                b->name);
            return;
        }
        if (a && defined(a) && sym_msec(o, m, a) == sym_msec(o, m, b)) {
            obj::elf_patch(o, x,
                           static_cast<int64_t>(sym_addr(o, m, a)) -
                               static_cast<int64_t>(sym_addr(o, m, b)) + c);
            return;
        }
        if (!a || !is_reloc_word(t)) {
            obj::elf_error(o, "unsupported difference relocation");
            return;
        }
        /* a - b + c: SUBTRACTOR(b) then UNSIGNED(a), c in place */
        int len;
        if (t == RAarch64Abs64) {
            len = 3;
        } else {
            len = 2;
        }
        m->needsym[bid] = m->needsym[aid] = 1;
        addrel(o, m, ms, raddr, bid, 0, len, 1, obj::Arm64RelocSubtractor);
        addrel(o, m, ms, raddr, aid, 0, len, 1, obj::Arm64RelocUnsigned);
        int selected;
        if (len == 3) {
            selected = 8;
        } else {
            selected = 4;
        }
        obj::put(x->p, static_cast<uint64_t>(c), selected);
        return;
    }
    if (!a) {
        switch (t) {
        case RAarch64Abs64:
        case RAarch64Abs32:
        case RAarch64Abs16:
        case RVccAbs8:
        case RAarch64MovwUabsG0:
        case RAarch64MovwUabsG0Nc:
        case RAarch64MovwUabsG1:
        case RAarch64MovwUabsG1Nc:
        case RAarch64MovwUabsG2:
        case RAarch64MovwUabsG2Nc:
        case RAarch64MovwUabsG3:
        case RAarch64MovwSabsG0:
        case RAarch64MovwSabsG1:
        case RAarch64MovwSabsG2:
            obj::elf_patch(o, x, c);
            return;
        }
        obj::elf_error(o, "Mach-O: relocation type %u to an absolute value", t);
        return;
    }
    int same = defined(a) && sym_msec(o, m, a) == ms;
    int64_t S;
    if (defined(a)) {
        S = static_cast<int64_t>(sym_addr(o, m, a));
    } else {
        S = 0;
    }
    switch (t) {
    case RAarch64Jump26:
    case RAarch64Call26:
        if (same) {
            obj::elf_patch(o, x, S + c - static_cast<int64_t>(P));
            return;
        }
        symrel(o, m, ms, raddr, aid, 1, 2, obj::Arm64RelocBranch26, c);
        return;
    case RAarch64Condbr19:
    case RAarch64Tstbr14:
    case RAarch64AdrPrelLo21:
    case RAarch64LdPrelLo19:
    case RAarch64Prel64:
    case RAarch64Prel32:
    case RAarch64Prel16:
        if (same) {
            obj::elf_patch(o, x, S + c - static_cast<int64_t>(P));
            return;
        }
        obj::elf_error(
            o,
            "Mach-O: pc-relative relocation type %u to '%s' outside the "
            "section",
            t, a->name);
        return;
    case RAarch64AdrPrelPgHi21:
    case RAarch64AdrPrelPgHi21Nc:
        symrel(o, m, ms, raddr, aid, 1, 2, obj::Arm64RelocPage21, c);
        return;
    case RAarch64AddAbsLo12Nc:
    case RAarch64Ldst8AbsLo12Nc:
    case RAarch64Ldst16AbsLo12Nc:
    case RAarch64Ldst32AbsLo12Nc:
    case RAarch64Ldst64AbsLo12Nc:
    case RAarch64Ldst128AbsLo12Nc:
        symrel(o, m, ms, raddr, aid, 0, 2, obj::Arm64RelocPageoff12, c);
        return;
    case RAarch64AdrGotPage:
        symrel(o, m, ms, raddr, aid, 1, 2, obj::Arm64RelocGotLoadPage21, c);
        return;
    case RAarch64Ld64GotLo12Nc:
        symrel(o, m, ms, raddr, aid, 0, 2, obj::Arm64RelocGotLoadPageoff12, c);
        return;
    case RVccTlvpPage21:
        symrel(o, m, ms, raddr, aid, 1, 2, obj::Arm64RelocTlvpLoadPage21, c);
        return;
    case RVccTlvpPageoff12:
        symrel(o, m, ms, raddr, aid, 0, 2, obj::Arm64RelocTlvpLoadPageoff12, c);
        return;
    case RAarch64Abs64:
    case RAarch64Abs32:
        /* addend in place */
        m->needsym[aid] = 1;
        int selected_2;
        if (t == RAarch64Abs64) {
            selected_2 = 3;
        } else {
            selected_2 = 2;
        }
        addrel(o, m, ms, raddr, aid, 0, selected_2, 1, obj::Arm64RelocUnsigned);
        int selected_3;
        if (t == RAarch64Abs64) {
            selected_3 = 8;
        } else {
            selected_3 = 4;
        }
        obj::put(x->p, static_cast<uint64_t>(c), selected_3);
        return;
    }
    obj::elf_error(o, "Mach-O: unsupported relocation type %u", t);
}

static _Thread_local obj::ElfObj
    *sort_o; /* qsort has no context: per thread (vccd, vpp --batch) */
static int name_cmp(const void *pa, const void *pb)
{
    const obj::ElfSym *a = obj::elf_symp(sort_o,
                                         *static_cast<const uint32_t *>(pa)),
                      *b = obj::elf_symp(sort_o,
                                         *static_cast<const uint32_t *>(pb));
    uint32_t n;
    if (a->len < b->len) {
        n = a->len;
    } else {
        n = b->len;
    }
    int r = memcmp(a->name, b->name, n);
    if (r) {
        return r;
    } else {
        return static_cast<int>(a->len) - static_cast<int>(b->len);
    }
}

static uint64_t al(uint64_t v, uint64_t a)
{
    return (v + a - 1) & ~(a - 1);
}

size_t macho_finish(obj::ElfObj *o)
{
    uint32_t ns = o->nsec;
    Mo *m = static_cast<Mo *>(zalloc(o, sizeof *m));
    if (!m)
        return 0;
    o->fin = m;
    obj::elf_layout(o);
    if (o->has_err)
        return 0;
    m->map = static_cast<int8_t *>(zalloc(o, ns + 1));
    m->vaddr = static_cast<uint64_t *>(zalloc(o, sizeof(uint64_t) * (ns + 1)));
    m->needsym = static_cast<uint8_t *>(zalloc(o, o->nsym + 1));
    m->nlidx =
        static_cast<uint32_t *>(zalloc(o, sizeof(uint32_t) * (o->nsym + 1)));
    m->strx =
        static_cast<uint32_t *>(zalloc(o, sizeof(uint32_t) * (o->nsym + 1)));
    if (o->has_err)
        return 0;
    /* sections */
    std::array<uint64_t, obj::MnCount> moffs = {0};
    for (uint32_t s = 1; s < ns; s++) {
        int k = sec_map(o, m, s);
        m->map[s] = static_cast<int8_t>(k);
    }
    if (o->has_err)
        return 0;
    for (int k = 0; k < obj::MUser; k++) {
        memcpy(m->seg[k], mtab[k].seg, strlen(mtab[k].seg) + 1);
        memcpy(m->sect[k], mtab[k].sect, strlen(mtab[k].sect) + 1);
        m->flags[static_cast<size_t>(k)] = mtab[static_cast<size_t>(k)].flags;
    }
    {
        /* file order: __text, __const, user __TEXT ones, the fixed data
		   sections, user data ones, user zero-fill ones, __bss, __thread_bss */
        int no = 0, nu = obj::MUser + m->nuser;
        m->ord[static_cast<size_t>(no++)] = obj::MText,
        m->ord[static_cast<size_t>(no++)] = obj::MConst;
        for (int k = obj::MUser; k < nu; k++)
            if (!is_zerofill(m->flags[static_cast<size_t>(k)]) &&
                !strcmp(m->seg[static_cast<size_t>(k)], "__TEXT"))
                m->ord[static_cast<size_t>(no++)] = static_cast<int8_t>(k);
        for (int k = obj::MDconst; k <= obj::MInit; k++)
            m->ord[static_cast<size_t>(no++)] = static_cast<int8_t>(k);
        for (int k = obj::MUser; k < nu; k++)
            if (!is_zerofill(m->flags[static_cast<size_t>(k)]) &&
                strcmp(m->seg[static_cast<size_t>(k)], "__TEXT"))
                m->ord[static_cast<size_t>(no++)] = static_cast<int8_t>(k);
        for (int k = obj::MUser; k < nu; k++)
            if (is_zerofill(m->flags[static_cast<size_t>(k)]))
                m->ord[static_cast<size_t>(no++)] = static_cast<int8_t>(k);
        m->ord[static_cast<size_t>(no++)] = obj::MBss,
        m->ord[static_cast<size_t>(no++)] = obj::MTbss;
        for (int k = no; k < obj::MnCount; k++)
            m->ord[static_cast<size_t>(k)] = -1;
    }
    for (int k = 0; k < obj::MnCount; k++) {
        uint64_t off = 0;
        uint32_t a = 0, any = 0;
        for (uint32_t s = 1; s < ns; s++) {
            if (m->map[s] != k)
                continue;
            obj::ElfSec *se = obj::elf_sec(o, s);
            off = al(off, static_cast<uint64_t>(1) << se->align);
            m->vaddr[s] = off; /* relative for now */
            off += se->size;
            if (se->align > a)
                a = se->align;
            any = 1;
        }
        m->msize[static_cast<size_t>(k)] = off;
        m->malign[k] = a;
        moffs[static_cast<size_t>(k)] = any;
    }
    {
        uint64_t addr = 0;
        uint32_t idx = 0;
        for (int i = 0; i < obj::MnCount && m->ord[static_cast<size_t>(i)] >= 0;
             i++) {
            int k = m->ord[static_cast<size_t>(i)];
            if (!moffs[static_cast<size_t>(k)])
                continue;
            addr = al(addr, static_cast<uint64_t>(1) << m->malign[k]);
            m->maddr[static_cast<size_t>(k)] = addr;
            m->midx[k] = ++idx;
            addr += m->msize[static_cast<size_t>(k)];
        }
        m->nmsec = idx;
        for (uint32_t s = 1; s < ns; s++)
            if (m->map[s] >= 0)
                m->vaddr[s] += m->maddr[static_cast<size_t>(m->map[s])];
    }
    /* relocation buffers: at most two entries per fixup */
    {
        std::array<uint32_t, obj::MnCount> cnt = {0};
        auto *fx = reinterpret_cast<obj::ElfFix *>(o->fixes.base);
        for (uint32_t i = 1; i < o->nfix; i++) {
            int k = m->map[obj::elf_frag(o, fx[i].frag)->sec];
            if (k >= 0)
                cnt[static_cast<size_t>(k)] += 2;
        }
        for (int k = 0; k < obj::MnCount; k++)
            if (cnt[static_cast<size_t>(k)])
                m->rel[static_cast<size_t>(k)] = static_cast<MRel *>(
                    zalloc(o, sizeof(MRel) * cnt[static_cast<size_t>(k)]));
        if (o->has_err)
            return 0;
    }
    {
        auto *fx = reinterpret_cast<obj::ElfFix *>(o->fixes.base);
        ELF_EACH_FIXUP_IN_LAYOUT(o, fx, i)
        resolve(o, m, &fx[i]);
    }
    if (o->has_err)
        return 0;
    /* symbols: locals, external definitions, undefined */
    m->nl =
        static_cast<uint32_t *>(zalloc(o, sizeof(uint32_t) * (o->nsym + 1)));
    if (!m->nl)
        return 0;
    uint32_t n = 0;
    for (int pass = 0; pass < 3; pass++) {
        uint32_t first = n;
        for (uint32_t i = 1; i < o->nsym; i++) {
            obj::ElfSym *y = obj::elf_symp(o, i);
            int def = defined(y), loc;
            if (y->flags & (obj::EsymSection | obj::EsymAbs))
                continue;
            if (!y->len || y->name[0] == '$')
                continue; /* mapping symbols */
            if (def && m->map[obj::elf_frag(o, y->frag)->sec] < 0)
                continue;
            if (y->flags & (obj::EsymTemp | obj::EsymNosymtab)) {
                if (!m->needsym[i])
                    continue;
                if (!def) {
                    obj::elf_error(o, "undefined temporary symbol '%.*s'",
                                   static_cast<int>(y->len), y->name);
                    return 0;
                }
            }
            if (!def && !m->needsym[i] && !(y->flags & obj::EsymUsed) &&
                !y->reg)
                continue;
            loc = def && y->bind == obj::StbLocal;
            bool selected;
            if (pass == 0) {
                selected = !loc;
            } else if (pass == 1) {
                selected = (loc || !def);
            } else {
                selected = static_cast<bool>(def);
            }
            if (selected)
                continue;
            m->nl[n++] = i;
        }
        sort_o = o;
        if (pass > 0)
            qsort(m->nl + first, n - first, sizeof(uint32_t), name_cmp);
        if (pass == 0)
            m->nlocal = n - first;
        else if (pass == 1)
            m->nextdef = n - first;
        else
            m->nundef = n - first;
    }
    m->nnl = n;
    for (uint32_t k = 0; k < n; k++)
        m->nlidx[m->nl[k]] = k + 1;
    for (uint32_t i = 1; i < o->nsym; i++)
        if (m->needsym[i] && !m->nlidx[i]) {
            obj::ElfSym *y = obj::elf_symp(o, i);
            obj::elf_error(
                o, "Mach-O: relocation against '%.*s', which has no symbol",
                static_cast<int>(y->len), y->name);
            return 0;
        }
    /* strings: temporaries ".Lx" are written "lx" */
    {
        uint32_t size = 1;
        for (auto entry : common::vspan(m->nl, n))
            size += obj::elf_symp(o, entry)->len + 1;
        m->str = static_cast<char *>(zalloc(o, size + 8));
        if (!m->str)
            return 0;
        uint32_t at = 1;
        for (auto entry : common::vspan(m->nl, n)) {
            obj::ElfSym *y = obj::elf_symp(o, entry);
            m->strx[entry] = at;
            if (y->len >= 2 && y->name[0] == '.' && y->name[1] == 'L') {
                m->str[at++] = 'l';
                memcpy(m->str + at, y->name + 2, y->len - 2);
                at += y->len - 2;
            } else {
                memcpy(m->str + at, y->name, y->len);
                at += y->len;
            }
            m->str[at++] = 0;
        }
        m->strsize = (at + 7) & ~7u;
    }
    /* file layout */
    m->cmdsize = (72 + 80 * static_cast<uint64_t>(m->nmsec)) +
                 24 /* build version */ + 24 /* symtab */ + 80 /* dysymtab */;
    uint64_t off = 32 + m->cmdsize;
    m->dataoff = off;
    for (int i = 0; i < obj::MnCount && m->ord[static_cast<size_t>(i)] >= 0;
         i++) {
        int k = m->ord[static_cast<size_t>(i)];
        if (!m->midx[k])
            continue;
        if (is_zerofill(m->flags[static_cast<size_t>(k)])) {
            m->moff[static_cast<size_t>(k)] = 0;
            continue;
        }
        off = al(off, static_cast<uint64_t>(1) << m->malign[k]);
        m->moff[static_cast<size_t>(k)] = off;
        off += m->msize[static_cast<size_t>(k)];
    }
    off = al(off, 8);
    for (int k = 0; k < obj::MnCount; k++) {
        if (!m->nrel[static_cast<size_t>(k)])
            continue;
        m->reloff[static_cast<size_t>(k)] = static_cast<uint32_t>(off);
        off += 8 * static_cast<uint64_t>(m->nrel[static_cast<size_t>(k)]);
    }
    off = al(off, 8);
    m->symoff = off;
    off += 16 * static_cast<uint64_t>(n);
    m->stroff = off;
    off += m->strsize;
    m->size = off;
    return off;
}

static void p32(uint8_t *p, uint64_t v)
{
    obj::put(p, v, 4);
}
static void p64(uint8_t *p, uint64_t v)
{
    obj::put(p, v, 8);
}
static void pname(uint8_t *p, const char *s)
{
    memset(p, 0, 16);
    memcpy(p, s, strlen(s));
}

void macho_emit(obj::ElfObj *o, uint8_t *b)
{
    Mo *m = static_cast<Mo *>(o->fin);
    uint32_t ns = o->nsec;
    uint64_t vmsize = 0, fileend = m->dataoff;

    memset(b, 0, m->size);
    for (int k = 0; k < obj::MnCount; k++)
        if (m->midx[k]) {
            if (m->maddr[static_cast<size_t>(k)] + m->msize[k] > vmsize)
                vmsize = m->maddr[static_cast<size_t>(k)] + m->msize[k];
            if (m->moff[static_cast<size_t>(k)] &&
                m->moff[k] + m->msize[k] > fileend)
                fileend = m->moff[static_cast<size_t>(k)] + m->msize[k];
        }
    /* header */
    p32(b, 0xfeedfacf);
    p32(b + 4, 0x0100000c);
    p32(b + 8, 0);
    p32(b + 12, 1 /* MH_OBJECT */);
    p32(b + 16, 4);
    p32(b + 20, m->cmdsize);
    p32(b + 24, 0);
    p32(b + 28, 0);
    uint8_t *c = b + 32;
    /* LC_SEGMENT_64 */
    p32(c, 0x19);
    p32(c + 4, 72 + 80 * m->nmsec);
    p64(c + 24, 0);
    p64(c + 32, vmsize);
    p64(c + 40, m->dataoff);
    p64(c + 48, fileend - m->dataoff);
    p32(c + 56, 7);
    p32(c + 60, 7);
    p32(c + 64, m->nmsec);
    p32(c + 68, 0);
    uint8_t *sh = c + 72;
    for (int i = 0; i < obj::MnCount && m->ord[static_cast<size_t>(i)] >= 0;
         i++) {
        int k = m->ord[static_cast<size_t>(i)];
        if (!m->midx[k])
            continue;
        pname(sh, m->sect[k]);
        pname(sh + 16, m->seg[k]);
        p64(sh + 32, m->maddr[static_cast<size_t>(k)]);
        p64(sh + 40, m->msize[static_cast<size_t>(k)]);
        p32(sh + 48, m->moff[static_cast<size_t>(k)]);
        p32(sh + 52, m->malign[k]);
        uint64_t selected;
        if (m->nrel[static_cast<size_t>(k)]) {
            selected = m->reloff[static_cast<size_t>(k)];
        } else {
            selected = 0;
        }
        p32(sh + 56, selected);
        p32(sh + 60, m->nrel[static_cast<size_t>(k)]);
        p32(sh + 64, m->flags[static_cast<size_t>(k)]);
        sh += 80;
    }
    c = sh;
    /* LC_BUILD_VERSION: macOS 11.0 */
    p32(c, 0x32);
    p32(c + 4, 24);
    p32(c + 8, 1);
    p32(c + 12, 11u << 16);
    p32(c + 16, 0);
    p32(c + 20, 0);
    c += 24;
    /* LC_SYMTAB */
    p32(c, 0x2);
    p32(c + 4, 24);
    p32(c + 8, m->symoff);
    p32(c + 12, m->nnl);
    p32(c + 16, m->stroff);
    p32(c + 20, m->strsize);
    c += 24;
    /* LC_DYSYMTAB */
    p32(c, 0xb);
    p32(c + 4, 80);
    p32(c + 8, 0);
    p32(c + 12, m->nlocal);
    p32(c + 16, m->nlocal);
    p32(c + 20, m->nextdef);
    p32(c + 24, m->nlocal + m->nextdef);
    p32(c + 28, m->nundef);
    /* section data */
    for (uint32_t s = 1; s < ns; s++) {
        int k = m->map[s];
        obj::ElfSec *se = obj::elf_sec(o, s);
        if (k < 0 || !m->moff[static_cast<size_t>(k)] ||
            se->type == obj::ShtNobits)
            continue;
        obj::elf_section_bytes_copy(o, s,
                                    b + m->moff[static_cast<size_t>(k)] +
                                        (m->vaddr[s] - m->maddr[k]));
    }
    /* relocations: symbol ids -> nlist indices */
    for (int k = 0; k < obj::MnCount; k++) {
        uint8_t *r = b + m->reloff[static_cast<size_t>(k)];
        for (uint32_t i = 0; i < m->nrel[static_cast<size_t>(k)]; i++, r += 8) {
            uint32_t w = m->rel[static_cast<size_t>(k)][i].word;
            if (w >> 27 & 1) /* extern: symnum is a symbol id */
                w = (w & 0xff000000u) |
                    ((m->nlidx[w & 0xffffff] - 1) & 0xffffff);
            p32(r, m->rel[static_cast<size_t>(k)][i].addr);
            p32(r + 4, w);
        }
    }
    /* nlist_64 */
    uint8_t *y = b + m->symoff;
    for (uint32_t k = 0; k < m->nnl; k++, y += 16) {
        obj::ElfSym *s = obj::elf_symp(o, m->nl[k]);
        int def = defined(s);
        uint8_t type;
        if (def) {
            type = obj::NSect;
        } else {
            type = 0;
        }
        uint16_t desc = 0;
        if (k >= m->nlocal)
            type |= obj::NExt;
        if (def && k >= m->nlocal &&
            (s->vis == obj::StvHidden || s->vis == obj::StvInternal))
            type |= obj::NPext;
        if (s->bind == obj::StbWeak) {
            if (def) {
                desc |= obj::NWeakDef;
            } else {
                desc |= obj::NWeakRef;
            }
        }
        p32(y, m->strx[m->nl[k]]);
        y[4] = type;
        if (def) {
            y[5] = static_cast<uint8_t>(m->midx[sym_msec(o, m, s)]);
        } else {
            y[5] = 0;
        }
        /* .comm: undefined external, n_value the size, n_desc's high byte log2 of the alignment */
        if (!def && s->common == 1 && s->value)
            desc |= static_cast<uint16_t>(std::countr_zero(s->value) << 8);
        y[6] = static_cast<uint8_t>(desc);
        y[7] = static_cast<uint8_t>(desc >> 8);
        p64(y + 8, def ? sym_addr(o, m, s) : s->common == 1 ? s->size : 0);
    }
    memcpy(b + m->stroff, m->str, m->strsize);
}

} // namespace obj
