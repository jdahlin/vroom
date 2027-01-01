/*
 * coff.c: the COFF relocatable object (x86-64, IMAGE_FILE_MACHINE_AMD64) from the model of obj/obj.h,
 * byte for byte as LLVM MC's WinCOFFObjectWriter writes it for x86_64-w64-mingw32.  See obj.h ("COFF")
 * for what sections and symbols mean here; unwind.c writes .xdata/.pdata into the model first.
 *
 * coff_finish writes .pdata (unwind.c) and creates .llvm_addrsig when asked, lays the model out, resolves
 * every fixup in layout order (in place, or a relocation: coff_resolve) and builds the tables; coff_emit
 * writes the file into a buffer of the returned size.  elf_finish/elf_emit call them for an OBJ_COFF
 * object, so callers write any object the same way.  Errors go to o->err and coff_finish returns 0.
 *
 * Output (as MC):
 *   file header (20) | section headers (40 each, in section-number order) |
 *   per section in creation order: its data (none for uninitialized data), its relocations (10 each;
 *   from 0xffff on, a first record holding the count, IMAGE_SCN_LNK_NRELOC_OVFL) |
 *   symbol table (18-byte records) | string table (a 4-byte size, then the names longer than 8)
 * Section numbers follow creation order, associative COMDAT sections (and .CRT$*, for MSVC) last.  The symbol table: per
 * section its symbol with a section-definition record (size, relocation count, a JamCRC of the data,
 * the associated section, the COMDAT selection), then the section's COMDAT symbol; then every
 * registered symbol in registration order (temporaries only with .scl 3), each weak external followed
 * by its ".weak.NAME.default[.UNIQUE]" definition; then one .file symbol per .file name.  The header's
 * time stamp is 0.  Names longer than 8 are in the string table, tail-merged as StringTableBuilder does.
 */
module;

#include <string_view>
#include <optional>
#include <array>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "common/bytes.h"
#include "common/literal.h"
#include "obj/obj.h"

module obj;

import :internal;

