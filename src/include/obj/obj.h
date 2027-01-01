#ifndef VCC_OBJ_H
#define VCC_OBJ_H
/*
 * In-memory ELF64 relocatable object writer for AArch64 and x86-64, byte-compatible
 * with LLVM MC's ELFObjectWriter (clang -c / -cc1as, LLVM 23).
 *
 * One ElfObj per thread; nothing is shared and nothing is locked.  All
 * storage comes from a few large lazily-committed mmap reservations owned
 * by the object, so emission never calls malloc and elf_reset() makes the
 * object reusable for the next TU with its pages still warm.
 *
 * Model (the same as MC's):
 *   section  - an output section; created in order, numbered from 1.
 *   frag     - (section, subsection) piece of a section.  Every section has
 *              frag "sec" itself for subsection 0 (frag id == section id for
 *              subsection 0).  Offsets handed out while emitting are
 *              frag-relative; elf_finish() lays the frags of a section out in
 *              subsection order.
 *   symbol   - created in first-reference order (that order is the symbol
 *              table order, locals first).  Section symbols are created
 *              with their section and only written if a relocation uses one.
 *   fixup    - a value (sym_add - sym_sub + c) to be stored at a frag offset
 *              under an R_AARCH64_* type.  elf_finish() resolves it in place
 *              when MC would (same section, local, pc-relative or a
 *              difference) and otherwise emits a RELA entry, against the
 *              section symbol for local symbols.
 *   mapping  - $x/$d symbols: call elf_code()/elf_data() before emitting
 *              instructions/data; the state is per section (as MC keeps it,
 *              across subsections).
 *
 * Errors are recorded in o->err (first one wins) and never abort.
 */
#include <array>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "common/bytes.h"
#include "common/hash-table.h"
#include "common/attributes.h"
#include "port/job-regions.h"
#include "common/region.h"

