/*
 * elf.c: in-memory ELF64 relocatable writer (arm64 and x86-64), byte-compatible with LLVM MC.
 * See obj/obj.h for the model.
 *
 * elf_finish lays the object out (elf_layout), resolves every fixup in layout order (the per-CPU
 * code in arch/<cpu>/obj/fixup.c either patches the bytes or calls elf_reloc), builds the tables and
 * returns the file size; elf_emit then writes that many bytes into a caller buffer, so the caller
 * decides whether the object goes to a file, a pipe or memory.  Errors (an undefined temporary
 * symbol, a write failure) are recorded in o->err and make elf_finish return 0; the ELF bytes must
 * stay identical to clang's, so any change here is checked with src/scripts/vas-obj.py.
 *
 * Output layout (as ELFObjectWriter writes it):
 *   ELF header | section data in section order, each aligned |
 *   .symtab (align 8) | .rela.* in section order (align 8) | .strtab |
 *   pad to 8 | section headers
 * Header order: NULL, .strtab, then each section followed by its .rela,
 * then .symtab.  .strtab holds both section and symbol names, tail-merged
 * the way StringTableBuilder does (strings sorted by reversed spelling,
 * descending; a string that ends the previous one shares its bytes).
 */
module;

#include <array>
#include <errno.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "common/bytes.h"
#include "common/literal.h"
#include "obj/obj.h"

module obj;

import :internal;

