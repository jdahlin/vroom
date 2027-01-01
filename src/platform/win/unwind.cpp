/*
 * unwind.c: Windows x64 unwind information (.xdata, .pdata) from the .seh_* directives, byte for byte
 * as LLVM MC's Win64EH writes it for x86_64-w64-mingw32 (UNWIND_INFO version 1).
 *
 * The caller (the assembler for .seh_*, or a code generator directly) defines a temporary label where a
 * directive stands and passes it; a frame keeps its labels and unwind codes (CoffState in obj/internal.cppm).
 * At .seh_endproc (or .seh_handlerdata) the frame's UNWIND_INFO goes to the end of its .xdata section:
 *
 *   align 4 | Version 1 + Flags << 3 | SizeOfProlog | CountOfCodes | FrameRegister + FrameOffset |
 *   UnwindCode[], last first, each (CodeOffset, UnwindOp | OpInfo << 4, 0-2 more 16-bit slots) |
 *   a 16-bit pad to an even count | ExceptionHandler's RVA, or 4 zero bytes when there are no codes
 *
 * where every offset is a 1-byte label difference the layout resolves.  coff_finish calls
 * coff_pdata_write, which writes a RUNTIME_FUNCTION (BeginAddress, EndAddress, UnwindData: three ADDR32NB) per
 * frame to .pdata, in frame order.  The sections follow the function's: .xdata/.pdata for .text,
 * ".xdata$NAME"/".pdata$NAME" (COMDAT, select any, as MinGW has no associative COMDAT) for a COMDAT
 * ".text$NAME", and a .xdata/.pdata of their own for any other section.  Errors are MC's messages,
 * returned to the caller with nothing changed; epilogue directives are checked and otherwise ignored
 * (version 1 has no epilogue codes).  Chained unwind information and version 2 are not written.
 *
 * The structures and their fields: Microsoft, "x64 exception handling",
 *   https://learn.microsoft.com/en-us/cpp/build/exception-handling-x64
 */
module;

#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "common/literal.h"

module obj;

import :internal;

