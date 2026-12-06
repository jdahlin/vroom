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
 * Section numbers follow creation order, associative COMDAT sections last.  The symbol table: per
 * section its symbol with a section-definition record (size, relocation count, a JamCRC of the data,
 * the associated section, the COMDAT selection), then the section's COMDAT symbol; then every
 * registered symbol in registration order (temporaries only with .scl 3), each weak external followed
 * by its ".weak.NAME.default[.UNIQUE]" definition; then one .file symbol per .file name.  The header's
 * time stamp is 0.  Names longer than 8 are in the string table, tail-merged as StringTableBuilder does.
 */
#include <array>
#include "common/literal.h"
#include "../../obj/objimpl.h"
#include "platform/win/coff-format.h"
#include "common/leb128.h"
#include "common/string-table.h"
#include "common/span.h"

namespace obj
{

enum {
    COFF_ENTRY_SECTION,
    COFF_ENTRY_SYMBOL,
    COFF_ENTRY_WEAK_DEFAULT,
    COFF_ENTRY_FILE
};
#define COFF_RELOC_SECTION                                                     \
    0x80000000u /* CoffRelocation.target: a section's symbol */
constexpr auto COFF_SECTIONS_MAX = 65279; /* beyond: /bigobj, not written */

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
    CoffRelocation *relocations;
    uint32_t relocation_count;
    uint32_t *relocation_first; /* per section */
    CoffEntry *entries;
    uint32_t entry_count, entry_capacity;
    uint32_t *entry_of; /* per ElfSym: entry + 1 */
    uint32_t *section_entry, *section_number, *section_order, *section_string;
    uint64_t *raw_offset, *relocation_offset;
    uint32_t symbol_count; /* records, auxiliary ones too */
    uint8_t *strings;
    uint32_t string_size;
    uint64_t symbol_offset, string_offset, size;
    uint32_t *symidx;
    uint32_t symidx_count; /* R_VCC_COFF_SYMIDX fixups */
    uint32_t addrsig;      /* .llvm_addrsig section */
    uint32_t *
        creation; /* sections in MC's creation order (coff_section_late's last) */
    uint8_t *
        is_comdat_key; /* per ElfSym: a section's COMDAT symbol (in the table even when temporary) */

    /* the entry_count elements at entries */
    auto entries_range() const
    {
        return common::vspan(entries, entry_count);
    }
};

/* ---- the per-object state (objimpl.h) ---- */

VPRIV void *coff_grow(obj::ElfObj *o, void *old, uint32_t count,
                      uint32_t *capacity, size_t size)
{
    if (count < *capacity)
        return old;
    uint32_t n;
    if (*capacity) {
        n = *capacity * 2;
    } else {
        n = 16;
    }
    void *p = obj::rpush(&o->arena, size * n, 8);
    if (count)
        memcpy(p, old, size * count);
    *capacity = n;
    return p;
}

VPRIV obj::CoffState *coff_state(obj::ElfObj *o)
{
    if (!o->coff) {
        o->coff = static_cast<obj::CoffState *>(
            obj::rpush(&o->arena, sizeof *o->coff, 8));
        memset(o->coff, 0, sizeof *o->coff);
        o->coff->current = -1;
    }
    return o->coff;
}

VPRIV uint32_t coff_fragment_latest(obj::ElfObj *o, uint32_t sec)
{
    uint32_t f = sec;
    while (obj::elf_frag(o, f)->cont)
        f = obj::elf_frag(o, f)->cont;
    return f;
}