extern "C++" {

namespace obj
{

/* Relocation records, kept per section in layout order. */
struct Rel {
    uint64_t off;
    uint32_t sym, type;
    int64_t addend;
    uint32_t sec, pad;
};

/* [gabi] an index from here on is no 16-bit field's: SHN_XINDEX in st_shndx,
   the index in .symtab_shndx; the count of headers in the first one */
static constexpr uint32_t shn_loreserve = 0xff00;
static constexpr uint16_t shn_xindex = 0xffff;

struct Out {
    Rel *rel;
    uint32_t nrel;
    uint32_t *symtab;
    uint32_t nsymtab, nlocal; /* symbol ids in output order */
    uint32_t symtab_idx, group_name;
    uint32_t as_idx, as_name, as_size;
    uint64_t as_off;
    uint8_t *as_data; /* .llvm_addrsig */
    uint64_t
        *goff; /* per section: its group's data, when it is the first member */
    uint8_t *strtab;
    uint32_t strsize;
    uint32_t *secname, *relaname;
    uint32_t symtab_name, strtab_name;
    uint64_t *secoff, *relaoff, symoff_, stroff, shoff, size;
    uint32_t *relbeg; /* per section: first Rel index */
    uint32_t nshdr;
    uint32_t shndx_idx, shndx_name; /* .symtab_shndx, 0: not needed */
    uint64_t shndx_off;
    uint32_t *next_member; /* per section: the next of its group, or 0 */
};

static Out out_of(obj::ElfObj *o)
{
    (void)o;
    Out z{};
    memset(&z, 0, sizeof z);
    return z;
}

void elf_reloc(obj::ElfObj *o, Out *w, obj::ElfFix *x, uint64_t p,
               uint32_t type, obj::ElfSym *a, uint32_t aid, int64_t add)
{
    uint32_t s = obj::elf_frag(o, x->frag)->sec;
    /* local symbols become section + offset, except (MC's shouldRelocateWithSymbol) in a
	 * SHF_MERGE section with an addend: the linker would find the piece at offset+addend,
	 * so "" + 1 could land in the next string */
    /* GOT and TLS relocations name the symbol (MC); TLS ones make it STT_TLS */
    int tls = type >= 523 && type <= 573;
    int keep = tls || type == RAarch64AdrGotPage ||
               type == RAarch64Ld64GotLo12Nc || type == RAarch64GotLdPrel19;

    if (o->machine == obj::EmX8664)
        keep = obj::x64_keepsym(type, &tls) ||
               x->pad; /* (sym@PLT names sym, MC) */
    if (a && tls && a->type == obj::SttNotype)
        a->type = obj::SttTls;
    if (a && !keep && obj::insec(a) && a->bind == obj::StbLocal &&
        !(a->flags & obj::EsymSection) && a->type != obj::SttGnuIfunc &&
        !(add && (obj::elf_sec(o, obj::symsec(o, a))->flags & obj::ShfMerge))) {
        add += static_cast<int64_t>(obj::symoff(o, a));
        aid = obj::elf_sec(o, obj::symsec(o, a))->sym;
        obj::elf_symp(o, aid)->flags |= obj::EsymUsed;
    } else if (a) {
        if ((a->flags & obj::EsymTemp) && !obj::insec(a)) {
            obj::elf_error(o, "undefined temporary symbol '%s'", a->name);
            return;
        }
        a->flags |= obj::EsymUsed;
    }
    Rel *r = &w->rel[w->nrel++];
    r->off = p;
    r->sym = aid;
    r->type = type;
    r->addend = add;
    r->sec = s;
    obj::elf_sec(o, s)->nfix_reloc++;
}

/* ---- string table ---- */

/* .strtab: tail-merged as StringTableBuilder (common/string-table.h), offsets from 1 */
static void build_strtab(obj::ElfObj *o, Out *w, common::StringRef *v,
                         uint32_t n)
{
    uint32_t size = common::string_table_layout(v, n, 1);
    auto *t = static_cast<uint8_t *>(common::region_push(&o->arena, size, 8));

    t[0] = 0;
    common::string_table_fill(t, v, n, 0);
    w->strtab = t;
    w->strsize = size;
}

/* ---- finish ---- */

static size_t elf_finish_tail(obj::ElfObj *o, Out *w);

size_t elf_finish(obj::ElfObj *o)
{
    if (o->format == obj::ObjCoff)
        return obj::coff_finish(o);
    Out *w = static_cast<Out *>(common::region_push(&o->arena, sizeof *w, 8));
    *w = out_of(o);
    o->fin = w;
    obj::elf_layout(o);
    /* fixups, in layout order */
    w->rel = static_cast<Rel *>(
        common::region_push(&o->arena, sizeof(Rel) * (o->nfix + 1), 8));
    auto *fx = common::object_at<obj::ElfFix>(o->fixes.base);
    ELF_EACH_FIXUP_IN_LAYOUT(o, fx, i)
    obj::elf_resolve(o, w, &fx[i]);
    return elf_finish_tail(o, w);
}

static size_t elf_finish_tail(obj::ElfObj *o, Out *w)
{
    uint32_t ns = o->nsec;
    if (o->has_err)
        return 0;
    /* relocations are already grouped by section (sections processed in order) */
    w->relbeg = static_cast<uint32_t *>(
        common::region_push(&o->arena, sizeof(uint32_t) * (ns + 1), 8));
    {
        uint32_t k = 0;
        for (uint32_t s = 1; s < ns; s++) {
            w->relbeg[s] = k;
            k += obj::elf_sec(o, s)->nfix_reloc;
        }
        w->relbeg[ns] = k;
    }
    /* section groups: the first member section carries the SHT_GROUP header */
    int ngroup = 0;
    size_t member_bytes = sizeof(uint32_t) * ns;
    size_t last_bytes = sizeof(uint32_t) * (o->nsym + 1);
    w->next_member = static_cast<uint32_t *>(
        common::region_push(&o->arena, member_bytes, 8));
    memset(w->next_member, 0, member_bytes);
    /* per group symbol: its last member so far */
    auto *last_member =
        static_cast<uint32_t *>(common::region_push(&o->arena, last_bytes, 8));
    memset(last_member, 0, last_bytes);
    for (uint32_t s = 1; s < ns; s++) {
        obj::ElfSec *se = obj::elf_sec(o, s);
        se->gidx = 0;
        if (!se->group)
            continue;
        uint32_t last = last_member[se->group];
        last_member[se->group] = s;
        if (last) {
            w->next_member[last] = s;
            continue;
        }
        se->gidx = 1;
        ngroup++;
        obj::ElfSym *g = obj::elf_symp(o, se->group);
        if (!(g->flags & obj::EsymDefined) && !g->common) {
            g->common = 2;
            g->value = s;
        }
    }
    /* symbol table: locals then globals, creation order */
    w->symtab = static_cast<uint32_t *>(
        common::region_push(&o->arena, sizeof(uint32_t) * o->nsym * 2, 8));
    uint32_t *glob = w->symtab + o->nsym;
    uint32_t nl = 0, ng = 0;
    auto *rl = common::object_at<uint32_t>(o->regs.base);
    for (uint32_t r = 0; r < o->nreg; r++) {
        uint32_t i = rl[r];
        obj::ElfSym *y = obj::elf_symp(o, i);
        int in = 0;
        if (y->flags & obj::EsymSection)
            in = (y->flags & obj::EsymUsed) != 0;
        else if (y->flags & obj::EsymUsed)
            in = 1;
        else
            in = !(y->flags & (obj::EsymTemp | obj::EsymNosymtab));
        if (!in)
            continue;
        if (!(y->flags & obj::EsymDefined) && y->common != 2 &&
            y->bind == obj::StbLocal)
            y->bind = obj::StbGlobal;
        if (y->bind == obj::StbLocal)
            w->symtab[nl++] = i;
        else
            glob[ng++] = i;
    }
    { /* STT_FILE symbols first (MC) */
        uint32_t k = 0;
        for (uint32_t i = 0; i < nl; i++)
            if (obj::elf_symp(o, w->symtab[i])->type == obj::SttFile) {
                uint32_t t = w->symtab[i];
                memmove(w->symtab + k + 1, w->symtab + k,
                        (i - k) * sizeof(uint32_t));
                w->symtab[k++] = t;
            }
    }
    memmove(w->symtab + nl, glob, ng * sizeof(uint32_t));
    w->nsymtab = nl + ng;
    w->nlocal = nl;
    for (uint32_t k = 0; k < w->nsymtab; k++)
        obj::elf_symp(o, w->symtab[k])->idx = k + 1;
    /* section indices */
    uint32_t idx = 2;
    for (uint32_t s = 1; s < ns; s++) {
        obj::ElfSec *se = obj::elf_sec(o, s);
        if (se->gidx)
            se->gidx = idx++;
        se->idx = idx++;
        if (se->nfix_reloc) {
            se->rela_idx = idx++;
        } else {
            se->rela_idx = 0;
        }
    }
    if (o->has_addrsig) {
        w->as_idx = idx++;
    } else {
        w->as_idx = 0;
    }
    w->symtab_idx = idx++;
    if (idx > shn_loreserve)
        w->shndx_idx = idx++;
    w->nshdr = idx;
    if (w->as_idx) { /* ULEB128 symbol indices of the listed symbols in the symbol table */
        w->as_data = static_cast<uint8_t *>(common::region_push(
            &o->arena, 5 * static_cast<size_t>(o->naddrsig) + 1, 1));
        uint32_t n = 0;
        for (uint32_t i = 0; i < o->naddrsig; i++) {
            uint32_t id = o->addrsig[i];
            obj::ElfSym *y = obj::elf_symp(o, id);
            if (!y->idx || y->idx > w->nsymtab || w->symtab[y->idx - 1] != id) {
                /* not in the table (a temporary): its section's symbol (MC) */
                if (!(y->flags & obj::EsymDefined) || (y->flags & obj::EsymAbs))
                    continue;
                id = obj::elf_sec(o, obj::symsec(o, y))->sym;
                y = obj::elf_symp(o, id);
                if (!y->idx || y->idx > w->nsymtab ||
                    w->symtab[y->idx - 1] != id)
                    continue;
            }
            n += common::leb128_unsigned_store(w->as_data + n, y->idx);
        }
        w->as_size = n;
    }
    /* strings */
    uint32_t nstr = 0, cap = w->nsymtab + 2 * ns + 5;
    auto *sv = static_cast<common::StringRef *>(
        common::region_push(&o->arena, sizeof(common::StringRef) * cap, 8));
    w->secname = static_cast<uint32_t *>(
        common::region_push(&o->arena, sizeof(uint32_t) * ns * 2, 8));
    w->relaname = w->secname + ns;
    auto *symname = static_cast<uint32_t *>(
        common::region_push(&o->arena, sizeof(uint32_t) * (w->nsymtab + 1), 8));
    for (uint32_t s = 1; s < ns; s++) {
        obj::ElfSec *se = obj::elf_sec(o, s);
        sv[nstr++] =
            VCC_LITERAL(common::StringRef, se->name, se->len, &w->secname[s]);
        if (se->rela_idx) {
            char *rn = static_cast<char *>(
                common::region_push(&o->arena, se->len + 6, 1));
            memcpy(rn, ".rela", 5);
            memcpy(rn + 5, se->name, se->len);
            rn[se->len + 5] = 0;
            sv[nstr++] = VCC_LITERAL(common::StringRef, rn, se->len + 5,
                                     &w->relaname[s]);
        }
    }
    sv[nstr++] = VCC_LITERAL(common::StringRef, ".symtab", 7, &w->symtab_name);
    if (w->shndx_idx)
        sv[nstr++] =
            VCC_LITERAL(common::StringRef, ".symtab_shndx", 13, &w->shndx_name);
    if (w->as_idx)
        sv[nstr++] =
            VCC_LITERAL(common::StringRef, ".llvm_addrsig", 13, &w->as_name);
    if (ngroup)
        sv[nstr++] =
            VCC_LITERAL(common::StringRef, ".group", 6, &w->group_name);
    sv[nstr++] = VCC_LITERAL(common::StringRef, ".strtab", 7, &w->strtab_name);
    for (uint32_t k = 0; k < w->nsymtab; k++) {
        obj::ElfSym *y = obj::elf_symp(o, w->symtab[k]);
        if (y->flags & obj::EsymSection) {
            symname[k] = 0;
            continue;
        }
        if (!y->len) {
            symname[k] = 0;
            continue;
        }
        sv[nstr++] =
            VCC_LITERAL(common::StringRef, y->name, y->len, &symname[k]);
    }
    build_strtab(o, w, sv, nstr);
    for (uint32_t k = 0; k < w->nsymtab; k++)
        obj::elf_symp(o, w->symtab[k])->size_sub =
            symname[k]; /* reuse: name offset */
    /* file offsets */
    w->secoff = static_cast<uint64_t *>(
        common::region_push(&o->arena, sizeof(uint64_t) * ns * 3, 8));
    w->relaoff = w->secoff + ns;
    w->goff = w->secoff + 2 * ns;
    uint64_t off = 64;
    for (uint32_t s = 1; s < ns; s++) {
        obj::ElfSec *se = obj::elf_sec(o, s);
        off =
            common::align_up_power(off, static_cast<uint64_t>(1) << se->align);
        w->secoff[s] = off;
        if (se->type != obj::ShtNobits)
            off += se->size;
    }
    for (uint32_t s = 1; s < ns; s++) {
        obj::ElfSec *se = obj::elf_sec(o, s);
        if (!se->gidx)
            continue;
        off = common::align_up_power(off, 4);
        w->goff[s] = off;
        off += 4;
        for (uint32_t k = s; k; k = w->next_member[k]) {
            if (obj::elf_sec(o, k)->rela_idx) {
                off += 8;
            } else {
                off += 4;
            }
        }
    }
    off = common::align_up_power(off, 8);
    w->symoff_ = off;
    off += 24 * static_cast<uint64_t>(w->nsymtab + 1);
    if (w->shndx_idx) {
        w->shndx_off = off;
        off += 4 * static_cast<uint64_t>(w->nsymtab + 1);
    }
    for (uint32_t s = 1; s < ns; s++) {
        obj::ElfSec *se = obj::elf_sec(o, s);
        if (!se->rela_idx)
            continue;
        off = common::align_up_power(off, 8);
        w->relaoff[s] = off;
        off += 24 * static_cast<uint64_t>(se->nfix_reloc);
    }
    if (w->as_idx) {
        w->as_off = off;
        off += w->as_size;
    }
    w->stroff = off;
    off += w->strsize;
    off = common::align_up_power(off, 8);
    w->shoff = off;
    off += 64 * static_cast<uint64_t>(w->nshdr);
    w->size = off;
    return off;
}

static void shdr(uint8_t *p, uint32_t name, uint32_t type, uint64_t flags,
                 uint64_t off, uint64_t size, uint32_t link, uint32_t info,
                 uint64_t align, uint64_t entsize)
{
    common::vbytes_store_u32(p, name);
    common::vbytes_store_u32(p + 4, type);
    common::vbytes_store_u64(p + 8, flags);
    common::vbytes_store_u64(p + 16, 0);
    common::vbytes_store_u64(p + 24, off);
    common::vbytes_store_u64(p + 32, size);
    common::vbytes_store_u32(p + 40, link);
    common::vbytes_store_u32(p + 44, info);
    common::vbytes_store_u64(p + 48, align);
    common::vbytes_store_u64(p + 56, entsize);
}

void elf_emit(obj::ElfObj *o, uint8_t *b)
{
    if (o->format == obj::ObjCoff) {
        obj::coff_emit(o, b);
        return;
    }
    Out *w = static_cast<Out *>(o->fin);
    uint32_t ns = o->nsec;
    memset(b, 0, w->size);
    static std::array<const uint8_t, 16> ident = {0x7f, 'E', 'L', 'F',
                                                  2,    1,   1,   0};
    memcpy(b, ident.data(), 16);
    common::vbytes_store_u16(b + 16, 1);
    common::vbytes_store_u16(b + 18, o->machine);
    common::vbytes_store_u32(b + 20, 1);
    common::vbytes_store_u64(b + 40, w->shoff);
    common::vbytes_store_u16(b + 52, 64);
    common::vbytes_store_u16(b + 58, 64);
    if (w->nshdr < shn_loreserve)
        common::vbytes_store_u16(b + 60, static_cast<uint16_t>(w->nshdr));
    common::vbytes_store_u16(b + 62, 1);
    /* section data */
    for (uint32_t s = 1; s < ns; s++) {
        obj::ElfSec *se = obj::elf_sec(o, s);
        if (se->type == obj::ShtNobits)
            continue;
        obj::elf_section_bytes_copy(o, s, b + w->secoff[s]);
    }
    /* symtab */
    uint8_t *y = b + w->symoff_ + 24;
    for (uint32_t k = 0; k < w->nsymtab; k++, y += 24) {
        obj::ElfSym *s = obj::elf_symp(o, w->symtab[k]);
        uint16_t shndx = 0;
        uint32_t section = 0;
        uint64_t val = 0;
        if (s->flags & obj::EsymAbs) {
            shndx = 0xfff1;
            val = s->value;
        } else if (s->common == 1) {
            shndx = 0xfff2;
            val = s->value;
        } else if (s->common == 2)
            section = obj::elf_sec(o, static_cast<uint32_t>(s->value))->gidx;
        else if (s->flags & obj::EsymDefined) {
            section = obj::elf_sec(o, obj::symsec(o, s))->idx;
            val = obj::symoff(o, s);
        }
        if (section >= shn_loreserve) {
            shndx = shn_xindex;
            common::vbytes_store_u32(
                b + w->shndx_off + 4 * (static_cast<uint64_t>(k) + 1), section);
        } else if (section)
            shndx = static_cast<uint16_t>(section);
        uint8_t type = s->type;
        uint64_t size = s->size;
        if (s->alias) { /* mergeTypeForSet / inherited size */
            obj::ElfSym *b2 = obj::elf_symp(o, s->alias);
            uint8_t t = b2->type;
            switch (type) {
            case obj::SttGnuIfunc:
                if (t == obj::SttFunc || t == obj::SttObject ||
                    t == obj::SttNotype || t == obj::SttTls)
                    t = obj::SttGnuIfunc;
                break;
            case obj::SttFunc:
                if (t == obj::SttObject || t == obj::SttNotype ||
                    t == obj::SttTls)
                    t = obj::SttFunc;
                break;
            case obj::SttObject:
                if (t == obj::SttNotype)
                    t = obj::SttObject;
                break;
            case obj::SttTls:
                if (t == obj::SttObject || t == obj::SttNotype ||
                    t == obj::SttGnuIfunc || t == obj::SttFunc)
                    t = obj::SttTls;
                break;
            }
            type = t;
            if (!size && !(s->flags & obj::EsymSizeExpr))
                size = b2->size;
        }
        if ((type == obj::SttNotype || type == obj::SttObject) &&
            (s->flags & obj::EsymDefined) && !(s->flags & obj::EsymAbs) &&
            (obj::elf_sec(o, obj::symsec(o, s))->flags & obj::ShfTls))
            type = obj::
                SttTls; /* MC: labels in a TLS section (CombineSymbolTypes keeps TLS over OBJECT) */
        if (type == obj::SttGnuIfunc || s->bind == 10)
            b[7] = 3; /* ELFOSABI_GNU (MC) */
        common::vbytes_store_u32(y, s->size_sub);
        y[4] = static_cast<uint8_t>(s->bind << 4 | type);
        y[5] = s->vis;
        common::vbytes_store_u16(y + 6, shndx);
        common::vbytes_store_u64(y + 8, val);
        common::vbytes_store_u64(y + 16, size);
    }
    /* rela */
    for (uint32_t s = 1; s < ns; s++) {
        obj::ElfSec *se = obj::elf_sec(o, s);
        if (!se->rela_idx)
            continue;
        uint8_t *r = b + w->relaoff[s];
        for (uint32_t i = w->relbeg[s]; i < w->relbeg[s + 1]; i++, r += 24) {
            Rel *e = &w->rel[i];
            common::vbytes_store_u64(r, e->off);
            common::vbytes_store_u64(
                r + 8, static_cast<uint64_t>(
                           e->sym ? obj::elf_symp(o, e->sym)->idx : 0)
                               << 32 |
                           e->type);
            common::vbytes_store_u64(r + 16, static_cast<uint64_t>(e->addend));
        }
    }
    memcpy(b + w->stroff, w->strtab, w->strsize);
    /* headers */
    uint8_t *h = b + w->shoff;
    if (w->nshdr >= shn_loreserve)
        shdr(h, 0, 0, 0, 0, w->nshdr, 0, 0, 0, 0);
    shdr(h + 64, w->strtab_name, obj::ShtStrtab, 0, w->stroff, w->strsize, 0, 0,
         1, 0);
    for (uint32_t s = 1; s < ns; s++) {
        obj::ElfSec *se = obj::elf_sec(o, s);
        if (se->gidx) {
            uint8_t *g = b + w->goff[s];
            uint64_t n = 4;
            common::vbytes_store_u32(g, se->comdat);
            for (uint32_t k = s; k; k = w->next_member[k]) {
                obj::ElfSec *m = obj::elf_sec(o, k);
                common::vbytes_store_u32(g + n, m->idx);
                n += 4;
                if (m->rela_idx) {
                    common::vbytes_store_u32(g + n, m->rela_idx);
                    n += 4;
                }
            }
            shdr(h + 64 * se->gidx, w->group_name, 17 /* SHT_GROUP */, 0,
                 w->goff[s], n, w->symtab_idx, obj::elf_symp(o, se->group)->idx,
                 4, 4);
        }
        shdr(h + 64 * se->idx, w->secname[s], se->type, se->flags, w->secoff[s],
             se->size,
             se->linksec && se->linksec != UINT32_MAX
                 ? obj::elf_sec(o, se->linksec)->idx
                 : 0,
             0, static_cast<uint64_t>(1) << se->align, se->entsize);
        if (se->rela_idx)
            shdr(h + 64 * se->rela_idx, w->relaname[s], obj::ShtRela,
                 (se->flags & obj::ShfGroup) ? obj::ShfGroup : obj::ShfInfoLink,
                 w->relaoff[s], 24 * static_cast<uint64_t>(se->nfix_reloc),
                 w->symtab_idx, se->idx, 8, 24);
    }
    if (w->as_idx) {
        memcpy(b + w->as_off, w->as_data, w->as_size);
        shdr(h + 64 * w->as_idx, w->as_name, 0x6fff4c03 /* SHT_LLVM_ADDRSIG */,
             obj::ShfExclude, w->as_off, w->as_size, w->symtab_idx, 0, 1, 0);
    }
    shdr(h + 64 * w->symtab_idx, w->symtab_name, obj::ShtSymtab, 0, w->symoff_,
         24 * static_cast<uint64_t>(w->nsymtab + 1), 1, w->nlocal + 1, 8, 24);
    if (w->shndx_idx)
        shdr(h + 64 * static_cast<size_t>(w->shndx_idx), w->shndx_name,
             18 /* SHT_SYMTAB_SHNDX */, 0, w->shndx_off,
             4 * static_cast<uint64_t>(w->nsymtab + 1), w->symtab_idx, 0, 4, 4);
}

int elf_write_file(obj::ElfObj *o, const char *path)
{
    size_t n = obj::elf_finish(o);
    if (!n)
        return -1;
    auto *b = static_cast<uint8_t *>(common::region_push(&o->arena, n, 16));
    obj::elf_emit(o, b);
    int fd = port::file_create(path, 0644);
    if (fd < 0) {
        obj::elf_error(o, "%s: %s", path, strerror(errno));
        return -1;
    }
    if (!port::file_write_all(fd, b, n)) {
        obj::elf_error(o, "%s: %s", path, strerror(errno));
        port::file_close(fd);
        return -1;
    }
    port::file_close(fd);
    return 0;
}

} // namespace obj

} // extern "C++"
