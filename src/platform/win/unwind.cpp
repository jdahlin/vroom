/*
 * unwind.c: Windows x64 unwind information (.xdata, .pdata) from the .seh_* directives, byte for byte
 * as LLVM MC's Win64EH writes it for x86_64-w64-mingw32 (UNWIND_INFO version 1).
 *
 * The caller (the assembler for .seh_*, or a code generator directly) defines a temporary label where a
 * directive stands and passes it; a frame keeps its labels and unwind codes (CoffState in objimpl.h).
 * At .seh_endproc (or .seh_handlerdata) the frame's UNWIND_INFO goes to the end of its .xdata section:
 *
 *   align 4 | version 1 + handler flags << 3 | prologue size | code count | frame register + offset |
 *   the codes, last first, each (offset in the prologue, op | info << 4, 0-2 more 16-bit slots) |
 *   a 16-bit pad to an even count | the handler's RVA, or 4 zero bytes when there are no codes
 *
 * where every offset is a 1-byte label difference the layout resolves.  coff_finish calls
 * coff_unwind_finish, which writes a RUNTIME_FUNCTION (start, end, UNWIND_INFO: three ADDR32NB) per
 * frame to .pdata, in frame order.  The sections follow the function's: .xdata/.pdata for .text,
 * ".xdata$NAME"/".pdata$NAME" (COMDAT, select any, as MinGW has no associative COMDAT) for a COMDAT
 * ".text$NAME", and a .xdata/.pdata of their own for any other section.  Errors are MC's messages,
 * returned to the caller with nothing changed; epilogue directives are checked and otherwise ignored
 * (version 1 has no epilogue codes).  Chained unwind information and version 2 are not written.
 */
#include "common/literal.h"
#include "../../obj/objimpl.h"
#include "common/span.h"

#define SEH_NO_FRAME ".seh_ directive must appear within an active frame"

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

const char *coff_seh_proc(obj::ElfObj *o, uint32_t function_sym, uint32_t label)
{
    obj::CoffState *c = obj::coff_state(o);
    if (c->current >= 0)
        return "Starting a function before ending the previous one!";
    c->frames = static_cast<obj::CoffSehFrame *>(obj::coff_grow(
        o, c->frames, c->frame_count, &c->frame_capacity, sizeof *c->frames));
    obj::CoffSehFrame *f = &c->frames[c->frame_count];
    memset(f, 0, sizeof *f);
    f->function = function_sym;
    f->begin = label;
    f->section = coff_seh_section_of(o, label);
    f->first = c->code_count;
    f->frame_code = -1;
    c->current = static_cast<int32_t>(c->frame_count++);
    return nullptr;
}

static void coff_seh_code(obj::ElfObj *o, obj::CoffSehFrame *f, int op,
                          uint32_t label, unsigned reg, uint64_t offset)
{
    obj::CoffState *c = o->coff;
    c->codes = static_cast<obj::CoffSehCode *>(obj::coff_grow(
        o, c->codes, c->code_count, &c->code_capacity, sizeof *c->codes));
    c->codes[c->code_count++] =
        VCC_LITERAL(obj::CoffSehCode, (uint8_t)op, (uint8_t)reg, label, offset);
    f->count++;
}

const char *coff_seh_push_reg(obj::ElfObj *o, uint32_t label, unsigned reg)
{
    obj::CoffSehFrame *f = coff_seh_frame(o);
    if (!f)
        return SEH_NO_FRAME;
    coff_seh_code(o, f, obj::SehPushNonvol, label, reg, 0);
    return nullptr;
}

const char *coff_seh_alloc(obj::ElfObj *o, uint32_t label, uint64_t size)
{
    obj::CoffSehFrame *f = coff_seh_frame(o);
    if (!f)
        return SEH_NO_FRAME;
    if (!size)
        return "stack allocation size must be non-zero";
    if (size & 7)
        return "stack allocation size is not a multiple of 8";
    int selected;
    if (size > 128) {
        selected = obj::SehAllocLarge;
    } else {
        selected = obj::SehAllocSmall;
    }
    coff_seh_code(o, f, selected, label, 0, size);
    return nullptr;
}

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
    f->frame_code = static_cast<int32_t>(f->count);
    coff_seh_code(o, f, obj::SehSetFpreg, label, reg, offset);
    return nullptr;
}

const char *coff_seh_save_reg(obj::ElfObj *o, uint32_t label, unsigned reg,
                              uint64_t offset)
{
    obj::CoffSehFrame *f = coff_seh_frame(o);
    if (!f)
        return SEH_NO_FRAME;
    if (offset & 7)
        return "register save offset is not 8 byte aligned";
    int selected;
    if (offset > 512 * 1024 - 8) {
        selected = obj::SehSaveNonvolFar;
    } else {
        selected = obj::SehSaveNonvol;
    }
    coff_seh_code(o, f, selected, label, reg, offset);
    return nullptr;
}

