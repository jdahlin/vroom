/* x86-64 fixups: pc-relative ones, how a value is stored, and whether a
 * fixup resolves in place or becomes a relocation (as LLVM MC's x86 ELF
 * writer).  Every x86 field is a little-endian integer at the fixup. */
module;

#include <stdint.h>

module obj;

import :internal;

extern "C++" {

namespace obj
{

int x64_pcrel(uint32_t t)
{
    switch (t) {
    case RX8664Pc8:
    case RX8664Pc16:
    case RX8664Pc32:
    case RX8664Pc64:
    case RX8664Plt32:
    case RX8664Gotpcrel:
    case RX8664Gotpcrelx:
    case RX8664RexGotpcrelx:
    case RX8664Gottpoff:
    case RX8664Tlsgd:
    case RX8664Tlsld:
    case RX8664Gotpc32:
        return 1;
    }
    return 0;
}

/* the field's size in bytes */
static int x64_fsize(uint32_t t)
{
    switch (t) {
    case RX866464:
    case RX8664Pc64:
    case RX8664Dtpoff64:
    case RX8664Tpoff64:
    case RX8664Gotoff64:
    case RX8664Size64:
        return 8;
    case RX866416:
    case RX8664Pc16:
        return 2;
    case RX86648:
    case RX8664Pc8:
        return 1;
    case RVccCoffSection:
        return 2;
    default:
        return 4;
    }
}

void x64_patch(obj::ElfObj *o, obj::ElfFix *x, int64_t v)
{
    int n = x64_fsize(x->type);

    if (x->type == RVccAbs8)
        n = 1;
    if (n < 8) {
        int64_t lo = -(static_cast<int64_t>(1) << (8 * n - 1)),
                hi = (static_cast<int64_t>(1) << (8 * n)) - 1;

        if (x->type == RX866432s || obj::x64_pcrel(x->type))
            hi = (static_cast<int64_t>(1) << (8 * n - 1)) - 1;
        if (v < lo || v > hi)
            obj::elf_error(o,
                           "value of %lld is too large for field of %d byte%s",
                           static_cast<long long>(v), n, n > 1 ? "s" : "");
    }
    common::bytes_store(x->p, static_cast<uint64_t>(v), n);
}

/* GOT and TLS relocations name their symbol (MC); TLS ones make it STT_TLS */
int x64_keepsym(uint32_t t, int *tls)
{
    *tls = t == RX8664Tlsgd || t == RX8664Tlsld || t == RX8664Gottpoff ||
           t == RX8664Tpoff32 || t == RX8664Tpoff64 || t == RX8664Dtpoff32 ||
           t == RX8664Dtpoff64;
    return *tls || t == RX8664Got32 || t == RX8664Gotpcrel ||
           t == RX8664Gotpcrelx || t == RX8664RexGotpcrelx ||
           t == RX8664Gotoff64 || t == RX8664Size32 || t == RX8664Size64;
}

void x64_resolve(obj::ElfObj *o, Out *w, obj::ElfFix *x)
{
    obj::ElfFrag *f = obj::elf_frag(o, x->frag);
    uint32_t s = f->sec;
    uint64_t p = f->base + x->off;
    obj::ElfSym *a = nullptr;
    if (x->v.add) {
        a = obj::elf_symp(o, x->v.add);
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
    uint32_t type = x->type;

    if (type == RVccAbs8)
        type = x->type = RX86648;
    if (a && (a->flags & obj::EsymAbs)) {
        c += static_cast<int64_t>(a->value);
        a = nullptr;
    }
    if (b && (b->flags & obj::EsymAbs)) {
        c -= static_cast<int64_t>(b->value);
        b = nullptr;
    }
    if (b) {
        if (!obj::insec(b)) {
            obj::elf_error(
                o,
                "symbol '%s' can not be undefined in a subtraction expression",
                b->name);
            return;
        }
        if (a && obj::insec(a) && obj::symsec(o, a) == obj::symsec(o, b)) {
            obj::x64_patch(o, x,
                           static_cast<int64_t>(obj::symoff(o, a)) -
                               static_cast<int64_t>(obj::symoff(o, b)) + c);
            return;
        }
        if (obj::symsec(o, b) != s) {
            obj::elf_error(o, "cannot represent a difference across sections");
            return;
        }
        c += static_cast<int64_t>(p) - static_cast<int64_t>(obj::symoff(o, b));
        switch (type) {
        case RX866464:
            type = RX8664Pc64;
            break;
        case RX866432:
        case RX866432s:
            type = RX8664Pc32;
            break;
        case RX866416:
            type = RX8664Pc16;
            break;
        case RX86648:
            type = RX8664Pc8;
            break;
        default:
            obj::elf_error(o, "unsupported pc-relative fixup");
            return;
        }
        if (!a) {
            obj::x64_patch(o, x, c);
            return;
        }
        x->type = type;
        obj::elf_reloc(o, w, x, p, type, a, x->v.add, c);
        return;
    }
    if (!a && obj::x64_pcrel(type)) {
        /* a distance to an address of its own: known when the code is
           placed.  A relocation without a symbol, as MC's */
        if (type == RX8664Plt32)
            type = x->type = RX8664Pc32;
        obj::elf_reloc(o, w, x, p, type, nullptr, 0, c);
        return;
    }
    if (!a) {
        obj::x64_patch(o, x, c);
        return;
    }
    if (obj::x64_pcrel(type) && !x->pad && type != RX8664Gotpcrel &&
        type != RX8664Gotpcrelx && type != RX8664RexGotpcrelx &&
        type != RX8664Gottpoff && type != RX8664Tlsgd && type != RX8664Tlsld &&
        obj::insec(a) && obj::symsec(o, a) == s && a->bind == obj::StbLocal &&
        a->type != obj::SttGnuIfunc) {
        obj::x64_patch(o, x,
                       static_cast<int64_t>(obj::symoff(o, a)) + c -
                           static_cast<int64_t>(p));
        return;
    }
    obj::elf_reloc(o, w, x, p, type, a, x->v.add, c);
}

} // namespace obj

} // extern "C++"
