/* objimpl.h: what the object writer's files share: obj/obj.cpp, arch/<cpu>/obj/fixup.c,
 * platform/linux/elf.cpp and platform/win/{coff,unwind}.c (one module, obj_SRC; the Mach-O writer
 * includes only obj/obj.h).
 *
 * The region helpers (reserve, rpush) fail the job through vjob_fail when a region is full, so
 * writers need not check.  Out is the ELF writer's private output state (a pointer here only):
 * elf_finish creates it, runs the per-CPU elf_resolve (a64) or x64_resolve for every fixup in layout
 * order, and the per-CPU code calls back elf_reloc to record a relocation.  Nothing here is
 * thread-safe: an ElfObj and its Out belong to one thread. */
#ifndef VCC_OBJIMPL_H
#define VCC_OBJIMPL_H

#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "port/memory.h"
#include "obj/obj.h"
#include "common/hash.h"

/* functions one file defines and another calls (external: each file compiles alone) */
#ifndef VPRIV
#define VPRIV
#endif

namespace obj
{

static inline void *reserve(size_t n)
{
    return port::vreserve(n, "vcc: elf: mmap");
}
static inline void *rpush(common::Region *r, size_t n, size_t al)
{
    size_t u = (r->used + al - 1) & ~(al - 1);
    if (u + n > r->cap || u + n < u)
        common::job_fail(
            "object too large (an output section or table is full)");
    return common::region_take(r, u, n);
}

static inline uint64_t symoff(obj::ElfObj *o, obj::ElfSym *y)
{
    return obj::elf_frag(o, y->frag)->base + y->value;
}
static inline uint32_t symsec(obj::ElfObj *o, obj::ElfSym *y)
{
    return obj::elf_frag(o, y->frag)->sec;
}
static inline int insec(obj::ElfSym *y)
{
    return (y->flags & (obj::EsymDefined | obj::EsymAbs)) == obj::EsymDefined;
}
static inline void put(uint8_t *p, uint64_t v, int n)
{
    for (int i = 0; i < n; i++)
        p[i] = static_cast<uint8_t>(v >> 8 * i);
}

/* the object file writer's relocation output (platform/linux/elf.cpp) */
struct Out;

/* arch/<cpu>/obj/fixup.c: a fixup resolved in place or turned into a relocation */
VPRIV void elf_resolve(obj::ElfObj *o, Out *w, obj::ElfFix *x);
/* arch/x64/obj/fixup.cpp */
VPRIV void x64_resolve(obj::ElfObj *o, Out *w, obj::ElfFix *x);
VPRIV void x64_patch(obj::ElfObj *o, obj::ElfFix *x, int64_t v);
VPRIV int x64_keepsym(uint32_t t, int *tls);
/* platform/linux/elf.cpp: a relocation record for fixup x */
VPRIV void elf_reloc(obj::ElfObj *o, Out *w, obj::ElfFix *x, uint64_t P,
                     uint32_t type, obj::ElfSym *a, uint32_t aid, int64_t add);
VPRIV int x64_pcrel(uint32_t t);

/* COFF (platform/win): what an object keeps besides the model, created on first use in the arena
 * (so elf_reset drops it): the .file names, the .drectve section, and the SEH frames with their unwind
 * codes in order (a frame's codes are contiguous: frames do not nest). */
/* one UNWIND_CODE, before it is encoded: UnwindOp (a UWOP_), the register for OpInfo, the label
   that gives CodeOffset, the allocation size or save offset */
struct CoffSehCode {
    uint8_t unwind_op, reg;
    uint32_t label;
    uint64_t offset;
};
/* one function: its RUNTIME_FUNCTION (begin_address, end_address, UnwindData) and UNWIND_INFO */
struct CoffSehFrame {
    uint32_t function;                               /* the .seh_proc symbol */
    uint32_t begin_address, end_address, prolog_end; /* labels */
    uint32_t section; /* the function's section */
    uint32_t exception_handler,
        unwind_data; /* .seh_handler's symbol; the UNWIND_INFO's label once written */
    uint32_t first,
        count_of_ops; /* its codes /* operations, not the 16-bit slots UNWIND_INFO's CountOfCodes counts */
    int32_t frame_code; /* the SET_FPREG code (index in the frame), -1 none */
    uint8_t handles_unwind, handles_except, in_epilogue;
};
struct CoffState {
    struct {
        const char *name;
        uint32_t length;
    } *files;
    uint32_t file_count, file_capacity;
    obj::CoffSehFrame *frames;
    uint32_t frame_count, frame_capacity;
    obj::CoffSehCode *codes;
    uint32_t code_count, code_capacity;
    int32_t current; /* the open frame, -1 none */
    uint32_t late_sections[8],
        late_count; /* written after the sections coff_finish creates (coff_section_late) */
    char message[320]; /* a message with a name in it (coff_seh_*) */
};
/* platform/win/coff.cpp */
VPRIV obj::CoffState *coff_state(obj::ElfObj *o);
VPRIV void *coff_grow(obj::ElfObj *o, void *old, uint32_t count,
                      uint32_t *capacity, size_t size);
VPRIV uint32_t coff_fragment_latest(obj::ElfObj *o, uint32_t sec);
VPRIV uint32_t coff_label_here(obj::ElfObj *o, uint32_t frag);
/* platform/win/unwind.cpp: .pdata for every frame (coff_finish, before the layout) */
VPRIV void coff_pdata_write(obj::ElfObj *o);

} // namespace obj
#endif