const char *coff_seh_save_xmm(obj::ElfObj *o, uint32_t label, unsigned reg,
                              uint64_t offset)
{
    obj::CoffSehFrame *f = coff_seh_frame(o);
    if (!f)
        return SEH_NO_FRAME;
    if (offset & 15)
        return "offset is not a multiple of 16";
    int selected;
    if (offset > 1024 * 1024 - 16) {
        selected = obj::SehSaveXmm128Far;
    } else {
        selected = obj::SehSaveXmm128;
    }
    coff_seh_code(o, f, selected, label, reg, offset);
    return nullptr;
}

const char *coff_seh_push_frame(obj::ElfObj *o, uint32_t label, int code)
{
    obj::CoffSehFrame *f = coff_seh_frame(o);
    if (!f)
        return SEH_NO_FRAME;
    if (f->count)
        return "If present, PushMachFrame must be the first UOP";
    uint64_t offset;
    if (code) {
        offset = 1;
    } else {
        offset = 0;
    }
    coff_seh_code(o, f, obj::SehPushMachframe, label, 0, offset);
    return nullptr;
}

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
    (void)label;
    if (!f)
        return SEH_NO_FRAME;
    obj::ElfSym *fn = obj::elf_symp(o, f->function);
    if (start) {
        f->in_epilogue = 1; /* (also after the error, as MC) */
        if (!f->prolog_end) {
            int selected;
            if (fn->len > 200) {
                selected = 200;
            } else {
                selected = static_cast<int>(fn->len);
            }
            snprintf(o->coff->message, sizeof o->coff->message,
                     "starting epilogue (.seh_startepilogue) before prologue "
                     "has ended (.seh_endprologue) in %.*s",
                     static_cast<int>(selected), fn->name);
            return o->coff->message;
        }
        f->in_epilogue = 1;
        return nullptr;
    }
    if (!f->in_epilogue) {
        int selected_2;
        if (fn->len > 200) {
            selected_2 = 200;
        } else {
            selected_2 = static_cast<int>(fn->len);
        }
        snprintf(o->coff->message, sizeof o->coff->message,
                 "Stray .seh_endepilogue in %.*s", static_cast<int>(selected_2),
                 fn->name);
        return o->coff->message;
    }
    f->in_epilogue = 0;
    return nullptr;
}

const char *coff_seh_handler(obj::ElfObj *o, uint32_t handler_sym, int unwind,
                             int except)
{
    obj::CoffSehFrame *f = coff_seh_frame(o);
    if (!f)
        return SEH_NO_FRAME;
    if (!unwind && !except)
        return "Don't know what kind of handler this is!";
    f->handler = handler_sym;
    f->handles_unwind |= static_cast<uint8_t>(!!unwind);
    f->handles_except |= static_cast<uint8_t>(!!except);
    return nullptr;
}

/* the .xdata (pdata = 0) or .pdata section for a function in section text */
static uint32_t coff_seh_table_section(obj::ElfObj *o, uint32_t text, int pdata)
{
    const char *base;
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
        uint32_t k;
        if (dollar) {
            k = static_cast<uint32_t>(
                t->len - static_cast<uint32_t>(dollar + 1 - t->name));
        } else {
            k = 0;
        }
        char *n = static_cast<char *>(obj::rpush(&o->arena, 8 + k, 1));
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
    uint8_t *p = obj::elf_grow(o, frag, 2);
    p[0] = static_cast<uint8_t>(v);
    p[1] = static_cast<uint8_t>(v >> 8);
}

/* label - begin in one byte, resolved at layout */
static void coff_seh_offset(obj::ElfObj *o, uint32_t frag, uint32_t label,
                            uint32_t begin)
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

static unsigned coff_seh_slots(const obj::CoffSehCode *k)
{
    switch (k->op) {
    case obj::SehSaveNonvol:
    case obj::SehSaveXmm128:
        return 2;
    case obj::SehSaveNonvolFar:
    case obj::SehSaveXmm128Far:
        return 3;
    case obj::SehAllocLarge: {
        if (k->offset > 512 * 1024 - 8) {
            return 3;
        }
        return 2;
    }
    default:
        return 1;
    }
}

