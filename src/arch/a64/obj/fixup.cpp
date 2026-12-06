/* fixup.c: the arm64 half of the object's fixup resolution: which relocation types are pc-relative,
 * elf_patch (store a resolved value into its instruction or data field, range-checked), and
 * elf_resolve (decide per fixup: patch in place, or record a relocation through elf_reloc), as
 * LLVM MC's ELF writer decides.
 *
 * elf_resolve runs from elf_finish for every fixup in layout order and sends x86-64 objects to
 * arch/x64/obj/fixup.cpp; elf_patch is also used by the Mach-O writer, so the field encodings live in
 * one place.  A value that does not fit its field, a difference across sections, or an undefined
 * symbol in a subtraction is an error recorded in o->err (first one wins), never an abort.  The
 * rules mirror MC byte for byte: bench/vas-obj.py compares objects with clang's. */
#include "../../../obj/objimpl.h"

namespace obj
{

static int is_pcrel(uint32_t t)
{
    switch (t) {
    case R_AARCH64_PREL64:
    case R_AARCH64_PREL32:
    case R_AARCH64_PREL16:
    case R_AARCH64_LD_PREL_LO19:
    case R_AARCH64_ADR_PREL_LO21:
    case R_AARCH64_TSTBR14:
    case R_AARCH64_CONDBR19:
    case R_AARCH64_JUMP26:
    case R_AARCH64_CALL26:
        return 1;
    }
    return 0;
}

static uint32_t get32(uint8_t *p)
{
    return static_cast<uint32_t>(p[0] | p[1] << 8 | p[2] << 16) |
           static_cast<uint32_t>(p[3]) << 24;
}

static int fits(int64_t v, int bits)
{
    return v >> (bits - 1) == 0 || v >> (bits - 1) == -1;
}

/* Apply a resolved value to the field. */
void elf_patch(obj::ElfObj *o, obj::ElfFix *x, int64_t v)
{
    uint8_t *p = x->p;
    uint32_t w;

    if (o->machine == obj::EM_X86_64) {
        obj::x64_patch(o, x, v);
        return;
    }
    switch (x->type) {
    case R_AARCH64_ABS64:
    case R_AARCH64_PREL64:
        obj::put(p, static_cast<uint64_t>(v), 8);
        return;
    case R_AARCH64_ABS32:
    case R_AARCH64_PREL32:
        if (!(v >= INT32_MIN && v <= static_cast<int64_t>(UINT32_MAX)))
            obj::elf_error(o, "fixup value out of range");
        obj::put(p, static_cast<uint64_t>(v), 4);
        return;
    case R_AARCH64_ABS16:
    case R_AARCH64_PREL16:
        if (!(v >= INT16_MIN && v <= static_cast<int64_t>(UINT16_MAX)))
            obj::elf_error(o, "fixup value out of range");
        obj::put(p, static_cast<uint64_t>(v), 2);
        return;
    case R_VCC_ABS8:
        if (!(v >= INT8_MIN && v <= static_cast<int64_t>(UINT8_MAX)))
            obj::elf_error(o, "fixup value out of range");
        obj::put(p, static_cast<uint64_t>(v), 1);
        return;
    }
    w = get32(p);
    switch (x->type) {
    case R_AARCH64_JUMP26:
    case R_AARCH64_CALL26:
        if (v & 3 || !fits(v, 28))
            obj::elf_error(o, "fixup out of range (branch)");
        w |= static_cast<uint32_t>(v >> 2) & 0x3ffffff;
        break;
    case R_AARCH64_CONDBR19:
    case R_AARCH64_LD_PREL_LO19:
        if (v & 3 || !fits(v, 21))
            obj::elf_error(o, "fixup out of range (19-bit)");
        w |= (static_cast<uint32_t>(v >> 2) & 0x7ffff) << 5;
        break;
    case R_AARCH64_TSTBR14:
        if (v & 3 || !fits(v, 16))
            obj::elf_error(o, "fixup out of range (14-bit)");
        w |= (static_cast<uint32_t>(v >> 2) & 0x3fff) << 5;
        break;
    case R_AARCH64_ADR_PREL_LO21:
        if (!fits(v, 21))
            obj::elf_error(o, "fixup out of range (adr)");
        w |= (static_cast<uint32_t>(v) & 3) << 29 |
             (static_cast<uint32_t>(v >> 2) & 0x7ffff) << 5;
        break;
    case R_AARCH64_ADR_PREL_PG_HI21:
    case R_AARCH64_ADR_PREL_PG_HI21_NC:
        v >>= 12;
        w |= (static_cast<uint32_t>(v) & 3) << 29 |
             (static_cast<uint32_t>(v >> 2) & 0x7ffff) << 5;
        break;
    case R_AARCH64_ADD_ABS_LO12_NC:
    case R_AARCH64_LDST8_ABS_LO12_NC:
        w |= (static_cast<uint32_t>(v) & 0xfff) << 10;
        break;
    case R_AARCH64_LDST16_ABS_LO12_NC:
        w |= (static_cast<uint32_t>(v) & 0xfff) >> 1 << 10;
        break;
    case R_AARCH64_LDST32_ABS_LO12_NC:
        w |= (static_cast<uint32_t>(v) & 0xfff) >> 2 << 10;
        break;
    case R_AARCH64_LDST64_ABS_LO12_NC:
        w |= (static_cast<uint32_t>(v) & 0xfff) >> 3 << 10;
        break;
    case R_AARCH64_LDST128_ABS_LO12_NC:
        w |= (static_cast<uint32_t>(v) & 0xfff) >> 4 << 10;
        break;
    case R_AARCH64_MOVW_UABS_G0:
    case R_AARCH64_MOVW_UABS_G0_NC:
        w |= (static_cast<uint32_t>(v) & 0xffff) << 5;
        break;
    case R_AARCH64_MOVW_UABS_G1:
    case R_AARCH64_MOVW_UABS_G1_NC:
        w |= (static_cast<uint32_t>(v >> 16) & 0xffff) << 5;
        break;
    case R_AARCH64_MOVW_UABS_G2:
    case R_AARCH64_MOVW_UABS_G2_NC:
        w |= (static_cast<uint32_t>(v >> 32) & 0xffff) << 5;
        break;
    case R_AARCH64_MOVW_UABS_G3:
        w |= (static_cast<uint32_t>(v >> 48) & 0xffff) << 5;
        break;
    case R_AARCH64_MOVW_SABS_G0:
    case R_AARCH64_MOVW_SABS_G1:
    case R_AARCH64_MOVW_SABS_G2: {
        /* negative: MOVZ becomes MOVN of the inverted value (as MC's backend does) */
        if (v < 0) {
            v = ~v;
            w &= ~(1u << 30);
        }
        unsigned g = x->type - R_AARCH64_MOVW_SABS_G0;
        w |=
            (static_cast<uint32_t>(static_cast<uint64_t>(v) >> 16 * g) & 0xffff)
            << 5;
        break;
    }
    default:
        obj::elf_error(o, "cannot resolve fixup type %u", x->type);
        return;
    }
    obj::put(p, w, 4);
}

VPRIV void elf_resolve(obj::ElfObj *o, Out *w, obj::ElfFix *x)
{
    if (o->machine == obj::EM_X86_64) {
        obj::x64_resolve(o, w, x);
        return;
    }
    {
        obj::ElfFrag *f = obj::elf_frag(o, x->frag);
        uint32_t S = f->sec;
        uint64_t P = f->base + x->off;
        obj::ElfSym *a;
        if (x->v.add) {
            a = obj::elf_symp(o, x->v.add);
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
        uint32_t type = x->type;
        if (a && (a->flags & obj::ESYM_ABS)) {
            c += static_cast<int64_t>(a->value);
            a = nullptr;
        }
        if (b && (b->flags & obj::ESYM_ABS)) {
            c -= static_cast<int64_t>(b->value);
            b = nullptr;
        }
        if (b) {
            if (!obj::insec(b)) {
                obj::elf_error(
                    o,
                    "symbol '%s' can not be undefined in a subtraction "
                    "expression",
                    b->name);
                return;
            }
            if (a && obj::insec(a) && obj::symsec(o, a) == obj::symsec(o, b)) {
                obj::elf_patch(o, x,
                               static_cast<int64_t>(obj::symoff(o, a)) -
                                   static_cast<int64_t>(obj::symoff(o, b)) + c);
                return;
            }
            if (obj::symsec(o, b) != S) {
                obj::elf_error(o,
                               "cannot represent a difference across sections");
                return;
            }
            c += static_cast<int64_t>(P) -
                 static_cast<int64_t>(obj::symoff(o, b));
            switch (type) {
            case R_AARCH64_ABS64:
                type = R_AARCH64_PREL64;
                break;
            case R_AARCH64_ABS32:
                type = R_AARCH64_PREL32;
                break;
            case R_AARCH64_ABS16:
                type = R_AARCH64_PREL16;
                break;
            default:
                obj::elf_error(o, "unsupported pc-relative fixup");
                return;
            }
            if (!a) {
                obj::elf_patch(o, x, c);
                return;
            }
            x->type = type;
            obj::elf_reloc(o, w, x, P, type, a, x->v.add, c);
            return;
        }
        if (!a) { /* a constant (branch targets too: the pc-relative offset, as MC) */
            obj::elf_patch(o, x, c);
            return;
        }
        if (is_pcrel(type) && obj::insec(a) && obj::symsec(o, a) == S &&
            a->bind == obj::STB_LOCAL && a->type != obj::STT_GNU_IFUNC) {
            obj::elf_patch(o, x,
                           static_cast<int64_t>(obj::symoff(o, a)) + c -
                               static_cast<int64_t>(P));
            return;
        }
        obj::elf_reloc(o, w, x, P, type, a, x->v.add, c);
    }
}

} // namespace obj