extern "C++" {

namespace obj
{

static constexpr int CoffEntrySection = 0, CoffEntrySymbol = 1,
                     CoffEntryWeakDefault = 2, CoffEntryFile = 3;
static constexpr uint32_t COFF_RELOC_SECTION =
    0x80000000u; /* CoffRelocation.target: a section's symbol */
static constexpr auto COFF_SECTIONS_MAX =
    65279; /* beyond: /bigobj, not written */

struct CoffRelocation {
    uint32_t offset, target;
    uint16_t type;
};

struct CoffEntry { /* one symbol-table record and its auxiliary records */
    uint8_t kind, aux_count, storage_class, has_definition;
    uint32_t ref;   /* the section, ElfSym or .file name */
    uint32_t link;  /* a weak external: the entry its auxiliary record names */
    uint32_t index; /* in the symbol table */
    const char *name;
    uint32_t length, string_offset;
    uint32_t value;
    int32_t section_number;
    uint16_t type;
    uint32_t comdat_of; /* the section whose COMDAT symbol this is */
};

struct CoffOut {
    CoffRelocation *relocations = nullptr;
    uint32_t relocation_count = 0;
    uint32_t *relocation_first = nullptr; /* per section */
    obj::Vector<CoffEntry> entries;
    uint32_t *entry_of = nullptr; /* per ElfSym: entry + 1 */
    uint32_t *section_entry = nullptr, *section_number = nullptr,
             *section_order = nullptr, *section_string = nullptr;
    uint64_t *raw_offset = nullptr, *relocation_offset = nullptr;
    uint32_t symbol_count = 0; /* records, auxiliary ones too */
    uint8_t *strings = nullptr;
    uint32_t string_size = 0;
    uint64_t symbol_offset = 0, string_offset = 0, size = 0;
    uint32_t *symidx = nullptr;
    uint32_t symidx_count = 0; /* R_VCC_COFF_SYMIDX fixups */
    uint32_t addrsig = 0;      /* .llvm_addrsig section */
    uint32_t *creation =
        nullptr; /* sections in MC's creation order (coff_section_late's last) */
    /* temporaries a relocation names themselves (arm64, coff_relocation) */
    obj::Vector<uint32_t> named;
    uint8_t *is_comdat_key =
        nullptr; /* per ElfSym: a section's COMDAT symbol (in the table even when temporary) */
};

/* ---- the per-object state (obj/internal.cppm) ---- */

obj::CoffState *coff_state(obj::ElfObj *o)
{
    if (!o->coff) {
        o->coff = static_cast<obj::CoffState *>(
            common::region_push(&o->arena, sizeof *o->coff, 8));
        common::RegionAllocator arena = {&o->arena};
        *o->coff = obj::CoffState{};
        o->coff->files = decltype(o->coff->files)(arena);
        o->coff->frames = decltype(o->coff->frames)(arena);
        o->coff->codes = decltype(o->coff->codes)(arena);
        o->coff->arm64_codes = decltype(o->coff->arm64_codes)(arena);
        o->coff->arm64_epilogues = decltype(o->coff->arm64_epilogues)(arena);
        o->coff->current = -1;
    }
    return o->coff;
}

uint32_t coff_fragment_latest(obj::ElfObj *o, uint32_t sec)
{
    uint32_t f = sec;
    while (obj::elf_frag(o, f)->cont)
        f = obj::elf_frag(o, f)->cont;
    return f;
}

uint32_t coff_label_here(obj::ElfObj *o, uint32_t frag)
{
    uint32_t y = obj::elf_sym_anon(o, "", 0);
    obj::elf_symp(o, y)->flags |= obj::EsymTemp;
    obj::elf_define(o, y, frag, obj::elf_frag(o, frag)->size);
    return y;
}

uint32_t coff_section(obj::ElfObj *o, const char *name, uint32_t len,
                      uint32_t characteristics, uint32_t comdat_sym,
                      int selection)
{
    uint32_t s = obj::elf_find_section(o, name, len, comdat_sym);
    if (s)
        return s;
    uint32_t type = 0;
    if (characteristics & obj::CoffScnUninitData) {
        type = obj::ShtNobits;
    } else {
        type = obj::ShtProgbits;
    }
    s = obj::elf_section(o, name, len, type, characteristics, 0, comdat_sym);
    obj::elf_sec(o, s)->comdat = static_cast<uint8_t>(selection);
    return s;
}

uint32_t coff_section_unique(obj::ElfObj *o, const char *name, uint32_t len,
                             uint32_t characteristics, uint32_t comdat_sym,
                             int selection, uint32_t unique_id)
{
    for (uint32_t i = 1; i < o->nsec; i++) {
        obj::ElfSec *se = obj::elf_sec(o, i);
        if (se->unique == unique_id + 1 && se->len == len &&
            se->group == comdat_sym && !memcmp(se->name, name, len))
            return i;
    }
    uint32_t type = 0;
    if (characteristics & obj::CoffScnUninitData) {
        type = obj::ShtNobits;
    } else {
        type = obj::ShtProgbits;
    }
    uint32_t s = obj::elf_section_create(o, name, len, type, characteristics, 0,
                                         comdat_sym);
    obj::elf_sec(o, s)->comdat = static_cast<uint8_t>(selection);
    obj::elf_sec(o, s)->unique = unique_id + 1;
    return s;
}

void coff_section_late(obj::ElfObj *o, uint32_t sec)
{
    obj::CoffState *c = obj::coff_state(o);
    if (c->late_count < 8)
        c->late_sections[c->late_count++] = sec;
}

void coff_file_name(obj::ElfObj *o, const char *name, uint32_t len)
{
    obj::CoffState *c = obj::coff_state(o);
    char *p = static_cast<char *>(common::region_push(&o->arena, len + 1, 1));
    memcpy(p, name, len);
    p[len] = 0;
    c->files.push_back({.name = p, .length = len});
}

void coff_align_common(obj::ElfObj *o, uint32_t sym, unsigned log2_align)
{
    uint32_t s = obj::coff_section(
        o, ".drectve", 8, obj::CoffScnLnkInfo | obj::CoffScnLnkRemove, 0, 0);
    uint32_t frag = obj::coff_fragment_latest(o, s);
    obj::ElfSym *y = obj::elf_symp(o, sym);
    std::array<char, 16> tail;
    int k = snprintf(tail.data(), sizeof tail, "\",%u", log2_align);
    obj::elf_data(o, frag);
    obj::elf_bytes(o, frag, " -aligncomm:\"", 13);
    obj::elf_bytes(o, frag, y->name, y->len);
    obj::elf_bytes(o, frag, tail.data(), static_cast<size_t>(k));
}

/* ---- fixups ---- */

static int coff_is_temporary(const obj::ElfSym *y)
{
    return (y->flags & obj::EsymTemp) ||
           (y->len >= 2 && y->name[0] == '.' && y->name[1] == 'L');
}

/* in the symbol table: registered, not a section's, not a temporary (unless .scl 3 put it there) */
static int coff_in_table(const obj::ElfSym *y)
{
    if (y->flags & (obj::EsymSection | obj::EsymNosymtab))
        return 0;
    return !coff_is_temporary(y) || y->coff_class == obj::CoffClassStatic;
}

/* ---- arm64 ---- */

/* the relocation of fixup type t ("ARM64 Processors", PE format); a TLS
   offset is one from the start of .tls, a section */
static std::optional<uint16_t> coff_arm64_type(uint32_t t)
{
    switch (t) {
    case RAarch64Jump26:
    case RAarch64Call26:
        return ImageRelArm64Branch26;
    case RAarch64Condbr19:
        return ImageRelArm64Branch19;
    case RAarch64Tstbr14:
        return ImageRelArm64Branch14;
    case RAarch64AdrPrelPgHi21:
    case RAarch64AdrPrelPgHi21Nc:
        return ImageRelArm64PagebaseRel21;
    case RAarch64AdrPrelLo21:
        return ImageRelArm64Rel21;
    case RAarch64AddAbsLo12Nc:
        return ImageRelArm64Pageoffset12a;
    case RAarch64Ldst8AbsLo12Nc:
    case RAarch64Ldst16AbsLo12Nc:
    case RAarch64Ldst32AbsLo12Nc:
    case RAarch64Ldst64AbsLo12Nc:
    case RAarch64Ldst128AbsLo12Nc:
        return ImageRelArm64Pageoffset12l;
    case RAarch64TlsleAddTprelHi12:
        return ImageRelArm64SecrelHigh12a;
    case RAarch64TlsleAddTprelLo12Nc:
        return ImageRelArm64SecrelLow12a;
    case RAarch64Abs32:
        return ImageRelArm64Addr32;
    case RAarch64Prel32:
        return ImageRelArm64Rel32;
    case RAarch64Abs64:
        return ImageRelArm64Addr64;
    case RVccCoffImgrel32:
        return ImageRelArm64Addr32nb;
    case RVccCoffSecrel32:
        return ImageRelArm64Secrel;
    case RVccCoffSection:
        return ImageRelArm64Section;
    default:
        return {};
    }
}

/* v into x's field: a resolved value, or (addend) what a relocation adds to
   its symbol, which adrp has in bytes */
static void coff_arm64_patch(obj::ElfObj *o, obj::ElfFix *x, int64_t v,
                             bool addend)
{
    uint32_t word = 0;
    switch (x->type) {
    case RVccCoffWords18:
        // TODO: #2114 a longer function needs several .pdata rows
        if (v & 3 || v < 0 || v >= int64_t{1} << 20) {
            obj::elf_error(o, "a function of over 1 MB has no unwind "
                              "information yet");
            return;
        }
        word = common::vbytes_load_u32(x->p);
        common::bytes_store(x->p, word | static_cast<uint32_t>(v >> 2), 4);
        return;
    case RVccCoffImgrel32:
    case RVccCoffSecrel32:
        common::bytes_store(x->p, static_cast<uint32_t>(v), 4);
        return;
    case RVccCoffSection:
        common::bytes_store(x->p, static_cast<uint32_t>(v), 2);
        return;
    case RX86648:
        x->type = RVccAbs8;
        break;
    case RAarch64TlsleAddTprelHi12:
        word = common::vbytes_load_u32(x->p);
        word |= (static_cast<uint32_t>(v >> 12) & 0xfff) << 10;
        common::bytes_store(x->p, word, 4);
        return;
    case RAarch64TlsleAddTprelLo12Nc:
        word = common::vbytes_load_u32(x->p);
        word |= (static_cast<uint32_t>(v) & 0xfff) << 10;
        common::bytes_store(x->p, word, 4);
        return;
    case RAarch64AdrPrelPgHi21:
    case RAarch64AdrPrelPgHi21Nc:
        if (!addend)
            break;
        if (v < -(int64_t{1} << 20) || v >= int64_t{1} << 20) {
            obj::elf_error(o, "an offset of over 1 MB from a symbol");
            return;
        }
        word = common::vbytes_load_u32(x->p);
        word |= (static_cast<uint32_t>(v) & 3) << 29 |
                (static_cast<uint32_t>(v >> 2) & 0x7ffff) << 5;
        common::bytes_store(x->p, word, 4);
        return;
    default:
        break;
    }
    obj::elf_patch(o, x, v);
}

static void coff_patch(obj::ElfObj *o, obj::ElfFix *x, int64_t v,
                       bool addend = false)
{
    if (o->machine == obj::EmAarch64)
        coff_arm64_patch(o, x, v, addend);
    else
        obj::x64_patch(o, x, v);
}

static void coff_relocation(obj::ElfObj *o, CoffOut *w, obj::ElfFix *x,
                            uint64_t p, uint16_t type, obj::ElfSym *a,
                            uint32_t aid, int64_t c)
{
    uint32_t sec = obj::elf_frag(o, x->frag)->sec;
    uint32_t target = aid;
    if (a->flags &
        obj::EsymSection) /* the model's section symbol: the writer's */
        target = COFF_RELOC_SECTION | obj::symsec(o, a);
    else if (coff_is_temporary(a) && a->coff_class != obj::CoffClassStatic &&
             !w->is_comdat_key[aid]) {
        /* MC: a temporary becomes its section's symbol and its offset */
        if (!obj::insec(a)) {
            obj::elf_error(o, "undefined temporary symbol '%s'", a->name);
            return;
        }
        /* (arm64: an instruction holds an offset below 1 MB alone, a branch
           none: past that the temporary is in the symbol table itself) */
        const auto offset = static_cast<int64_t>(obj::symoff(o, a));
        if (o->machine == obj::EmAarch64 &&
            (offset + c >= int64_t{1} << 20 || obj::a64_pcrel(x->type)) &&
            x->type < RVccCoffImgrel32) {
            a->coff_class = obj::CoffClassStatic;
            w->named.push_back(aid);
        } else {
            c += offset;
            target = COFF_RELOC_SECTION | obj::symsec(o, a);
        }
    }
    const bool arm64 = o->machine == obj::EmAarch64;
    if (type == (arm64 ? ImageRelArm64Rel32 : ImageRelAmd64Rel32))
        c += 4; /* relative to the end of the field */
    if (arm64 && c && obj::a64_pcrel(x->type) && x->type != RAarch64Prel32) {
        obj::elf_error(o, "a branch to an offset from '%s'", a->name);
        return;
    }
    coff_patch(o, x, c, true);
    w->relocations[w->relocation_count++] =
        VCC_LITERAL(CoffRelocation, (uint32_t)p, target, type);
    obj::elf_sec(o, sec)->nfix_reloc++;
}

static void coff_resolve(obj::ElfObj *o, CoffOut *w, obj::ElfFix *x)
{
    obj::ElfFrag *f = obj::elf_frag(o, x->frag);
    uint32_t s = f->sec;
    uint64_t p = f->base + x->off;
    uint32_t aid = x->v.add;
    obj::ElfSym *a = nullptr;
    if (aid) {
        a = obj::elf_symp(o, aid);
    } else {
        a = nullptr;
    }
    obj::ElfSym *b = nullptr;
    if (x->v.sub) {
        b = obj::elf_symp(o, x->v.sub);
    } else {
        b = nullptr;
    }
    int64_t c = x->v.c;
    uint32_t t = x->type;
    if (t == RVccAbs8)
        t = x->type = RX86648;
    if (a && !(a->flags & obj::EsymDefined) && a->alias) {
        aid = a->alias;
        a = obj::elf_symp(o, aid);
    } /* x = undefined: x is that */
    if (a && (a->flags & obj::EsymAbs)) {
        c += static_cast<int64_t>(a->value);
        a = nullptr;
    }
    if (b && (b->flags & obj::EsymAbs)) {
        c -= static_cast<int64_t>(b->value);
        b = nullptr;
    }
    if (t == RVccCoffSymidx) {
        if (!a || b) {
            obj::elf_error(o, "expected a symbol in '.symidx'");
            return;
        }
        w->symidx[w->symidx_count++] = static_cast<uint32_t>(
            x - common::object_at<obj::ElfFix>(o->fixes.base));
        return;
    }
    if (b) {
        if (!obj::insec(b)) {
            obj::elf_error(
                o,
                "symbol '%s' can not be undefined in a subtraction expression",
                b->name);
            return;
        }
        if (!a) {
            obj::elf_error(o, "expected relocatable expression");
            return;
        }
        if (obj::insec(a) && obj::symsec(o, a) == obj::symsec(o, b) &&
            obj::pcrel_resolves_locally(o, a)) {
            coff_patch(o, x,
                       static_cast<int64_t>(obj::symoff(o, a)) -
                           static_cast<int64_t>(obj::symoff(o, b)) + c);
            return;
        }
        /* a - b as REL32 (MC: also for an 8-byte field); b is taken to be in the fixup's section */
        uint16_t relative = ImageRelAmd64Rel32;
        bool represented =
            t == RX866432 || t == RX866432s || t == RX866464 || t == RX8664Pc32;
        if (o->machine == obj::EmAarch64) {
            relative = ImageRelArm64Rel32;
            represented = t == RAarch64Abs32 || t == RAarch64Prel32;
        }
        if (!represented) {
            obj::elf_error(o, "Cannot represent this expression");
            return;
        }
        coff_relocation(o, w, x, p, relative, a, aid,
                        static_cast<int64_t>(p) -
                            static_cast<int64_t>(obj::symoff(o, b)) + c);
        return;
    }
    int pcrel = 0;
    if (o->machine == obj::EmAarch64)
        pcrel = obj::a64_pcrel(t);
    else
        pcrel = obj::x64_pcrel(t);
    if (!a) {
        int64_t selected = 0;
        if (pcrel) {
            selected = c - static_cast<int64_t>(p);
        } else {
            selected = c;
        }
        coff_patch(o, x, selected);
        return;
    }
    if (pcrel && !x->pad && obj::insec(a) && obj::symsec(o, a) == s &&
        obj::pcrel_resolves_locally(o, a)) {
        coff_patch(o, x,
                   static_cast<int64_t>(obj::symoff(o, a)) + c -
                       static_cast<int64_t>(p));
        return;
    }
    if (o->machine == obj::EmAarch64) {
        if (auto type = coff_arm64_type(t))
            coff_relocation(o, w, x, p, *type, a, aid, c);
        else
            obj::elf_error(o, "unsupported relocation type %u", t);
        return;
    }
    uint16_t type = 0;
    switch (t) {
    case RX8664Pc32:
    case RX8664Plt32:
    case RX8664Gotpcrel:
    case RX8664Gotpcrelx:
    case RX8664RexGotpcrelx:
    case RX8664Gottpoff:
    case RX8664Tlsgd:
    case RX8664Tlsld:
    case RX8664Gotpc32:
        type = ImageRelAmd64Rel32;
        break;
    case RX866432:
    case RX866432s:
    case RX8664Got32:
    case RX8664Tpoff32:
    case RX8664Dtpoff32:
    case RX8664Size32:
        type = ImageRelAmd64Addr32;
        break;
    case RX866464:
    case RX8664Tpoff64:
    case RX8664Dtpoff64:
    case RX8664Gotoff64:
    case RX8664Size64:
        type = ImageRelAmd64Addr64;
        break;
    case RVccCoffImgrel32:
        type = ImageRelAmd64Addr32nb;
        break;
    case RVccCoffSecrel32:
        type = ImageRelAmd64Secrel;
        break;
    case RVccCoffSection:
        type = ImageRelAmd64Section;
        break;
    default:
        obj::elf_error(o, "unsupported relocation type");
        return;
    }
    coff_relocation(o, w, x, p, type, a, aid, c);
}

/* ---- symbols and strings ---- */

static uint32_t coff_entry_add(CoffOut *w, int kind, uint32_t ref)
{
    CoffEntry *e = &w->entries.emplace_back();
    e->kind = static_cast<uint8_t>(kind);
    e->ref = ref;
    return w->entries.size() - 1;
}

static uint32_t coff_entry_of(obj::ElfObj *o, CoffOut *w, uint32_t sym)
{
    if (!w->entry_of[sym])
        w->entry_of[sym] = coff_entry_add(w, obj::CoffEntrySymbol, sym) + 1;
    return w->entry_of[sym] - 1;
}

static int coff_is_external(const obj::ElfSym *y)
{
    if (y->bind != obj::StbLocal || y->common == 1 || y->coff_weak)
        return 1;
    return !(y->flags & obj::EsymDefined) &&
           !y->alias; /* undefined and not a variable */
}

/* the string table (StringTableBuilder, WinCOFF: offsets from 4, a suffix of the previous shares it) */
static void coff_strings(obj::ElfObj *o, CoffOut *w, common::StringRef *v,
                         uint32_t n)
{
    uint32_t size = common::string_table_layout(v, n, 4);
    auto *t = static_cast<uint8_t *>(common::region_push(&o->arena, size, 8));

    common::bytes_store(t, size, 4);
    common::string_table_fill(t, v, n, 0);
    w->strings = t;
    w->string_size = size;
}

static void coff_symbols(obj::ElfObj *o, CoffOut *w)
{
    uint32_t ns = o->nsec;
    obj::CoffState *cs = o->coff;
    w->entry_of = static_cast<uint32_t *>(
        common::region_push(&o->arena, sizeof(uint32_t) * o->nsym, 8));
    memset(w->entry_of, 0, sizeof(uint32_t) * o->nsym);
    /* sections, each with its COMDAT symbol */
    for (uint32_t i = 1; i < ns; i++) {
        uint32_t s = w->creation[i];
        obj::ElfSec *se = obj::elf_sec(o, s);
        uint32_t e = coff_entry_add(w, obj::CoffEntrySection, s);
        w->section_entry[s] = e;
        if (se->group && se->comdat != obj::CoffSelectAssociative) {
            uint32_t k = coff_entry_of(o, w, se->group);
            if (w->entries[k].comdat_of) {
                obj::elf_error(o, "two sections have the same comdat");
                return;
            }
            w->entries[k].comdat_of = s;
        }
    }
    /* the registered symbols, in order */
    uint32_t *regs = common::object_at<uint32_t>(o->regs.base),
             weak_defaults = 0;
    for (uint32_t r = 0; r < o->nreg; r++) {
        uint32_t id = regs[r];
        obj::ElfSym *y = obj::elf_symp(o, id);
        if (!coff_in_table(y))
            continue;
        uint32_t e = coff_entry_of(o, w, id);
        w->entries[e].has_definition = 1;
        if (!y->coff_weak)
            continue;
        obj::ElfSym *t = nullptr;
        if (y->alias) {
            t = obj::elf_symp(o, y->alias);
        } else {
            t = nullptr;
        }
        if (t && (!(t->flags & obj::EsymDefined) || t->bind != obj::StbLocal) &&
            coff_in_table(t)) {
            uint32_t k = coff_entry_of(
                o, w, y->alias); /* an alias of an external: that symbol */
            w->entries[e].link = k + 1;
        } else {
            uint32_t k = coff_entry_add(w, obj::CoffEntryWeakDefault, id);
            w->entries[e].link = k + 1;
            weak_defaults++;
        }
    }
    for (uint32_t id : w->named)
        w->entries[coff_entry_of(o, w, id)].has_definition = 1;
    /* their records */
    for (auto &entry : w->entries) {
        CoffEntry *e = &entry;
        if (e->kind == obj::CoffEntrySection) {
            obj::ElfSec *se = obj::elf_sec(o, e->ref);
            e->name = se->name;
            e->length = se->len;
            e->section_number = static_cast<int32_t>(w->section_number[e->ref]);
            e->storage_class = obj::CoffClassStatic;
            e->aux_count = 1;
            continue;
        }
        obj::ElfSym *y = obj::elf_symp(o, e->ref);
        int defined = obj::insec(y), absolute = (y->flags & obj::EsymAbs) != 0;
        uint32_t value = 0;
        if (y->common == 1 && coff_is_external(y)) {
            value = static_cast<uint32_t>(y->size);
        } else if (defined) {
            value = static_cast<uint32_t>(obj::symoff(o, y));
        } else if (absolute) {
            value = static_cast<uint32_t>(y->value);
        } else {
            value = 0;
        }
        int32_t number = 0;
        if (defined) {
            number = static_cast<int32_t>(w->section_number[obj::symsec(o, y)]);
        } else if (absolute) {
            number = -1;
        } else {
            number = 0;
        }
        uint8_t cls = 0;
        if (y->coff_class) {
            cls = y->coff_class;
        } else if (coff_is_external(y)) {
            cls = obj::CoffClassExternal;
        } else {
            cls = obj::CoffClassStatic;
        }
        if (e->kind == obj::CoffEntryWeakDefault) {
            char *n = static_cast<char *>(
                common::region_push(&o->arena, y->len + 16, 1));
            memcpy(n, ".weak.", 6);
            memcpy(n + 6, y->name, y->len);
            memcpy(n + 6 + y->len, ".default", 9);
            e->name = n;
            e->length = y->len + 14;
            e->value = value;
            if (number) {
                e->section_number = number;
            } else {
                e->section_number = -1;
            }
            e->type = y->coff_type;
            e->storage_class = cls;
            continue;
        }
        e->name = y->name;
        e->length = y->len;
        if (y->coff_weak) {
            e->storage_class = ImageSymClassWeakExternal;
            e->aux_count = 1;
            continue;
        }
        if (!e->has_definition) { /* a COMDAT symbol never registered: its name and section (MC) */
            e->section_number =
                static_cast<int32_t>(w->section_number[e->comdat_of]);
            continue;
        }
        e->value = value;
        e->section_number = number;
        e->type = y->coff_type;
        e->storage_class = cls;
    }
    if (weak_defaults) { /* MC's setWeakDefaultNames: ".NAME" of the first external definition (not COMDAT, if one is) */
        CoffEntry *unique = nullptr;
        for (int comdat = 0; comdat < 2 && !unique; comdat++)
            for (uint32_t i = 0; i < w->entries.size() && !unique; i++) {
                CoffEntry *e = &w->entries[i];
                if (e->kind != obj::CoffEntrySymbol ||
                    e->storage_class != obj::CoffClassExternal)
                    continue;
                if (e->section_number <= 0 && e->section_number != -1)
                    continue;
                if (!comdat && e->section_number > 0 &&
                    (obj::elf_sec(o, w->section_order[e->section_number])
                         ->flags &
                     obj::CoffScnLnkComdat))
                    continue;
                unique = e;
            }
        if (unique)
            for (auto &entry : w->entries) {
                CoffEntry *e = &entry;
                if (e->kind != obj::CoffEntryWeakDefault)
                    continue;
                char *n = static_cast<char *>(common::region_push(
                    &o->arena, e->length + unique->length + 2, 1));
                memcpy(n, e->name, e->length);
                n[e->length] = '.';
                memcpy(n + e->length + 1, unique->name, unique->length);
                e->name = n;
                e->length += unique->length + 1;
            }
    }
    for (uint32_t i = 0; cs && i < cs->files.size(); i++) {
        uint32_t k = coff_entry_add(w, obj::CoffEntryFile, i);
        CoffEntry *e = &w->entries[k];
        e->name = ".file";
        e->length = 5;
        e->section_number = -2;
        e->storage_class = ImageSymClassFile;
        e->aux_count = static_cast<uint8_t>((cs->files[i].length + 17) / 18);
    }
    uint32_t index = 0;
    for (auto &entry : w->entries) {
        entry.index = index;
        index += 1 + entry.aux_count;
    }
    w->symbol_count = index;
    /* the string table: long section names, then long symbol names */
    auto *sv = static_cast<common::StringRef *>(common::region_push(
        &o->arena, sizeof(common::StringRef) * (ns + w->entries.size() + 1),
        8));
    uint32_t n = 0;
    for (uint32_t i = 1; i < ns; i++) {
        uint32_t s = w->creation[i];
        obj::ElfSec *se = obj::elf_sec(o, s);
        w->section_string[s] = 0;
        if (se->len > 8)
            sv[n++] = VCC_LITERAL(common::StringRef, se->name, se->len,
                                  &w->section_string[s]);
    }
    for (auto &entry : w->entries) {
        CoffEntry *e = &entry;
        if (e->length > 8)
            sv[n++] = VCC_LITERAL(common::StringRef, e->name, e->length,
                                  &e->string_offset);
    }
    coff_strings(o, w, sv, n);
}

/* ---- finish ---- */

static uint32_t coff_symbol_index(obj::ElfObj *o, CoffOut *w, uint32_t target)
{
    if (target & COFF_RELOC_SECTION)
        return w->entries[w->section_entry[target & ~COFF_RELOC_SECTION]].index;
    if (!w->entry_of[target]) {
        obj::elf_error(
            o, "relocation against '%s', which is not in the symbol table",
            obj::elf_symp(o, target)->name);
        return 0;
    }
    return w->entries[w->entry_of[target] - 1].index;
}

size_t coff_finish(obj::ElfObj *o)
{
    auto *w = static_cast<CoffOut *>(
        common::region_push(&o->arena, sizeof(CoffOut), 8));
    *w = CoffOut{};
    w->entries = decltype(w->entries)(common::RegionAllocator{&o->arena});
    w->named = decltype(w->named)(common::RegionAllocator{&o->arena});
    o->fin = w;
    if (o->machine != obj::EmX8664 && o->machine != obj::EmAarch64) {
        obj::elf_error(o, "COFF objects are written for x86-64 and arm64 only");
        return 0;
    }
    if (o->coff && !o->coff->frames.empty())
        obj::coff_pdata_write(o);
    if (o->has_err)
        return 0;
    if (o->has_addrsig)
        w->addrsig = obj::coff_section(o, ".llvm_addrsig", 13,
                                       obj::CoffScnLnkRemove, 0, 0);
    uint32_t ns = o->nsec;
    w->creation = static_cast<uint32_t *>(
        common::region_push(&o->arena, sizeof(uint32_t) * ns, 8));
    uint32_t late = o->coff ? o->coff->late_count : 0, k = 1;
    /* (no COFF state: no late section, and no member to read) */
    const uint32_t *late_list = nullptr;
    if (o->coff)
        late_list = o->coff->late_sections;
    for (uint32_t s = 1; s < ns; s++) {
        int is_late = 0;
        for (auto late_section : common::vspan(late_list, late))
            is_late |= late_section == s;
        if (!is_late)
            w->creation[k++] = s;
    }
    for (auto late_section : common::vspan(late_list, late))
        w->creation[k++] = late_section;
    if (ns - 1 > COFF_SECTIONS_MAX) {
        obj::elf_error(
            o,
            "too many sections for a COFF object (%u; /bigobj is not written)",
            ns - 1);
        return 0;
    }
    obj::elf_layout(o);
    /* section numbers: associative COMDAT sections after the others (MC, for link.exe), and for
       link.exe all of the run-time library's tables with them: it links an object's in the order of
       their numbers, that of the definitions ([basic.start.dynamic]/2) */
    w->section_number = static_cast<uint32_t *>(
        common::region_push(&o->arena, sizeof(uint32_t) * ns * 4, 8));
    w->section_order = w->section_number + ns;
    w->section_entry = w->section_number + 2 * ns;
    w->section_string = w->section_number + 3 * ns;
    uint32_t number = 1;
    for (int assoc = 0; assoc < 2; assoc++)
        for (uint32_t i = 1, s = 0; i < ns; i++)
            if (s = w->creation[i],
                (obj::elf_sec(o, s)->comdat == obj::CoffSelectAssociative ||
                 (o->coff_msvc &&
                  !strncmp(obj::elf_sec(o, s)->name, ".CRT$", 5))) == assoc) {
                w->section_order[number] = s;
                w->section_number[s] = number++;
            }
    for (uint32_t s = 1; s < ns; s++) {
        obj::ElfSec *se = obj::elf_sec(o, s);
        if (se->align > 13) {
            obj::elf_error(
                o, "section '%s': alignment %llu is more than COFF's 8192",
                se->name, 1ull << se->align);
            return 0;
        }
        if (se->comdat == obj::CoffSelectAssociative &&
            (!se->group || !obj::insec(obj::elf_symp(o, se->group)))) {
            obj::elf_error(
                o,
                "cannot make section %s associative with sectionless symbol %s",
                se->name, se->group ? obj::elf_symp(o, se->group)->name : "");
            return 0;
        }
        se->nfix_reloc = 0;
    }
    w->is_comdat_key =
        static_cast<uint8_t *>(common::region_push(&o->arena, o->nsym + 1, 8));
    memset(w->is_comdat_key, 0, o->nsym + 1);
    for (uint32_t s = 1; s < ns;
         s++) /* (MC: a relocation names a temporary COMDAT symbol itself) */
        if (obj::elf_sec(o, s)->group &&
            obj::elf_sec(o, s)->comdat != obj::CoffSelectAssociative)
            w->is_comdat_key[obj::elf_sec(o, s)->group] = 1;
    /* fixups, in layout order */
    w->relocations = static_cast<CoffRelocation *>(common::region_push(
        &o->arena, sizeof(CoffRelocation) * (o->nfix + 1), 8));
    w->symidx = static_cast<uint32_t *>(
        common::region_push(&o->arena, sizeof(uint32_t) * (o->nfix + 1), 8));
    auto *fx = common::object_at<obj::ElfFix>(o->fixes.base);
    ELF_EACH_FIXUP_IN_LAYOUT(o, fx, i)
    coff_resolve(o, w, &fx[i]);
    if (o->has_err)
        return 0;
    w->relocation_first = static_cast<uint32_t *>(
        common::region_push(&o->arena, sizeof(uint32_t) * (ns + 1), 8));
    for (uint32_t s = 1, k2 = 0; s <= ns; s++) {
        w->relocation_first[s] = k2;
        if (s < ns)
            k2 += obj::elf_sec(o, s)->nfix_reloc;
    }
    coff_symbols(o, w);
    if (o->has_err)
        return 0;
    for (auto entry : common::vspan(w->symidx, w->symidx_count)) {
        obj::ElfFix *x = &fx[entry];
        obj::ElfSym *a = obj::elf_symp(o, x->v.add);
        uint32_t index = 0;
        if (w->entry_of[x->v.add]) {
            index = w->entries[w->entry_of[x->v.add] - 1].index;
        } else if (obj::insec(a)) {
            index = w->entries[w->section_entry[obj::symsec(o, a)]].index;
        } else {
            index = 0;
        }
        common::bytes_store(x->p, index, 4);
    }
    if (w->addrsig) { /* the symbols' indices (a temporary: its section's), registered ones only */
        auto *b = static_cast<uint8_t *>(common::region_push(
            &o->arena, 5 * static_cast<size_t>(o->naddrsig) + 1, 1));
        uint32_t n = 0;
        for (uint32_t i = 0; i < o->naddrsig; i++) {
            obj::ElfSym *y = obj::elf_symp(o, o->addrsig[i]);
            if (!y->reg)
                continue;
            if (!coff_is_temporary(y) && w->entry_of[o->addrsig[i]])
                n += common::leb128_unsigned_store(
                    b + n, w->entries[w->entry_of[o->addrsig[i]] - 1].index);
            else if (obj::insec(y))
                n += common::leb128_unsigned_store(
                    b + n,
                    w->entries[w->section_entry[obj::symsec(o, y)]].index);
        }
        obj::elf_bytes(o, w->addrsig, b, n);
        obj::elf_sec(o, w->addrsig)->size = n;
    }
    for (uint32_t i = 0; i < w->relocation_count; i++)
        w->relocations[i].target =
            coff_symbol_index(o, w, w->relocations[i].target);
    if (o->has_err)
        return 0;
    /* file offsets: each section's data, then its relocations */
    w->raw_offset = static_cast<uint64_t *>(
        common::region_push(&o->arena, sizeof(uint64_t) * ns * 2, 8));
    w->relocation_offset = w->raw_offset + ns;
    uint64_t off = 20 + 40 * static_cast<uint64_t>(ns - 1);
    for (uint32_t i = 1; i < ns; i++) {
        uint32_t s = w->creation[i];
        obj::ElfSec *se = obj::elf_sec(o, s);
        w->raw_offset[s] = 0;
        w->relocation_offset[s] = 0;
        if (!(se->flags & obj::CoffScnUninitData)) {
            w->raw_offset[s] = off;
            off += se->size;
        }
        if (se->nfix_reloc) {
            w->relocation_offset[s] = off;
            off += 10 * (static_cast<uint64_t>(se->nfix_reloc) +
                         (se->nfix_reloc >= 0xffff));
        }
    }
    w->symbol_offset = off;
    off += 18 * static_cast<uint64_t>(w->symbol_count);
    w->string_offset = off;
    off += w->string_size;
    if (off > 0xffffffffu) {
        obj::elf_error(o, "COFF object larger than 4 GB");
        return 0;
    }
    w->size = off;
    return off;
}

/* ---- emit ---- */

static void coff_section_name(uint8_t *p, const obj::ElfSec *se,
                              uint32_t string_offset)
{
    if (se->len <= 8) {
        memcpy(p, se->name, se->len);
        return;
    }
    if (string_offset <= 9999999) {
        std::array<char, 9> t;
        int k = snprintf(t.data(), sizeof t, "/%u", string_offset);
        memcpy(p, t.data(), static_cast<size_t>(k));
        return;
    }
    static constexpr std::string_view b64 =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    p[0] = p[1] = '/';
    for (int i = 0; i < 6; i++)
        p[7 - i] = static_cast<uint8_t>(b64[(string_offset >> (6 * i)) & 63]);
}

void coff_emit(obj::ElfObj *o, uint8_t *b)
{
    auto *w = static_cast<CoffOut *>(o->fin);
    obj::CoffState *cs = o->coff;
    uint32_t ns = o->nsec;
    std::array<uint32_t, 256> crc_table;
    memset(b, 0, w->size);
    for (uint32_t i = 0; i < 256; i++) {
        uint32_t c = i;
        for (int k = 0; k < 8; k++) {
            if (c & 1) {
                c = 0xedb88320u ^ (c >> 1);
            } else {
                c = c >> 1;
            }
        }
        crc_table[i] = c;
    }
    uint16_t machine = ImageFileMachineAmd64;
    if (o->machine == obj::EmAarch64)
        machine = ImageFileMachineArm64;
    common::bytes_store(b, machine, 2);
    common::bytes_store(b + 2, ns - 1, 2);
    common::bytes_store(b + 8, w->symbol_offset, 4);
    common::bytes_store(b + 12, w->symbol_count, 4);
    auto *crc = static_cast<uint32_t *>(
        common::region_push(&o->arena, sizeof(uint32_t) * ns, 8));
    for (uint32_t s = 1; s < ns; s++) {
        obj::ElfSec *se = obj::elf_sec(o, s);
        uint32_t n = se->nfix_reloc, c = 0;
        crc[s] = 0;
        if (w->raw_offset[s]) {
            uint8_t *d = b + w->raw_offset[s];
            obj::elf_section_bytes_copy(o, s, d);
            for (auto entry : common::vspan(d, se->size))
                c = crc_table[(c ^ entry) & 0xff] ^
                    (c >> 8); /* JamCRC from 0 (MC) */
            crc[s] = c;
        }
        uint8_t *r = b + w->relocation_offset[s];
        if (n >= 0xffff) {
            common::bytes_store(r, static_cast<uint64_t>(n) + 1, 4);
            r += 10;
        }
        for (uint32_t i = w->relocation_first[s];
             i < w->relocation_first[s + 1]; i++, r += 10) {
            common::bytes_store(r, w->relocations[i].offset, 4);
            common::bytes_store(r + 4, w->relocations[i].target, 4);
            common::bytes_store(r + 8, w->relocations[i].type, 2);
        }
    }
    for (uint32_t k = 1; k < ns; k++) { /* headers, in section-number order */
        uint32_t s = w->section_order[k], n = obj::elf_sec(o, s)->nfix_reloc;
        obj::ElfSec *se = obj::elf_sec(o, s);
        uint8_t *h = b + 20 + 40 * static_cast<uint64_t>(k - 1);
        coff_section_name(h, se, w->section_string[s]);
        common::bytes_store(h + 16, se->size, 4);
        common::bytes_store(h + 20, w->raw_offset[s], 4);
        common::bytes_store(h + 24, w->relocation_offset[s], 4);
        uint64_t selected = 0;
        if (n >= 0xffff) {
            selected = 0xffff;
        } else {
            selected = n;
        }
        common::bytes_store(h + 32, selected, 2);
        common::bytes_store(
            h + 36,
            static_cast<uint32_t>(se->flags) | (se->align + 1) << 20 |
                (n >= 0xffff ? static_cast<uint32_t>(ImageScnLnkNrelocOvfl)
                             : 0),
            4);
    }
    uint8_t *y = b + w->symbol_offset;
    for (auto &entry : w->entries) {
        CoffEntry *e = &entry;
        if (e->length <= 8)
            memcpy(y, e->name, e->length);
        else
            common::bytes_store(y + 4, e->string_offset, 4);
        common::bytes_store(y + 8, e->value, 4);
        common::bytes_store(y + 12, static_cast<uint16_t>(e->section_number),
                            2);
        common::bytes_store(y + 14, e->type, 2);
        y[16] = e->storage_class;
        y[17] = e->aux_count;
        y += 18;
        if (e->kind == obj::CoffEntrySection) {
            obj::ElfSec *se = obj::elf_sec(o, e->ref);
            uint32_t n = se->nfix_reloc, number = w->section_number[e->ref];
            if (se->comdat == obj::CoffSelectAssociative) {
                obj::ElfSym *k = obj::elf_symp(o, se->group);
                if (obj::insec(k)) {
                    number = w->section_number[obj::symsec(o, k)];
                } else {
                    number = 0;
                }
            }
            common::bytes_store(y, se->size, 4);
            uint64_t selected_2 = 0;
            if (n >= 0xffff) {
                selected_2 = 0xffff;
            } else {
                selected_2 = n;
            }
            common::bytes_store(y + 4, selected_2, 2);
            common::bytes_store(y + 8, crc[e->ref], 4);
            common::bytes_store(y + 12, number, 2);
            y[14] = se->comdat;
        } else if (e->kind == obj::CoffEntrySymbol &&
                   e->aux_count) { /* a weak external */
            common::bytes_store(y, w->entries[e->link - 1].index, 4);
            common::bytes_store(y + 4, obj::elf_symp(o, e->ref)->coff_weak, 4);
        } else if (e->kind == obj::CoffEntryFile) {
            memcpy(y, cs->files[e->ref].name, cs->files[e->ref].length);
        }
        y += 18 * static_cast<uint64_t>(e->aux_count);
    }
    memcpy(b + w->string_offset, w->strings, w->string_size);
}

} // namespace obj

} // extern "C++"