extern "C++" {

static constexpr const char *SEH_NO_FRAME =
    ".seh_ directive must appear within an active frame";

namespace obj
{

static obj::CoffSehFrame *coff_seh_frame(obj::ElfObj *o)
{
    obj::CoffState *c = o->coff;
    if (c && c->current >= 0) {
        return &c->frames[c->current];
    }
    return nullptr;
}

static uint32_t coff_seh_section_of(obj::ElfObj *o, uint32_t label)
{
    return obj::elf_frag(o, obj::elf_symp(o, label)->frag)->sec;
}

const char *coff_seh_check(obj::ElfObj *o)
{
    return coff_seh_frame(o) ? nullptr : SEH_NO_FRAME;
}
int coff_seh_open(obj::ElfObj *o)
{
    return coff_seh_frame(o) != nullptr;
}

/* Microsoft x64 exception handling, "struct RUNTIME_FUNCTION": .seh_proc starts a
   function's entry */
const char *coff_seh_proc(obj::ElfObj *o, uint32_t function_sym, uint32_t label)
{
    obj::CoffState *c = obj::coff_state(o);
    if (c->current >= 0)
        return "Starting a function before ending the previous one!";
    obj::CoffSehFrame *f = &c->frames.emplace_back();
    f->function = function_sym;
    f->begin_address = label;
    f->section = coff_seh_section_of(o, label);
    f->first = c->codes.size();
    if (o->machine == obj::EmAarch64)
        f->first = c->arm64_codes.size();
    f->first_epilogue = c->arm64_epilogues.size();
    f->frame_code = -1;
    c->current = static_cast<int32_t>(c->frames.size() - 1);
    return nullptr;
}

/* "struct UNWIND_CODE": one prolog operation */
static void coff_unwind_code_add(obj::ElfObj *o, obj::CoffSehFrame *f, int op,
                                 uint32_t label, unsigned reg, uint64_t offset)
{
    obj::CoffState *c = o->coff;
    c->codes.push_back({.unwind_op = static_cast<uint8_t>(op),
                        .reg = static_cast<uint8_t>(reg),
                        .label = label,
                        .offset = offset});
    f->count_of_ops++;
}

/* UWOP_PUSH_NONVOL: push a nonvolatile integer register; OpInfo is the register */
const char *coff_seh_push_reg(obj::ElfObj *o, uint32_t label, unsigned reg)
{
    obj::CoffSehFrame *f = coff_seh_frame(o);
    if (!f)
        return SEH_NO_FRAME;
    coff_unwind_code_add(o, f, obj::UWOP_PUSH_NONVOL, label, reg, 0);
    return nullptr;
}

/* UWOP_ALLOC_SMALL (8 to 128 bytes) or UWOP_ALLOC_LARGE */
const char *coff_seh_alloc(obj::ElfObj *o, uint32_t label, uint64_t size)
{
    obj::CoffSehFrame *f = coff_seh_frame(o);
    if (!f)
        return SEH_NO_FRAME;
    if (!size)
        return "stack allocation size must be non-zero";
    if (size & 7)
        return "stack allocation size is not a multiple of 8";
    int selected = 0;
    if (size > 128) {
        selected = obj::UWOP_ALLOC_LARGE;
    } else {
        selected = obj::UWOP_ALLOC_SMALL;
    }
    coff_unwind_code_add(o, f, selected, label, 0, size);
    return nullptr;
}

/* UWOP_SET_FPREG: FrameRegister = RSP + 16 * FrameOffset (FrameOffset at most 15) */
const char *coff_seh_set_frame(obj::ElfObj *o, uint32_t label, unsigned reg,
                               uint64_t offset)
{
    obj::CoffSehFrame *f = coff_seh_frame(o);
    if (!f)
        return SEH_NO_FRAME;
    if (f->frame_code >= 0)
        return "frame register and offset can be set at most once";
    if (offset & 15)
        return "offset is not a multiple of 16";
    if (offset > 240)
        return "frame offset must be less than or equal to 240";
    f->frame_code = static_cast<int32_t>(f->count_of_ops);
    coff_unwind_code_add(o, f, obj::UWOP_SET_FPREG, label, reg, offset);
    return nullptr;
}

/* UWOP_SAVE_NONVOL, or UWOP_SAVE_NONVOL_FAR past 512K - 8 */
const char *coff_seh_save_reg(obj::ElfObj *o, uint32_t label, unsigned reg,
                              uint64_t offset)
{
    obj::CoffSehFrame *f = coff_seh_frame(o);
    if (!f)
        return SEH_NO_FRAME;
    if (offset & 7)
        return "register save offset is not 8 byte aligned";
    int selected = 0;
    if (offset > 512 * 1024 - 8) {
        selected = obj::UWOP_SAVE_NONVOL_FAR;
    } else {
        selected = obj::UWOP_SAVE_NONVOL;
    }
    coff_unwind_code_add(o, f, selected, label, reg, offset);
    return nullptr;
}

/* UWOP_SAVE_XMM128, or UWOP_SAVE_XMM128_FAR past 1M - 16 */
const char *coff_seh_save_xmm(obj::ElfObj *o, uint32_t label, unsigned reg,
                              uint64_t offset)
{
    obj::CoffSehFrame *f = coff_seh_frame(o);
    if (!f)
        return SEH_NO_FRAME;
    if (offset & 15)
        return "offset is not a multiple of 16";
    int selected = 0;
    if (offset > 1024 * 1024 - 16) {
        selected = obj::UWOP_SAVE_XMM128_FAR;
    } else {
        selected = obj::UWOP_SAVE_XMM128;
    }
    coff_unwind_code_add(o, f, selected, label, reg, offset);
    return nullptr;
}

/* UWOP_PUSH_MACHFRAME: OpInfo 1 when an error code was pushed */
const char *coff_seh_push_frame(obj::ElfObj *o, uint32_t label, int code)
{
    obj::CoffSehFrame *f = coff_seh_frame(o);
    if (!f)
        return SEH_NO_FRAME;
    if (f->count_of_ops)
        return "If present, PushMachFrame must be the first UOP";
    uint64_t offset = 0;
    if (code) {
        offset = 1;
    } else {
        offset = 0;
    }
    coff_unwind_code_add(o, f, obj::UWOP_PUSH_MACHFRAME, label, 0, offset);
    return nullptr;
}

/* "struct UNWIND_INFO": SizeOfProlog ends here */
const char *coff_seh_end_prologue(obj::ElfObj *o, uint32_t label)
{
    obj::CoffSehFrame *f = coff_seh_frame(o);
    if (!f)
        return SEH_NO_FRAME;
    f->prolog_end = label;
    return nullptr;
}

const char *coff_seh_epilogue(obj::ElfObj *o, int start, uint32_t label)
{
    obj::CoffSehFrame *f = coff_seh_frame(o);
    if (!f)
        return SEH_NO_FRAME;
    obj::ElfSym *fn = obj::elf_symp(o, f->function);
    if (start) {
        f->in_epilogue = 1; /* (also after the error, as MC) */
        if (!f->prolog_end) {
            int selected = 0;
            if (fn->len > 200) {
                selected = 200;
            } else {
                selected = static_cast<int>(fn->len);
            }
            snprintf(o->coff->message, sizeof o->coff->message,
                     "starting epilogue (.seh_startepilogue) before prologue "
                     "has ended (.seh_endprologue) in %.*s",
                     selected, fn->name);
            return o->coff->message;
        }
        f->in_epilogue = 1;
        if (o->machine == obj::EmAarch64)
            o->coff->arm64_epilogues.push_back(
                {.label = label,
                 .first = o->coff->arm64_codes.size(),
                 .count = 0});
        return nullptr;
    }
    if (!f->in_epilogue) {
        int selected_2 = 0;
        if (fn->len > 200) {
            selected_2 = 200;
        } else {
            selected_2 = static_cast<int>(fn->len);
        }
        snprintf(o->coff->message, sizeof o->coff->message,
                 "Stray .seh_endepilogue in %.*s", selected_2, fn->name);
        return o->coff->message;
    }
    f->in_epilogue = 0;
    return nullptr;
}

/* UNW_FLAG_EHANDLER_VALUE, UNW_FLAG_UHANDLER_VALUE and the handler's address */
const char *coff_seh_handler(obj::ElfObj *o, uint32_t handler_sym, int unwind,
                             int except)
{
    obj::CoffSehFrame *f = coff_seh_frame(o);
    if (!f)
        return SEH_NO_FRAME;
    if (!unwind && !except)
        return "Don't know what kind of handler this is!";
    f->exception_handler = handler_sym;
    f->handles_unwind |= static_cast<uint8_t>(!!unwind);
    f->handles_except |= static_cast<uint8_t>(!!except);
    return nullptr;
}

/* the .xdata (pdata = 0) or .pdata section for a function in section text */
static uint32_t coff_xdata_pdata_section(obj::ElfObj *o, uint32_t text,
                                         int pdata)
{
    const char *base = nullptr;
    if (pdata) {
        base = ".pdata";
    } else {
        base = ".xdata";
    }
    uint32_t flags = obj::CoffScnInitData | obj::CoffScnRead;
    obj::ElfSec *t = obj::elf_sec(o, text);
    if (text == obj::elf_find_section(o, ".text", 5, 0))
        return obj::coff_section(o, base, 6, flags, 0, 0);
    if (t->flags & obj::CoffScnLnkComdat) {
        const char *dollar =
            static_cast<const char *>(memchr(t->name, '$', t->len));
        uint32_t k = 0;
        if (dollar) {
            k = (t->len - static_cast<uint32_t>(dollar + 1 - t->name));
        } else {
            k = 0;
        }
        char *n = static_cast<char *>(common::region_push(&o->arena, 8 + k, 1));
        memcpy(n, base, 6);
        n[6] = '$';
        if (k)
            memcpy(n + 7, dollar + 1, k);
        if (o->coff_msvc && t->group)
            return obj::coff_section(o, n, 7 + k, flags | obj::CoffScnLnkComdat,
                                     t->group, obj::CoffSelectAssociative);
        return obj::coff_section(o, n, 7 + k, flags | obj::CoffScnLnkComdat, 0,
                                 obj::CoffSelectAny);
    }
    return obj::elf_section_lo(o, base, 6, obj::ShtProgbits, flags, 0, 0, text,
                               0); /* one per section, as MC's unique ID */
}

static void coff_seh_byte(obj::ElfObj *o, uint32_t frag, unsigned v)
{
    *obj::elf_grow(o, frag, 1) = static_cast<uint8_t>(v);
}
static void coff_seh_u16(obj::ElfObj *o, uint32_t frag, unsigned v)
{
    common::bytes_store(obj::elf_grow(o, frag, 2), v, 2);
}

/* label - begin in one byte, resolved at layout */
static void coff_code_offset_append(obj::ElfObj *o, uint32_t frag,
                                    uint32_t label, uint32_t begin)
{
    uint64_t at = obj::elf_frag(o, frag)->size;
    uint8_t *p = obj::elf_grow(o, frag, 1);
    *p = 0;
    obj::elf_fixup(o, frag, at, p, RX86648,
                   VCC_LITERAL(obj::ElfVal, label, begin, 0));
}

static void coff_seh_rva(obj::ElfObj *o, uint32_t frag, uint32_t sym)
{
    uint64_t at = obj::elf_frag(o, frag)->size;
    uint8_t *p = obj::elf_grow(o, frag, 4);
    memset(p, 0, 4);
    obj::elf_fixup(o, frag, at, p, RVccCoffImgrel32,
                   VCC_LITERAL(obj::ElfVal, sym, 0, 0));
}

/* "Unwind operation code": the number of 16-bit slots each operation takes */
static unsigned coff_unwind_code_slots(const obj::CoffSehCode *k)
{
    switch (k->unwind_op) {
    case obj::UWOP_SAVE_NONVOL:
    case obj::UWOP_SAVE_XMM128:
        return 2;
    case obj::UWOP_SAVE_NONVOL_FAR:
    case obj::UWOP_SAVE_XMM128_FAR:
        return 3;
    case obj::UWOP_ALLOC_LARGE: {
        if (k->offset > 512 * 1024 - 8) {
            return 3;
        }
        return 2;
    }
    default:
        return 1;
    }
}

/* MC's EmitUnwindInfo: once per frame
   "struct UNWIND_INFO", written to .xdata */
static void coff_unwind_info_write(obj::ElfObj *o, obj::CoffSehFrame *f)
{
    if (f->unwind_data)
        return;
    uint32_t frag = obj::coff_fragment_latest(
        o, coff_xdata_pdata_section(o, f->section, 0));
    obj::elf_data(o, frag);
    obj::elf_align(o, frag, 2, 0, 0, 0);
    f->unwind_data = obj::coff_label_here(o, frag);
    if (o->machine == obj::EmAarch64) {
        /* (.seh_handlerdata is before .seh_endproc, after the code) */
        uint32_t end =
            obj::coff_label_here(o, obj::coff_fragment_latest(o, f->section));
        if (const char *bad =
                obj::coff_arm64_unwind_info_write(o, f, frag, end))
            obj::elf_error(o, "%s", bad);
        if (f->handles_unwind || f->handles_except)
            coff_seh_rva(o, frag, f->exception_handler);
        return;
    }
    obj::CoffSehCode *codes = o->coff->codes.data() + f->first;
    constexpr unsigned version = 1;
    unsigned flags = 0, count_of_codes = 0; /* in 16-bit slots */
    if (f->handles_unwind)
        flags |= obj::UNW_FLAG_UHANDLER_VALUE;
    if (f->handles_except)
        flags |= obj::UNW_FLAG_EHANDLER_VALUE;
    for (const auto &code : common::vspan(codes, f->count_of_ops))
        count_of_codes += coff_unwind_code_slots(&code);
    coff_seh_byte(o, frag, version | flags << 3);
    if (f->prolog_end) /* SizeOfProlog */
        coff_code_offset_append(o, frag, f->prolog_end, f->begin_address);
    else
        coff_seh_byte(o, frag, 0);
    coff_seh_byte(o, frag, count_of_codes);
    unsigned int selected = 0; /* FrameRegister, FrameOffset */
    if (f->frame_code >= 0) {
        selected =
            static_cast<unsigned int>((codes[f->frame_code].reg & 15) |
                                      (codes[f->frame_code].offset & 0xf0));
    } else {
        selected = 0;
    }
    coff_seh_byte(o, frag, selected);
    for (uint32_t i = f->count_of_ops; i-- > 0;) { /* UnwindCode[] */
        const obj::CoffSehCode *k = &codes[i];
        unsigned b = k->unwind_op & 15; /* the low nibble; OpInfo above */
        uint64_t off = k->offset;
        switch (k->unwind_op) {
        case obj::UWOP_PUSH_NONVOL:
            coff_code_offset_append(o, frag, k->label, f->begin_address);
            coff_seh_byte(o, frag,
                          b | static_cast<unsigned>((k->reg & 15) << 4));
            break;
        case obj::UWOP_ALLOC_LARGE:
            coff_code_offset_append(o, frag, k->label, f->begin_address);
            if (off > 512 * 1024 - 8) {
                coff_seh_byte(o, frag, b | 0x10);
                coff_seh_u16(o, frag, static_cast<unsigned>(off & 0xfff8));
                coff_seh_u16(o, frag, static_cast<unsigned>(off >> 16));
            } else {
                coff_seh_byte(o, frag, b);
                coff_seh_u16(o, frag, static_cast<unsigned>(off >> 3));
            }
            break;
        case obj::UWOP_ALLOC_SMALL:
            coff_code_offset_append(o, frag, k->label, f->begin_address);
            coff_seh_byte(
                o, frag, b | static_cast<unsigned>(((off - 8) >> 3) & 15) << 4);
            break;
        case obj::UWOP_SET_FPREG:
            coff_code_offset_append(o, frag, k->label, f->begin_address);
            coff_seh_byte(o, frag, b);
            break;
        case obj::UWOP_SAVE_NONVOL:
        case obj::UWOP_SAVE_XMM128:
            coff_code_offset_append(o, frag, k->label, f->begin_address);
            coff_seh_byte(o, frag,
                          b | static_cast<unsigned>((k->reg & 15) << 4));
            coff_seh_u16(
                o, frag,
                static_cast<unsigned>(
                    (off >> 3) >>
                    static_cast<int>(k->unwind_op == obj::UWOP_SAVE_XMM128)));
            break;
        case obj::UWOP_SAVE_NONVOL_FAR:
        case obj::UWOP_SAVE_XMM128_FAR:
            coff_code_offset_append(o, frag, k->label, f->begin_address);
            coff_seh_byte(o, frag,
                          b | static_cast<unsigned>((k->reg & 15) << 4));
            coff_seh_u16(o, frag,
                         static_cast<unsigned>(
                             off & (k->unwind_op == obj::UWOP_SAVE_XMM128_FAR
                                        ? 0xfff0
                                        : 0xfff8)));
            coff_seh_u16(o, frag, static_cast<unsigned>(off >> 16));
            break;
        case obj::UWOP_PUSH_MACHFRAME:
            coff_code_offset_append(o, frag, k->label, f->begin_address);
            coff_seh_byte(o, frag, b | (off == 1 ? 0x10 : 0));
            break;
        }
    }
    if (count_of_codes & 1)
        coff_seh_u16(o, frag, 0);
    if (f->handles_unwind || f->handles_except)
        coff_seh_rva(o, frag, f->exception_handler);
    else if (!count_of_codes)
        memset(obj::elf_grow(o, frag, 4), 0, 4);
}

const char *coff_seh_handler_data(obj::ElfObj *o, uint32_t *section)
{
    obj::CoffSehFrame *f = coff_seh_frame(o);
    if (!f)
        return SEH_NO_FRAME;
    coff_unwind_info_write(o, f);
    *section = obj::elf_frag(o, obj::elf_symp(o, f->unwind_data)->frag)->sec;
    return nullptr;
}

const char *coff_seh_end(obj::ElfObj *o, uint32_t label, uint32_t *section)
{
    obj::CoffSehFrame *f = coff_seh_frame(o);
    if (!f)
        return SEH_NO_FRAME;
    f->end_address = label;
    o->coff->current = -1;
    coff_unwind_info_write(o, f);
    *section = f->section;
    return nullptr;
}

/* "struct RUNTIME_FUNCTION": the .pdata entries, image-relative */
void coff_pdata_write(obj::ElfObj *o)
{
    obj::CoffState *c = o->coff;
    if (c->current >= 0) {
        obj::elf_error(o, "Unfinished frame!");
        return;
    }
    for (auto &frame : c->frames) {
        obj::CoffSehFrame *f = &frame;
        if (coff_seh_section_of(o, f->end_address) != f->section) {
            obj::elf_error(o,
                           "Cannot represent this expression (.seh_endproc in "
                           "another section than .seh_proc)");
            return;
        }
        uint32_t frag = obj::coff_fragment_latest(
            o, coff_xdata_pdata_section(o, f->section, 1));
        obj::elf_data(o, frag);
        obj::elf_align(o, frag, 2, 0, 0, 0);
        coff_seh_rva(o, frag, f->begin_address);
        if (o->machine != obj::EmAarch64)
            coff_seh_rva(
                o, frag,
                f->end_address); /* begin@IMGREL + (end - begin): the same relocation */
        coff_seh_rva(o, frag, f->unwind_data);
    }
}

} // namespace obj

} // extern "C++"