/* MC's EmitUnwindInfo: once per frame */
static void coff_seh_info(obj::ElfObj *o, obj::CoffSehFrame *f)
{
    if (f->info)
        return;
    uint32_t frag =
        obj::coff_fragment_latest(o, coff_seh_table_section(o, f->section, 0));
    obj::CoffSehCode *codes = o->coff->codes + f->first;
    obj::elf_data(o, frag);
    obj::elf_align(o, frag, 2, 0, 0, 0);
    f->info = obj::coff_label_here(o, frag);
    unsigned flags = 1, count = 0;
    if (f->handles_unwind)
        flags |= 2 << 3;
    if (f->handles_except)
        flags |= 1 << 3;
    for (const auto &code : common::vspan(codes, f->count))
        count += coff_seh_slots(&code);
    coff_seh_byte(o, frag, flags);
    if (f->prolog_end)
        coff_seh_offset(o, frag, f->prolog_end, f->begin);
    else
        coff_seh_byte(o, frag, 0);
    coff_seh_byte(o, frag, count);
    unsigned int selected;
    if (f->frame_code >= 0) {
        selected =
            static_cast<unsigned int>((codes[f->frame_code].reg & 15) |
                                      (codes[f->frame_code].offset & 0xf0));
    } else {
        selected = 0;
    }
    coff_seh_byte(o, frag, selected);
    for (uint32_t i = f->count; i-- > 0;) {
        const obj::CoffSehCode *k = &codes[i];
        unsigned b = k->op & 15;
        uint64_t off = k->offset;
        switch (k->op) {
        case obj::SehPushNonvol:
            coff_seh_offset(o, frag, k->label, f->begin);
            coff_seh_byte(o, frag,
                          b | static_cast<unsigned>((k->reg & 15) << 4));
            break;
        case obj::SehAllocLarge:
            coff_seh_offset(o, frag, k->label, f->begin);
            if (off > 512 * 1024 - 8) {
                coff_seh_byte(o, frag, b | 0x10);
                coff_seh_u16(o, frag, static_cast<unsigned>(off & 0xfff8));
                coff_seh_u16(o, frag, static_cast<unsigned>(off >> 16));
            } else {
                coff_seh_byte(o, frag, b);
                coff_seh_u16(o, frag, static_cast<unsigned>(off >> 3));
            }
            break;
        case obj::SehAllocSmall:
            coff_seh_offset(o, frag, k->label, f->begin);
            coff_seh_byte(
                o, frag, b | static_cast<unsigned>(((off - 8) >> 3) & 15) << 4);
            break;
        case obj::SehSetFpreg:
            coff_seh_offset(o, frag, k->label, f->begin);
            coff_seh_byte(o, frag, b);
            break;
        case obj::SehSaveNonvol:
        case obj::SehSaveXmm128:
            coff_seh_offset(o, frag, k->label, f->begin);
            coff_seh_byte(o, frag,
                          b | static_cast<unsigned>((k->reg & 15) << 4));
            coff_seh_u16(o, frag,
                         static_cast<unsigned>(
                             (off >> 3) >>
                             static_cast<int>(k->op == obj::SehSaveXmm128)));
            break;
        case obj::SehSaveNonvolFar:
        case obj::SehSaveXmm128Far:
            coff_seh_offset(o, frag, k->label, f->begin);
            coff_seh_byte(o, frag,
                          b | static_cast<unsigned>((k->reg & 15) << 4));
            coff_seh_u16(
                o, frag,
                static_cast<unsigned>(
                    off & (k->op == obj::SehSaveXmm128Far ? 0xfff0 : 0xfff8)));
            coff_seh_u16(o, frag, static_cast<unsigned>(off >> 16));
            break;
        case obj::SehPushMachframe:
            coff_seh_offset(o, frag, k->label, f->begin);
            coff_seh_byte(o, frag, b | (off == 1 ? 0x10 : 0));
            break;
        }
    }
    if (count & 1)
        coff_seh_u16(o, frag, 0);
    if (f->handles_unwind || f->handles_except)
        coff_seh_rva(o, frag, f->handler);
    else if (!count)
        memset(obj::elf_grow(o, frag, 4), 0, 4);
}

const char *coff_seh_handler_data(obj::ElfObj *o, uint32_t *section)
{
    obj::CoffSehFrame *f = coff_seh_frame(o);
    if (!f)
        return SEH_NO_FRAME;
    coff_seh_info(o, f);
    *section = obj::elf_frag(o, obj::elf_symp(o, f->info)->frag)->sec;
    return nullptr;
}

const char *coff_seh_end(obj::ElfObj *o, uint32_t label, uint32_t *section)
{
    obj::CoffSehFrame *f = coff_seh_frame(o);
    if (!f)
        return SEH_NO_FRAME;
    f->end = label;
    o->coff->current = -1;
    coff_seh_info(o, f);
    *section = f->section;
    return nullptr;
}

VPRIV void coff_unwind_finish(obj::ElfObj *o)
{
    obj::CoffState *c = o->coff;
    if (c->current >= 0) {
        obj::elf_error(o, "Unfinished frame!");
        return;
    }
    for (auto &frame : common::vspan(c->frames, c->frame_count)) {
        obj::CoffSehFrame *f = &frame;
        if (coff_seh_section_of(o, f->end) != f->section) {
            obj::elf_error(o,
                           "Cannot represent this expression (.seh_endproc in "
                           "another section than .seh_proc)");
            return;
        }
        uint32_t frag = obj::coff_fragment_latest(
            o, coff_seh_table_section(o, f->section, 1));
        obj::elf_data(o, frag);
        obj::elf_align(o, frag, 2, 0, 0, 0);
        coff_seh_rva(o, frag, f->begin);
        coff_seh_rva(
            o, frag,
            f->end); /* begin@IMGREL + (end - begin): the same relocation */
        coff_seh_rva(o, frag, f->info);
    }
}

} // namespace obj