VPRIV uint32_t coff_label_here(obj::ElfObj *o, uint32_t frag)
{
    uint32_t y = obj::elf_sym_anon(o, "", 0);
    obj::elf_symp(o, y)->flags |= obj::ESYM_TEMP;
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
    uint32_t type;
    if (characteristics & obj::COFF_SCN_UNINIT_DATA) {
        type = obj::SHT_NOBITS;
    } else {
        type = obj::SHT_PROGBITS;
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
    uint32_t type;
    if (characteristics & obj::COFF_SCN_UNINIT_DATA) {
        type = obj::SHT_NOBITS;
    } else {
        type = obj::SHT_PROGBITS;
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
    char *p = static_cast<char *>(obj::rpush(&o->arena, len + 1, 1));
    memcpy(p, name, len);
    p[len] = 0;
    c->files = static_cast<__typeof__(c->files)>(obj::coff_grow(
        o, c->files, c->file_count, &c->file_capacity, sizeof *c->files));
    c->files[c->file_count].name = p;
    c->files[c->file_count].length = len;
    c->file_count++;
}

void coff_align_common(obj::ElfObj *o, uint32_t sym, unsigned log2_align)
{
    uint32_t s = obj::coff_section(
        o, ".drectve", 8, obj::COFF_SCN_LNK_INFO | obj::COFF_SCN_LNK_REMOVE, 0,
        0);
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
    return (y->flags & obj::ESYM_TEMP) ||
           (y->len >= 2 && y->name[0] == '.' && y->name[1] == 'L');
}

/* in the symbol table: registered, not a section's, not a temporary (unless .scl 3 put it there) */
static int coff_in_table(const obj::ElfSym *y)
{
    if (y->flags & (obj::ESYM_SECTION | obj::ESYM_NOSYMTAB))
        return 0;
    return !coff_is_temporary(y) || y->coff_class == obj::COFF_CLASS_STATIC;
}

static void coff_relocation(obj::ElfObj *o, CoffOut *w, obj::ElfFix *x,
                            uint64_t P, uint16_t type, obj::ElfSym *a,
                            uint32_t aid, int64_t c)
{
    uint32_t sec = obj::elf_frag(o, x->frag)->sec;
    uint32_t target = aid;
    if (a->flags &
        obj::ESYM_SECTION) /* the model's section symbol: the writer's */
        target = COFF_RELOC_SECTION | obj::symsec(o, a);
    else if (coff_is_temporary(a) && a->coff_class != obj::COFF_CLASS_STATIC &&
             !w->is_comdat_key[aid]) {
        /* MC: a temporary becomes its section's symbol and its offset */
        if (!obj::insec(a)) {
            obj::elf_error(o, "undefined temporary symbol '%s'", a->name);
            return;
        }
        c += static_cast<int64_t>(obj::symoff(o, a));
        target = COFF_RELOC_SECTION | obj::symsec(o, a);
    }
    if (type == IMAGE_REL_AMD64_REL32)
        c += 4; /* relative to the end of the field */
    obj::x64_patch(o, x, c);
    w->relocations[w->relocation_count++] =
        VCC_LITERAL(CoffRelocation, (uint32_t)P, target, type);
    obj::elf_sec(o, sec)->nfix_reloc++;
}

static void coff_resolve(obj::ElfObj *o, CoffOut *w, obj::ElfFix *x)
{
    obj::ElfFrag *f = obj::elf_frag(o, x->frag);
    uint32_t S = f->sec;
    uint64_t P = f->base + x->off;
    uint32_t aid = x->v.add;
    obj::ElfSym *a;
    if (aid) {
        a = obj::elf_symp(o, aid);
    } else {
        a = nullptr;
    }
    obj::ElfSym *b;
    if (x->v.sub) {
        b = obj::elf_symp(o, x->v.sub);
    } else {
        b = nullptr;
    }
    int64_t c = x->v.c;
    uint32_t t = x->type;
    if (t == R_VCC_ABS8)
        t = x->type = R_X86_64_8;
    if (a && !(a->flags & obj::ESYM_DEFINED) && a->alias) {
        aid = a->alias;
        a = obj::elf_symp(o, aid);
    } /* x = undefined: x is that */
    if (a && (a->flags & obj::ESYM_ABS)) {
        c += static_cast<int64_t>(a->value);
        a = nullptr;
    }
    if (b && (b->flags & obj::ESYM_ABS)) {
        c -= static_cast<int64_t>(b->value);
        b = nullptr;
    }
    if (t == R_VCC_COFF_SYMIDX) {
        if (!a || b) {
            obj::elf_error(o, "expected a symbol in '.symidx'");
            return;
        }
        w->symidx[w->symidx_count++] = static_cast<uint32_t>(
            x - reinterpret_cast<obj::ElfFix *>(o->fixes.base));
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
            obj::x64_patch(o, x,
                           static_cast<int64_t>(obj::symoff(o, a)) -
                               static_cast<int64_t>(obj::symoff(o, b)) + c);
            return;
        }
        /* a - b as REL32 (MC: also for an 8-byte field); b is taken to be in the fixup's section */
        if (t != R_X86_64_32 && t != R_X86_64_32S && t != R_X86_64_64 &&
            t != R_X86_64_PC32) {
            obj::elf_error(o, "Cannot represent this expression");
            return;
        }
        coff_relocation(o, w, x, P, IMAGE_REL_AMD64_REL32, a, aid,
                        static_cast<int64_t>(P) -
                            static_cast<int64_t>(obj::symoff(o, b)) + c);
        return;
    }
    int pcrel = obj::x64_pcrel(t);
    if (!a) {
        int64_t selected;
        if (pcrel) {
            selected = c - static_cast<int64_t>(P);
        } else {
            selected = c;
        }
        obj::x64_patch(o, x, selected);
        return;
    }
    if (pcrel && !x->pad && obj::insec(a) && obj::symsec(o, a) == S &&
        obj::pcrel_resolves_locally(o, a)) {
        obj::x64_patch(o, x,
                       static_cast<int64_t>(obj::symoff(o, a)) + c -
                           static_cast<int64_t>(P));
        return;
    }
    uint16_t type;
    switch (t) {
    case R_X86_64_PC32:
    case R_X86_64_PLT32:
    case R_X86_64_GOTPCREL:
    case R_X86_64_GOTPCRELX:
    case R_X86_64_REX_GOTPCRELX:
    case R_X86_64_GOTTPOFF:
    case R_X86_64_TLSGD:
    case R_X86_64_TLSLD:
    case R_X86_64_GOTPC32:
        type = IMAGE_REL_AMD64_REL32;
        break;
    case R_X86_64_32:
    case R_X86_64_32S:
    case R_X86_64_GOT32:
    case R_X86_64_TPOFF32:
    case R_X86_64_DTPOFF32:
    case R_X86_64_SIZE32:
        type = IMAGE_REL_AMD64_ADDR32;
        break;
    case R_X86_64_64:
    case R_X86_64_TPOFF64:
    case R_X86_64_DTPOFF64:
    case R_X86_64_GOTOFF64:
    case R_X86_64_SIZE64:
        type = IMAGE_REL_AMD64_ADDR64;
        break;
    case R_VCC_COFF_IMGREL32:
        type = IMAGE_REL_AMD64_ADDR32NB;
        break;
    case R_VCC_COFF_SECREL32:
        type = IMAGE_REL_AMD64_SECREL;
        break;
    case R_VCC_COFF_SECTION:
        type = IMAGE_REL_AMD64_SECTION;
        break;
    default:
        obj::elf_error(o, "unsupported relocation type");
        return;
    }
    coff_relocation(o, w, x, P, type, a, aid, c);
}

/* ---- symbols and strings ---- */

static uint32_t coff_entry_add(obj::ElfObj *o, CoffOut *w, int kind,
                               uint32_t ref)
{
    w->entries = static_cast<CoffEntry *>(obj::coff_grow(
        o, w->entries, w->entry_count, &w->entry_capacity, sizeof *w->entries));
    CoffEntry *e = &w->entries[w->entry_count];
    memset(e, 0, sizeof *e);
    e->kind = static_cast<uint8_t>(kind);
    e->ref = ref;
    return w->entry_count++;
}

static uint32_t coff_entry_of(obj::ElfObj *o, CoffOut *w, uint32_t sym)
{
    if (!w->entry_of[sym])
        w->entry_of[sym] =
            coff_entry_add(o, w, obj::COFF_ENTRY_SYMBOL, sym) + 1;
    return w->entry_of[sym] - 1;
}

static int coff_is_external(const obj::ElfSym *y)
{
    if (y->bind != obj::STB_LOCAL || y->common == 1 || y->coff_weak)
        return 1;
    return !(y->flags & obj::ESYM_DEFINED) &&
           !y->alias; /* undefined and not a variable */
}

/* the string table (StringTableBuilder, WinCOFF: offsets from 4, a suffix of the previous shares it) */
static void coff_strings(obj::ElfObj *o, CoffOut *w, common::StringRef *v,
                         uint32_t n)
{
    uint32_t size = common::string_table_layout(v, n, 4);
    auto *t = static_cast<uint8_t *>(obj::rpush(&o->arena, size, 8));

    obj::put(t, size, 4);
    common::string_table_fill(t, v, n, 0);
    w->strings = t;
    w->string_size = size;
}

static void coff_symbols(obj::ElfObj *o, CoffOut *w)
{
    uint32_t ns = o->nsec;
    obj::CoffState *cs = o->coff;
    w->entry_of = static_cast<uint32_t *>(
        obj::rpush(&o->arena, sizeof(uint32_t) * o->nsym, 8));
    memset(w->entry_of, 0, sizeof(uint32_t) * o->nsym);
    /* sections, each with its COMDAT symbol */
    for (uint32_t i = 1; i < ns; i++) {
        uint32_t s = w->creation[i];
        obj::ElfSec *se = obj::elf_sec(o, s);
        uint32_t e = coff_entry_add(o, w, obj::COFF_ENTRY_SECTION, s);
        w->section_entry[s] = e;
        if (se->group && se->comdat != obj::COFF_SELECT_ASSOCIATIVE) {
            uint32_t k = coff_entry_of(o, w, se->group);
            if (w->entries[k].comdat_of) {
                obj::elf_error(o, "two sections have the same comdat");
                return;
            }
            w->entries[k].comdat_of = s;
        }
    }
    /* the registered symbols, in order */
    uint32_t *regs = reinterpret_cast<uint32_t *>(o->regs.base),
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
        obj::ElfSym *t;
        if (y->alias) {
            t = obj::elf_symp(o, y->alias);
        } else {
            t = nullptr;
        }
        if (t &&
            (!(t->flags & obj::ESYM_DEFINED) || t->bind != obj::STB_LOCAL) &&
            coff_in_table(t)) {
            uint32_t k = coff_entry_of(
                o, w, y->alias); /* an alias of an external: that symbol */
            w->entries[e].link = k + 1;
        } else {
            uint32_t k = coff_entry_add(o, w, obj::COFF_ENTRY_WEAK_DEFAULT, id);
            w->entries[e].link = k + 1;
            weak_defaults++;
        }
    }
    /* their records */
    for (auto &entry : w->entries_range()) {
        CoffEntry *e = &entry;
        if (e->kind == obj::COFF_ENTRY_SECTION) {
            obj::ElfSec *se = obj::elf_sec(o, e->ref);
            e->name = se->name;
            e->length = se->len;
            e->section_number = static_cast<int32_t>(w->section_number[e->ref]);
            e->storage_class = obj::COFF_CLASS_STATIC;
            e->aux_count = 1;
            continue;
        }
        obj::ElfSym *y = obj::elf_symp(o, e->ref);
        int defined = obj::insec(y), absolute = (y->flags & obj::ESYM_ABS) != 0;
        uint32_t value;
        if (y->common == 1 && coff_is_external(y)) {
            value = static_cast<uint32_t>(y->size);
        } else if (defined) {
            value = static_cast<uint32_t>(obj::symoff(o, y));
        } else if (absolute) {
            value = static_cast<uint32_t>(y->value);
        } else {
            value = 0;
        }
        int32_t number;
        if (defined) {
            number = static_cast<int32_t>(w->section_number[obj::symsec(o, y)]);
        } else if (absolute) {
            number = -1;
        } else {
            number = 0;
        }
        uint8_t cls;
        if (y->coff_class) {
            cls = y->coff_class;
        } else if (coff_is_external(y)) {
            cls = obj::COFF_CLASS_EXTERNAL;
        } else {
            cls = obj::COFF_CLASS_STATIC;
        }
        if (e->kind == obj::COFF_ENTRY_WEAK_DEFAULT) {
            char *n =
                static_cast<char *>(obj::rpush(&o->arena, y->len + 16, 1));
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
            e->storage_class = IMAGE_SYM_CLASS_WEAK_EXTERNAL;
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
            for (uint32_t i = 0; i < w->entry_count && !unique; i++) {
                CoffEntry *e = &w->entries[i];
                if (e->kind != obj::COFF_ENTRY_SYMBOL ||
                    e->storage_class != obj::COFF_CLASS_EXTERNAL)
                    continue;
                if (e->section_number <= 0 && e->section_number != -1)
                    continue;
                if (!comdat && e->section_number > 0 &&
                    (obj::elf_sec(o, w->section_order[e->section_number])
                         ->flags &
                     obj::COFF_SCN_LNK_COMDAT))
                    continue;
                unique = e;
            }
        if (unique)
            for (auto &entry : w->entries_range()) {
                CoffEntry *e = &entry;
                if (e->kind != obj::COFF_ENTRY_WEAK_DEFAULT)
                    continue;
                char *n = static_cast<char *>(
                    obj::rpush(&o->arena, e->length + unique->length + 2, 1));
                memcpy(n, e->name, e->length);
                n[e->length] = '.';
                memcpy(n + e->length + 1, unique->name, unique->length);
                e->name = n;
                e->length += unique->length + 1;
            }
    }
    for (uint32_t i = 0; cs && i < cs->file_count; i++) {
        uint32_t k = coff_entry_add(o, w, obj::COFF_ENTRY_FILE, i);
        CoffEntry *e = &w->entries[k];
        e->name = ".file";
        e->length = 5;
        e->section_number = -2;
        e->storage_class = IMAGE_SYM_CLASS_FILE;
        e->aux_count = static_cast<uint8_t>((cs->files[i].length + 17) / 18);
    }
    uint32_t index = 0;
    for (auto &entry : w->entries_range()) {
        entry.index = index;
        index += 1 + entry.aux_count;
    }
    w->symbol_count = index;
    /* the string table: long section names, then long symbol names */
    auto *sv = static_cast<common::StringRef *>(obj::rpush(
        &o->arena, sizeof(common::StringRef) * (ns + w->entry_count + 1), 8));
    uint32_t n = 0;
    for (uint32_t i = 1; i < ns; i++) {
        uint32_t s = w->creation[i];
        obj::ElfSec *se = obj::elf_sec(o, s);
        w->section_string[s] = 0;
        if (se->len > 8)
            sv[n++] = VCC_LITERAL(common::StringRef, se->name, se->len,
                                  &w->section_string[s]);
    }
    for (auto &entry : w->entries_range()) {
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

static void coff_uleb(uint8_t *p, uint32_t *n, uint32_t v)
{
    *n += static_cast<uint32_t>(common::leb128_unsigned_store(p + *n, v));
}

size_t coff_finish(obj::ElfObj *o)
{
    auto *w = static_cast<CoffOut *>(obj::rpush(&o->arena, sizeof(CoffOut), 8));
    memset(w, 0, sizeof *w);
    o->fin = w;
    if (o->machine != obj::EM_X86_64) {
        obj::elf_error(o, "COFF objects are written for x86-64 only");
        return 0;
    }
    if (o->coff && o->coff->frame_count)
        obj::coff_unwind_finish(o);
    if (o->has_err)
        return 0;
    if (o->has_addrsig)
        w->addrsig = obj::coff_section(o, ".llvm_addrsig", 13,
                                       obj::COFF_SCN_LNK_REMOVE, 0, 0);
    uint32_t ns = o->nsec;
    w->creation = static_cast<uint32_t *>(
        obj::rpush(&o->arena, sizeof(uint32_t) * ns, 8));
    uint32_t late = o->coff ? o->coff->late_count : 0, k = 1;
    for (uint32_t s = 1; s < ns; s++) {
        int is_late = 0;
        for (auto late_section : common::vspan(o->coff->late_sections, late))
            is_late |= late_section == s;
        if (!is_late)
            w->creation[k++] = s;
    }
    for (auto late_section : common::vspan(o->coff->late_sections, late))
        w->creation[k++] = late_section;
    if (ns - 1 > COFF_SECTIONS_MAX) {
        obj::elf_error(
            o,
            "too many sections for a COFF object (%u; /bigobj is not written)",
            ns - 1);
        return 0;
    }
    obj::elf_layout(o);
    /* section numbers: associative COMDAT sections after the others (MC, for link.exe) */
    w->section_number = static_cast<uint32_t *>(
        obj::rpush(&o->arena, sizeof(uint32_t) * ns * 4, 8));
    w->section_order = w->section_number + ns;
    w->section_entry = w->section_number + 2 * ns;
    w->section_string = w->section_number + 3 * ns;
    uint32_t number = 1;
    for (int assoc = 0; assoc < 2; assoc++)
        for (uint32_t i = 1, s; i < ns; i++)
            if (s = w->creation[i], (obj::elf_sec(o, s)->comdat ==
                                     obj::COFF_SELECT_ASSOCIATIVE) == assoc) {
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
        if (se->comdat == obj::COFF_SELECT_ASSOCIATIVE &&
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
        static_cast<uint8_t *>(obj::rpush(&o->arena, o->nsym + 1, 8));
    memset(w->is_comdat_key, 0, o->nsym + 1);
    for (uint32_t s = 1; s < ns;
         s++) /* (MC: a relocation names a temporary COMDAT symbol itself) */
        if (obj::elf_sec(o, s)->group &&
            obj::elf_sec(o, s)->comdat != obj::COFF_SELECT_ASSOCIATIVE)
            w->is_comdat_key[obj::elf_sec(o, s)->group] = 1;
    /* fixups, in layout order */
    w->relocations = static_cast<CoffRelocation *>(
        obj::rpush(&o->arena, sizeof(CoffRelocation) * (o->nfix + 1), 8));
    w->symidx = static_cast<uint32_t *>(
        obj::rpush(&o->arena, sizeof(uint32_t) * (o->nfix + 1), 8));
    auto *fx = reinterpret_cast<obj::ElfFix *>(o->fixes.base);
    ELF_EACH_FIXUP_IN_LAYOUT(o, fx, i)
    coff_resolve(o, w, &fx[i]);
    if (o->has_err)
        return 0;
    w->relocation_first = static_cast<uint32_t *>(
        obj::rpush(&o->arena, sizeof(uint32_t) * (ns + 1), 8));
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
        uint32_t index;
        if (w->entry_of[x->v.add]) {
            index = w->entries[w->entry_of[x->v.add] - 1].index;
        } else if (obj::insec(a)) {
            index = w->entries[w->section_entry[obj::symsec(o, a)]].index;
        } else {
            index = 0;
        }
        obj::put(x->p, index, 4);
    }
    if (w->addrsig) { /* the symbols' indices (a temporary: its section's), registered ones only */
        auto *b = static_cast<uint8_t *>(
            obj::rpush(&o->arena, 5 * static_cast<size_t>(o->naddrsig) + 1, 1));
        uint32_t n = 0;
        for (uint32_t i = 0; i < o->naddrsig; i++) {
            obj::ElfSym *y = obj::elf_symp(o, o->addrsig[i]);
            if (!y->reg)
                continue;
            if (!coff_is_temporary(y) && w->entry_of[o->addrsig[i]])
                coff_uleb(b, &n,
                          w->entries[w->entry_of[o->addrsig[i]] - 1].index);
            else if (obj::insec(y))
                coff_uleb(
                    b, &n,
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
        obj::rpush(&o->arena, sizeof(uint64_t) * ns * 2, 8));
    w->relocation_offset = w->raw_offset + ns;
    uint64_t off = 20 + 40 * static_cast<uint64_t>(ns - 1);
    for (uint32_t i = 1; i < ns; i++) {
        uint32_t s = w->creation[i];
        obj::ElfSec *se = obj::elf_sec(o, s);
        w->raw_offset[s] = 0;
        w->relocation_offset[s] = 0;
        if (!(se->flags & obj::COFF_SCN_UNINIT_DATA)) {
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
    static const char b64[] =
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
    obj::put(b, 0x8664, 2);
    obj::put(b + 2, ns - 1, 2);
    obj::put(b + 8, w->symbol_offset, 4);
    obj::put(b + 12, w->symbol_count, 4);
    auto *crc = static_cast<uint32_t *>(
        obj::rpush(&o->arena, sizeof(uint32_t) * ns, 8));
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
            obj::put(r, static_cast<uint64_t>(n) + 1, 4);
            r += 10;
        }
        for (uint32_t i = w->relocation_first[s];
             i < w->relocation_first[s + 1]; i++, r += 10) {
            obj::put(r, w->relocations[i].offset, 4);
            obj::put(r + 4, w->relocations[i].target, 4);
            obj::put(r + 8, w->relocations[i].type, 2);
        }
    }
    for (uint32_t k = 1; k < ns; k++) { /* headers, in section-number order */
        uint32_t s = w->section_order[k], n = obj::elf_sec(o, s)->nfix_reloc;
        obj::ElfSec *se = obj::elf_sec(o, s);
        uint8_t *h = b + 20 + 40 * static_cast<uint64_t>(k - 1);
        coff_section_name(h, se, w->section_string[s]);
        obj::put(h + 16, se->size, 4);
        obj::put(h + 20, w->raw_offset[s], 4);
        obj::put(h + 24, w->relocation_offset[s], 4);
        uint64_t selected;
        if (n >= 0xffff) {
            selected = 0xffff;
        } else {
            selected = n;
        }
        obj::put(h + 32, selected, 2);
        obj::put(h + 36,
                 static_cast<uint32_t>(se->flags) |
                     static_cast<uint32_t>(se->align + 1) << 20 |
                     (n >= 0xffff ? IMAGE_SCN_LNK_NRELOC_OVFL : 0),
                 4);
    }
    uint8_t *y = b + w->symbol_offset;
    for (auto &entry : w->entries_range()) {
        CoffEntry *e = &entry;
        if (e->length <= 8)
            memcpy(y, e->name, e->length);
        else
            obj::put(y + 4, e->string_offset, 4);
        obj::put(y + 8, e->value, 4);
        obj::put(y + 12, static_cast<uint16_t>(e->section_number), 2);
        obj::put(y + 14, e->type, 2);
        y[16] = e->storage_class;
        y[17] = e->aux_count;
        y += 18;
        if (e->kind == obj::COFF_ENTRY_SECTION) {
            obj::ElfSec *se = obj::elf_sec(o, e->ref);
            uint32_t n = se->nfix_reloc, number = w->section_number[e->ref];
            if (se->comdat == obj::COFF_SELECT_ASSOCIATIVE) {
                obj::ElfSym *k = obj::elf_symp(o, se->group);
                if (obj::insec(k)) {
                    number = w->section_number[obj::symsec(o, k)];
                } else {
                    number = 0;
                }
            }
            obj::put(y, se->size, 4);
            uint64_t selected_2;
            if (n >= 0xffff) {
                selected_2 = 0xffff;
            } else {
                selected_2 = n;
            }
            obj::put(y + 4, selected_2, 2);
            obj::put(y + 8, crc[e->ref], 4);
            obj::put(y + 12, number, 2);
            y[14] = se->comdat;
        } else if (e->kind == obj::COFF_ENTRY_SYMBOL &&
                   e->aux_count) { /* a weak external */
            obj::put(y, w->entries[e->link - 1].index, 4);
            obj::put(y + 4, obj::elf_symp(o, e->ref)->coff_weak, 4);
        } else if (e->kind == obj::COFF_ENTRY_FILE) {
            memcpy(y, cs->files[e->ref].name, cs->files[e->ref].length);
        }
        y += 18 * static_cast<uint64_t>(e->aux_count);
    }
    memcpy(b + w->string_offset, w->strings, w->string_size);
}

} // namespace obj
