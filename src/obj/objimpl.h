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

#include "common/bytes.h"
#include "port/memory.h"
#include "obj/obj.h"
#include "common/hash.h"
#include "common/vector.h"

/* functions one file defines and another calls (external: each file compiles alone) */
#ifndef VPRIV
#define VPRIV
#endif

namespace obj
{

template <typename T> using Vector = common::vector<T, common::RegionAllocator>;

static inline void *reserve(size_t n)
{
    return port::vreserve(n, "vcc: elf: mmap");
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
/* the object file writer's relocation output (platform/linux/elf.cpp) */
struct Out;

/* arch/<cpu>/obj/fixup.c: a fixup resolved in place or turned into a relocation */
VPRIV void elf_resolve(obj::ElfObj *o, Out *w, obj::ElfFix *x);
/* arch/x64/obj/fixup.cpp */
VPRIV void x64_resolve(obj::ElfObj *o, Out *w, obj::ElfFix *x);
VPRIV void x64_patch(obj::ElfObj *o, obj::ElfFix *x, int64_t v);
VPRIV int x64_keepsym(uint32_t t, int *tls);
/* platform/linux/elf.cpp: a relocation record for fixup x */
VPRIV void elf_reloc(obj::ElfObj *o, Out *w, obj::ElfFix *x, uint64_t p,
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
/* one function: its RUNTIME_FUNCTION (begin_address, end_address, unwind_data) and UNWIND_INFO */
struct CoffSehFrame {
    uint32_t function;                               /* the .seh_proc symbol */
    uint32_t begin_address, end_address, prolog_end; /* labels */
    uint32_t section; /* the function's section */
    uint32_t exception_handler,
        unwind_data; /* .seh_handler's symbol; the UNWIND_INFO's label once written */
    uint32_t first,
        count_of_ops; /* its codes: operations, not UNWIND_INFO's 16-bit slots */
    int32_t frame_code; /* the SET_FPREG code (index in the frame), -1 none */
    uint8_t handles_unwind, handles_except, in_epilogue;
    uint32_t first_epilogue; /* arm64 */
};
/* arm64: the unwind code of one instruction, and an epilogue: its codes, in
   the order of its instructions (unwind-arm64.cpp) */
struct CoffSehArm64Code {
    uint8_t bytes[4];
    uint8_t length;
};
struct CoffSehArm64Epilogue {
    uint32_t label, first, count;
};
struct CoffFileName {
    const char *name;
    uint32_t length;
};
struct CoffState {
    obj::Vector<obj::CoffFileName> files;
    obj::Vector<obj::CoffSehFrame> frames;
    obj::Vector<obj::CoffSehCode> codes;
    obj::Vector<obj::CoffSehArm64Code> arm64_codes;
    obj::Vector<obj::CoffSehArm64Epilogue> arm64_epilogues;
    int32_t current; /* the open frame, -1 none */
    uint32_t late_sections[8],
        late_count; /* written after the sections coff_finish creates (coff_section_late) */
    char message[320]; /* a message with a name in it (coff_seh_*) */
};
/* platform/win/unwind-arm64.cpp: f's .xdata record into frag, the function
   ending at the label `end`; null or a message */
VPRIV const char *coff_arm64_unwind_info_write(obj::ElfObj *o,
                                               obj::CoffSehFrame *f,
                                               uint32_t frag, uint32_t end);
/* arch/a64/obj/fixup.cpp: a relocation relative to its place */
VPRIV int a64_pcrel(uint32_t t);
/* platform/win/coff.cpp */
VPRIV obj::CoffState *coff_state(obj::ElfObj *o);
VPRIV uint32_t coff_fragment_latest(obj::ElfObj *o, uint32_t sec);
VPRIV uint32_t coff_label_here(obj::ElfObj *o, uint32_t frag);
/* platform/win/unwind.cpp: .pdata for every frame (coff_finish, before the layout) */
VPRIV void coff_pdata_write(obj::ElfObj *o);

} // namespace obj
#endif