namespace obj
{

/* ELF constants used by callers */
inline constexpr int ShtProgbits = 1, ShtSymtab = 2, ShtStrtab = 3, ShtRela = 4,
                     ShtNote = 7, ShtNobits = 8, ShtInitArray = 14,
                     ShtFiniArray = 15, ShtPreinitArray = 16,
                     ShtX8664Unwind = 0x70000001, ShtGroup = 17;
inline constexpr uint32_t ShfWrite = 1, ShfAlloc = 2, ShfExecinstr = 4,
                          ShfMerge = 0x10, ShfStrings = 0x20,
                          ShfInfoLink = 0x40, ShfLinkOrder = 0x80,
                          ShfGroup = 0x200, ShfTls = 0x400,
                          ShfExclude = 0x80000000u;
inline constexpr int StbLocal = 0, StbGlobal = 1, StbWeak = 2;
inline constexpr int SttNotype = 0, SttObject = 1, SttFunc = 2, SttSection = 3,
                     SttFile = 4, SttTls = 6, SttGnuIfunc = 10;
inline constexpr int StvDefault = 0, StvInternal = 1, StvHidden = 2,
                     StvProtected = 3;

} // namespace obj
#include "arch/a64/reloc.h"
namespace obj
{
} // namespace obj
#include "arch/x64/reloc.h"
namespace obj
{

struct ElfChunk {
    obj::ElfChunk *next;
    uint32_t used, cap;
};

inline uint8_t *elf_chunk_data(obj::ElfChunk *p)
{
    return common::object_at<uint8_t>(p + 1);
}

struct ElfFrag {
    uint32_t sec;  /* owning section */
    int32_t sub;   /* subsection number */
    uint32_t next; /* next frag of the section, subsection order */
    uint32_t fix_head, fix_tail; /* fixups of this frag, in emission order */
    uint32_t has_align; /* an alignment was requested inside this frag */
    uint64_t size;      /* current frag-relative offset */
    uint64_t base;      /* section offset, valid after layout */
    obj::ElfChunk *head, *tail;
    uint32_t cont; /* elf_split: the frag that continues this one */
    uint8_t
        split; /* made by elf_split (its base is not known while assembling) */
    uint32_t aux; /* the assembler's use (its variable item) */
    uint32_t
        last_cont; /* last known continuation; cont retains the immediate successor */
};

struct ElfSec {
    const char *name;
    uint32_t len;
    uint32_t type, entsize;
    uint64_t flags;
    uint32_t align;         /* log2 */
    uint32_t sym;           /* section symbol */
    uint32_t nfix_reloc;    /* relocations left after resolution */
    uint32_t idx, rela_idx; /* header indices assigned by elf_finish */
    uint32_t group;         /* group signature symbol, 0 = none */
    uint32_t
        gidx; /* SHT_GROUP header index when this is the group's first section */
    uint8_t comdat; /* GRP_COMDAT */
    uint8_t map;    /* mapping state: 0 none, 1 code, 2 data */
    uint64_t size;  /* after layout */
    uint32_t
        linksec; /* SHF_LINK_ORDER: the section it follows (sh_link), 0 none */
    uint32_t
        linksym; /* ... and the symbol named (one section per symbol, as MC) */
    uint32_t
        unique; /* ".section ..., unique, N": N + 1 (never found by name alone), 0 none */
    uint32_t
        older; /* the section made before it with its name and group, 0 none */
};

struct ElfSym {
    const char *name;
    uint32_t len, hash;
    uint32_t frag; /* 0 = undefined / absolute (see flags) */
    uint8_t bind, type, vis, flags;
    uint64_t value; /* frag-relative until layout */
    uint64_t size;
    uint32_t size_add, size_sub; /* deferred .size expression */
    int64_t size_c;
    uint32_t idx;   /* symbol table index (elf_finish) */
    uint32_t alias; /* .set alias of this symbol: type and size merge from it */
    uint8_t reg;    /* registered (MC's Asm.symbols(): symbol-table order) */
    uint8_t common; /* 1 .comm: SHN_COMMON, value = alignment; 2 undefined group
				   signature: defined in section value's SHT_GROUP */
    /* COFF (o->format == OBJ_COFF): .def/.scl/.type and weak externals */
    uint16_t
        coff_type; /* .type N: IMAGE_SYM_DTYPE_* << 4 | base type (32: a function) */
    uint8_t
        coff_class; /* .scl N: IMAGE_SYM_CLASS_* (0: not given, external or static by binding) */
    uint8_t
        coff_weak; /* weak external characteristics: 3 .weak (search alias), 4 .weak_anti_dep */
    bool no_dead_strip; /* Mach-O .no_dead_strip: the linker keeps it */
};

inline constexpr int /* ElfSym.flags */
    EsymDefined = 1,
    EsymAbs = 2, EsymTemp = 4, EsymUsed = 8, EsymSection = 16, EsymBindset = 32,
    EsymSizeExpr = 64,
    EsymNosymtab = 128; /* never written (e.g. .set temporaries) */

struct ElfVal {
    uint32_t add, sub;
    int64_t c;
}; /* add - sub + c */

struct ElfFix {
    uint32_t frag, next;
    uint32_t type;
    uint32_t pad;
    uint64_t off; /* frag-relative */
    uint8_t *p;   /* where the field lives */
    obj::ElfVal v;
};

struct CoffState;
struct ElfObj {
    common::Region arena{}; /* chunks, names, hash tables */
    common::Region secs{}, frags{}, syms{}, fixes{}, regs{};
    uint32_t nsec{}, nfrag{}, nsym{}, nfix{}, nreg{};
    common::BasicHashIndex<common::IndexSlot, common::RegionAllocator>
        symbols_by_name;
    /* the newest section of each name and group; ElfSec::older has the rest */
    common::BasicHashIndex<common::IndexSlot, common::RegionAllocator>
        sections_by_name;
    void *fin{}; /* elf_finish() results for elf_emit() */
    struct ElfExpr *expr{},
        **expr_tail{}; /* symbols defined as x op y, valued after layout */
    uint32_t *addrsig{};
    uint32_t naddrsig{}; /* .addrsig_sym list */
    int has_addrsig{};   /* .addrsig: write .llvm_addrsig */
    bool
        macho_subsections{}; /* .subsections_via_symbols: MH_SUBSECTIONS_VIA_SYMBOLS */
    std::array<char, 256> err{};
    int has_err{};
    uint16_t
        machine{}; /* EM_AARCH64 (183, the default) or EM_X86_64 (62): elf_set_machine */
    uint8_t
        format{}; /* OBJ_ELF (the default), OBJ_COFF or OBJ_MACHO: obj_set_format, kept across elf_reset */
    uint8_t
        coff_msvc{}; /* COFF for x86_64-pc-windows-msvc: set_coff_msvc, kept across elf_reset */
    struct CoffState *
        coff{}; /* COFF: .file names, SEH frames (platform/win), in the arena; 0 after elf_reset */
};

obj::ElfObj *elf_new();
void elf_reset(obj::ElfObj *o);
inline constexpr int EmX8664 = 62, EmAarch64 = 183;
inline void elf_set_machine(obj::ElfObj *o, int m)
{
    o->machine = static_cast<uint16_t>(m);
} /* kept across elf_reset */
/* The file format the object is written in.  OBJ_COFF (Windows, x64 and arm64): elf_finish,
 * elf_emit and elf_write_file write a COFF object (platform/win/coff.cpp) and the model's sections and
 * symbols carry COFF meanings, see "COFF" below. */
inline constexpr int ObjElf = 0, ObjCoff = 1, ObjMachO = 2;
inline void set_format(obj::ElfObj *o, int f)
{
    o->format = static_cast<uint8_t>(f);
} /* kept across elf_reset */
/* COFF objects for link.exe: a COMDAT function's unwind sections are associative with it (MC for MSVC),
 * where MinGW's are COMDATs of their own that lld pairs by name */
inline void set_coff_msvc(obj::ElfObj *o, int msvc)
{
    o->coff_msvc = static_cast<uint8_t>(msvc);
} /* kept across elf_reset */
} // namespace obj
#include "common/fail.h" /* vjob_fail: input-driven overflow (an arena or region full) ends the job */
namespace obj
{
VFORMAT(2, 3) void elf_error(obj::ElfObj *o, const char *fmt, ...);

/* Sections.  elf_section() returns the existing section for (name, group)
 * or creates it; returns its id (== its subsection-0 frag). */
uint32_t elf_section(obj::ElfObj *o, const char *name, uint32_t len,
                     uint32_t type, uint64_t flags, uint32_t entsize,
                     uint32_t group_sym);
/* ... with SHF_LINK_ORDER and linked to section linksec, or of ",unique,N" (unique is N + 1): one per
 * (name, group, linksym, unique), as MC */
uint32_t elf_section_lo(obj::ElfObj *o, const char *name, uint32_t len,
                        uint32_t type, uint64_t flags, uint32_t entsize,
                        uint32_t group, uint32_t linksec, uint32_t linksym,
                        uint32_t unique = 0);
uint32_t elf_find_section(obj::ElfObj *o, const char *name, uint32_t len,
                          uint32_t group_sym);
/* a new section even when one of the name exists */
uint32_t elf_section_create(obj::ElfObj *o, const char *name, uint32_t len,
                            uint32_t type, uint64_t flags, uint32_t entsize,
                            uint32_t group_sym);
uint32_t elf_subsection(obj::ElfObj *o, uint32_t sec,
                        int32_t sub); /* frag id */
/* a new frag right after `frag` in its section and subsection: what follows
 * goes there, so bytes can still be appended to `frag` (variable padding) */
uint32_t elf_split(obj::ElfObj *o, uint32_t frag);
inline obj::ElfSec *elf_sec(obj::ElfObj *o, uint32_t s)
{
    return common::object_at<obj::ElfSec>(o->secs.base) + s;
}
inline obj::ElfFrag *elf_frag(obj::ElfObj *o, uint32_t f)
{
    return common::object_at<obj::ElfFrag>(o->frags.base) + f;
}
inline obj::ElfSym *elf_symp(obj::ElfObj *o, uint32_t s)
{
    return common::object_at<obj::ElfSym>(o->syms.base) + s;
}

/* the object writers (ELF, Mach-O, COFF): section s's laid-out bytes (its frags at their bases) to d */
inline void elf_section_bytes_copy(obj::ElfObj *o, uint32_t s, uint8_t *d)
{
    for (uint32_t f = s; f; f = obj::elf_frag(o, f)->next) {
        obj::ElfFrag *fr = obj::elf_frag(o, f);
        uint8_t *q = d + fr->base;

        for (obj::ElfChunk *ch = fr->head; ch; ch = ch->next) {
            memcpy(q, obj::elf_chunk_data(ch), ch->used);
            q += ch->used;
        }
    }
}

/* ... and every fixup in layout order (section, frag, fixup): `for` heads, the body follows;
   I names the fixup's index in FX, the fixup array (ElfFix *)o->fixes.base */
// NOLINTNEXTLINE(cppcoreguidelines-macro-usage): the heads of three loops
#define ELF_EACH_FIXUP_IN_LAYOUT(o, fx, i)                                     \
    for (uint32_t elf_s_ = 1; elf_s_ < (o)->nsec; elf_s_++)                    \
        for (uint32_t elf_f_ = elf_s_; elf_f_;                                 \
             elf_f_ = obj::elf_frag(o, elf_f_)->next)                          \
            for (uint32_t i = obj::elf_frag(o, elf_f_)->fix_head; i;           \
                 i = (fx)[i].next)

/* Emission.  elf_grow() returns room for n contiguous bytes at the end of
 * the frag (frag offset elf_frag(o,f)->size before the call). */
uint8_t *elf_grow_slow(obj::ElfObj *o, uint32_t frag, size_t n);
inline uint8_t *elf_grow(obj::ElfObj *o, uint32_t frag, size_t n)
{
    obj::ElfFrag *f = obj::elf_frag(o, frag);
    obj::ElfChunk *c = f->tail;
    if (c && c->cap - c->used >= n) {
        uint8_t *p = obj::elf_chunk_data(c) + c->used;
        c->used += static_cast<uint32_t>(n);
        f->size += n;
        return p;
    }
    return obj::elf_grow_slow(o, frag, n);
}
void elf_code_slow(obj::ElfObj *o, uint32_t frag);
void elf_x86_nops(uint8_t *p, uint64_t n); /* MC's x86-64 nop padding */
void elf_data_slow(obj::ElfObj *o, uint32_t frag);
inline void elf_code(obj::ElfObj *o, uint32_t frag)
{
    if (obj::elf_sec(o, obj::elf_frag(o, frag)->sec)->map != 1)
        obj::elf_code_slow(o, frag);
}
inline void elf_data(obj::ElfObj *o, uint32_t frag)
{
    if (obj::elf_sec(o, obj::elf_frag(o, frag)->sec)->map != 2)
        obj::elf_data_slow(o, frag);
}
inline void elf_insn(obj::ElfObj *o, uint32_t frag, uint32_t w)
{
    obj::elf_code(o, frag);
    uint8_t *p = obj::elf_grow(o, frag, 4);
    p[0] = static_cast<uint8_t>(w);
    p[1] = static_cast<uint8_t>(w >> 8);
    p[2] = static_cast<uint8_t>(w >> 16);
    p[3] = static_cast<uint8_t>(w >> 24);
}
void elf_bytes(obj::ElfObj *o, uint32_t frag, const void *p, size_t n);
void elf_fill(obj::ElfObj *o, uint32_t frag, uint64_t n,
              uint8_t v); /* .space/.zero; NOBITS ok */
/* Align the frag to 1<<p2.  code != 0 pads with nops (MC's writeNopData),
 * else with byte 'fill'.  max = 0 or the .p2align max-skip. */
void elf_align(obj::ElfObj *o, uint32_t frag, unsigned p2, int code,
               uint8_t fill, uint64_t max);

/* Symbols.  elf_sym() finds or creates (creation = symbol-table order). */
uint32_t elf_sym(obj::ElfObj *o, const char *name, uint32_t len);
uint32_t elf_sym_lookup(obj::ElfObj *o, const char *name,
                        uint32_t len); /* 0 = none */
uint32_t elf_sym_anon(obj::ElfObj *o, const char *name,
                      uint32_t len); /* never merged by name */
void elf_define(obj::ElfObj *o, uint32_t sym, uint32_t frag, uint64_t off);
void elf_define_abs(obj::ElfObj *o, uint32_t sym, uint64_t value);
inline void elf_bind(obj::ElfObj *o, uint32_t s, int bind)
{
    obj::ElfSym *y = obj::elf_symp(o, s);
    y->bind = static_cast<uint8_t>(bind);
    y->flags |= obj::EsymBindset;
}
inline void elf_type(obj::ElfObj *o, uint32_t s, int type)
{
    obj::elf_symp(o, s)->type = static_cast<uint8_t>(type);
}
/* in st_other, beside the visibility: STO_AARCH64_VARIANT_PCS */
inline constexpr uint8_t StoAarch64VariantPcs = 0x80;
inline void elf_vis(obj::ElfObj *o, uint32_t s, int vis)
{
    obj::ElfSym *y = obj::elf_symp(o, s);
    y->vis = static_cast<uint8_t>((y->vis & StoAarch64VariantPcs) | vis);
}
void elf_size_expr(obj::ElfObj *o, uint32_t sym,
                   obj::ElfVal v); /* .size sym, expr */
/* sym = x op y (op: as.c's operator codes), x and y absolute once the layout is known */
void elf_expr_sym(obj::ElfObj *o, uint32_t sym, int op, obj::ElfVal x,
                  obj::ElfVal y);
int elf_expr_get(obj::ElfObj *o, uint32_t sym, int *op, obj::ElfVal *x,
                 obj::ElfVal *y);
int elf_expr_op(int op, int64_t p, int64_t q, int64_t *r);
/* Registration fixes symbol-table order (MC registers a symbol when it is
 * defined, given an attribute, or used in an emitted value/instruction).
 * elf_define(), elf_fixup() and the mapping symbols register on their own. */
void elf_reg_slow(obj::ElfObj *o, uint32_t sym);
inline void elf_reg(obj::ElfObj *o, uint32_t s)
{
    if (s && !obj::elf_symp(o, s)->reg)
        obj::elf_reg_slow(o, s);
}

/* Fixups: store v at (frag, off) - p points at the field (the bytes from
 * elf_grow).  Data fixups (ABS*, PREL*) store the value little-endian into
 * the field; instruction fixups patch bits.  sub != 0 is a difference. */
void elf_fixup_value(obj::ElfObj *o, uint32_t frag, uint64_t off, uint8_t *p,
                     uint32_t type, const obj::ElfVal *v);
void elf_fixup(obj::ElfObj *o, uint32_t frag, uint64_t off, uint8_t *p,
               uint32_t type, obj::ElfVal v);

/* Lay out, resolve fixups and serialise.  elf_finish() returns the object
 * size (0 on error); elf_emit() writes it to out (>= that size). */
size_t elf_finish(obj::ElfObj *o);
void elf_emit(obj::ElfObj *o, uint8_t *b);
int elf_write_file(obj::ElfObj *o,
                   const char *path); /* finish + emit + write */

/* elf_finish's first steps (frag bases, section sizes, .size expressions)
 * and its field patcher: for other object formats (macho.c). */
void elf_layout(obj::ElfObj *o);
void elf_patch(obj::ElfObj *o, obj::ElfFix *x, int64_t v);

/* Mach-O (arm64, MH_OBJECT) from the same model (macho.c): ELF section
 * names map to Mach-O sections, R_AARCH64_* fixups to ARM64_RELOC_*.  The
 * names are written as they are (the code generator adds the '_'). */
size_t macho_finish(obj::ElfObj *o);
void macho_emit(obj::ElfObj *o, uint8_t *b);

/*
 * COFF (o->format == OBJ_COFF; platform/win/coff.cpp and unwind.c), byte-compatible with LLVM MC's
 * WinCOFFObjectWriter and Win64EH for x86_64-w64-mingw32.
 *
 *   sections  ElfSec.flags holds the IMAGE_SCN_* characteristics without the alignment bits (those
 *             come from ElfSec.align), type is SHT_NOBITS for uninitialized data, group is the COMDAT
 *             symbol (0 none) and comdat the IMAGE_COMDAT_SELECT_* selection (0 none).  coff_section
 *             finds or creates one.  The model's section symbols (a section's name used as a
 *             symbol) stand for the writer's own, written with the section-definition records.
 *   symbols   bind STB_GLOBAL/STB_WEAK is "external"; coff_class/coff_type are .scl/.type
 *             (coff_type 32 is a function: pc-relative references to it always keep a relocation, as
 *             MC); coff_weak makes a weak external (with a ".weak.NAME.default" definition when it is
 *             defined here); common symbols are written with their size; .L names are temporaries
 *             (relocations use the section symbol) unless .scl 3 put them in the table.
 *   fixups    the R_X86_64_* types are mapped: PC32/PLT32/GOTPCREL* -> REL32 (the addend in place, +4),
 *             32/32S -> ADDR32, 64 -> ADDR64, and the COFF-only R_VCC_COFF_* kinds of arch/x64/reloc.h
 *             (IMGREL32 -> ADDR32NB, SECREL32 -> SECREL, SECTION -> SECTION, SYMIDX: the symbol's table
 *             index, no relocation).
 */
size_t coff_finish(obj::ElfObj *o);
void coff_emit(obj::ElfObj *o, uint8_t *b);
inline constexpr uint32_t /* IMAGE_SCN_* characteristics used by callers */
    CoffScnCode = 0x20,
    CoffScnInitData = 0x40, CoffScnUninitData = 0x80, CoffScnLnkInfo = 0x200,
    CoffScnLnkRemove = 0x800, CoffScnLnkComdat = 0x1000,
    CoffScnDiscardable = 0x2000000, CoffScnShared = 0x10000000,
    CoffScnExecute = 0x20000000, CoffScnRead = 0x40000000,
    CoffScnWrite = 0x80000000u;
inline constexpr int CoffSelectNoduplicates = 1, CoffSelectAny = 2,
                     CoffSelectSameSize = 3, CoffSelectExactMatch = 4,
                     CoffSelectAssociative = 5, CoffSelectLargest = 6,
                     CoffSelectNewest = 7;
inline constexpr int CoffClassExternal = 2, CoffClassStatic = 3,
                     CoffTypeFunction = 0x20;
/* the section (name, COMDAT symbol); created with characteristics and selection when new */
uint32_t coff_section(obj::ElfObj *o, const char *name, uint32_t len,
                      uint32_t characteristics, uint32_t comdat_sym,
                      int selection);
/* the same with ",unique,N" (MC's UniqueID: a section of its own per (name, COMDAT symbol, N)) */
uint32_t coff_section_unique(obj::ElfObj *o, const char *name, uint32_t len,
                             uint32_t characteristics, uint32_t comdat_sym,
                             int selection, uint32_t unique_id);
/* sec is placed after the sections coff_finish creates (.pdata, .llvm_addrsig), in the order of
 * the calls: MC's .debug_line and .debug_line_str, which its streamer creates at the end when the
 * source did not; at most 8 per object */
void coff_section_late(obj::ElfObj *o, uint32_t sec);
/* .file "name": a .file symbol with the name in its auxiliary records (each call adds one) */
void coff_file_name(obj::ElfObj *o, const char *name, uint32_t len);
/* .comm with an alignment: MinGW's " -aligncomm:"NAME",LOG2" in .drectve (MC) */
void coff_align_common(obj::ElfObj *o, uint32_t sym, unsigned log2_align);
/* a pc-relative reference to sym from its own section resolves in place (ELF: a local symbol;
 * COFF: anything but a function, MC) */
int pcrel_resolves_locally(obj::ElfObj *o, const obj::ElfSym *y);

/*
 * Windows x64 unwind information (platform/win/unwind.cpp, as MC's Win64EH, UNWIND_INFO version 1): the
 * .seh_* directives as calls.  Each call that stands for a position takes `label`, a temporary symbol
 * the caller has defined there (in the function's section); the unwind codes are label - start
 * differences, resolved at layout.  coff_seh_end writes the function's UNWIND_INFO to .xdata (or the
 * .xdata of its section: ".xdata$NAME" COMDAT for a ".text$NAME" COMDAT section, a .xdata of its own for
 * any other section but .text); coff_finish writes .pdata.  The functions return 0 or a message (MC's
 * wording) and change nothing on error.
 */
/* Microsoft, "x64 exception handling": the names are the page's (UNWIND_OP_CODES, the UNW_FLAG_
   values), https://learn.microsoft.com/en-us/cpp/build/exception-handling-x64 */
inline constexpr uint8_t UWOP_PUSH_NONVOL = 0;
inline constexpr uint8_t UWOP_ALLOC_LARGE = 1;
inline constexpr uint8_t UWOP_ALLOC_SMALL = 2;
inline constexpr uint8_t UWOP_SET_FPREG = 3;
inline constexpr uint8_t UWOP_SAVE_NONVOL = 4;
inline constexpr uint8_t UWOP_SAVE_NONVOL_FAR = 5;
inline constexpr uint8_t UWOP_SAVE_XMM128 = 8;
inline constexpr uint8_t UWOP_SAVE_XMM128_FAR = 9;
inline constexpr uint8_t UWOP_PUSH_MACHFRAME = 10;
/* (the spec's UNW_FLAG_EHANDLER and UHANDLER, which <winnt.h> defines as macros) */
inline constexpr uint8_t UNW_FLAG_EHANDLER_VALUE = 0x01;
inline constexpr uint8_t UNW_FLAG_UHANDLER_VALUE = 0x02;
const char *coff_seh_proc(obj::ElfObj *o, uint32_t function_sym,
                          uint32_t label);
/* .seh_pushreg reg; .seh_stackalloc size; .seh_setframe reg, off; .seh_savereg reg, off;
 * .seh_savexmm reg, off; .seh_pushframe [@code] (reg = 1 for @code): pick the opcode from these */
const char *coff_seh_push_reg(obj::ElfObj *o, uint32_t label, unsigned reg);
const char *coff_seh_alloc(obj::ElfObj *o, uint32_t label, uint64_t size);
const char *coff_seh_set_frame(obj::ElfObj *o, uint32_t label, unsigned reg,
                               uint64_t offset);
const char *coff_seh_save_reg(obj::ElfObj *o, uint32_t label, unsigned reg,
                              uint64_t offset);
const char *coff_seh_save_xmm(obj::ElfObj *o, uint32_t label, unsigned reg,
                              uint64_t offset);
const char *coff_seh_push_frame(obj::ElfObj *o, uint32_t label, int code);
/* arm64 (platform/win/unwind-arm64.cpp): the unwind code, 1 to 4 bytes, of the
   instruction before it, in the prologue or an open epilogue */
const char *coff_seh_arm64_code(obj::ElfObj *o, const uint8_t *bytes,
                                uint32_t length);
const char *coff_seh_end_prologue(obj::ElfObj *o, uint32_t label);
const char *
coff_seh_epilogue(obj::ElfObj *o, int start,
                  uint32_t label); /* .seh_startepilogue / .seh_endepilogue */
const char *coff_seh_check(obj::ElfObj *o); /* 0 inside an open frame */
const char *coff_seh_handler(obj::ElfObj *o, uint32_t handler_sym, int unwind,
                             int except);
/* .seh_handlerdata: the UNWIND_INFO now; *section is the .xdata section the handler's data follows in */
const char *coff_seh_handler_data(obj::ElfObj *o, uint32_t *section);
/* .seh_endproc: *section is the function's section (MC switches back to it) */
const char *coff_seh_end(obj::ElfObj *o, uint32_t label, uint32_t *section);
int coff_seh_open(obj::ElfObj *o); /* a frame without .seh_endproc */

} // namespace obj
#endif
