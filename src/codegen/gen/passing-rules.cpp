/*
 * passing-rules.cpp: how each target passes what VIR has no scalar of
 * (codegen/gen.h, PassingRules; SPEC-vir.md 9.1's groups): AAPCS64
 * (B.3-C.16, Linux and Apple), the SysV x86-64 psABI (3.2.3) and Windows
 * x64's convention, as clang applies them.
 */
#include <algorithm>
#include <array>
#include <bit>

#include "codegen/gen.h"

namespace codegen::gen
{

namespace
{

/* one register of `piece` */
Passing one_register(uint8_t piece, uint64_t size, uint32_t align)
{
    return {.kind = Passing::Kind::Registers,
            .pieces = 1,
            .classes = {piece},
            .size = size,
            .align = align};
}

/* the eightbytes of an object of at most 16 bytes, in general registers */
Passing general_registers(uint64_t size, uint32_t align)
{
    return {.kind = Passing::Kind::Registers,
            .pieces = static_cast<uint8_t>((size + 7) / 8),
            .classes = {vir::VirClassInt, vir::VirClassInt},
            .offsets = {0, 8},
            .size = size,
            .align = align};
}

uint8_t vector_class(uint64_t bytes)
{
    if (bytes == 64)
        return vir::VirClassV512;
    if (bytes == 32)
        return vir::VirClassV256;
    if (bytes == 16)
        return vir::VirClassV128;
    return vir::VirClassF64;
}

/* AAPCS64 B.5: a homogeneous floating-point aggregate of 1 to 4 members of
   one floating type: its class, else 0.  The fields are sorted by offset; a
   union's members repeat offsets */
uint8_t homogeneous_class(const Field *fields, uint32_t count, uint64_t size)
{
    Scalar s = fields[0].scalar;
    bool halves = fields[0].half;
    if (s != Scalar::F32 && s != Scalar::F64 && !halves)
        return 0;
    uint64_t bytes = scalar_size(s);
    uint64_t members = 0;
    for (uint32_t i = 0; i < count; i++) {
        if (fields[i].scalar != s || fields[i].half != halves ||
            fields[i].offset % bytes)
            return 0;
        uint64_t at = fields[i].offset / bytes;
        if (at > members)
            return 0;
        if (at == members)
            members++;
    }
    if (members > 4 || size != members * bytes)
        return 0;
    /* (a half: the low two bytes of a register, VIR's f32 class) */
    if (s == Scalar::F32 || halves)
        return vir::VirClassF32;
    return vir::VirClassF64;
}

bool is_binary128(const Field &field)
{
    return field.vector == 16 && field.scalar == Scalar::F64;
}

/* SysV 3.2.3: at most 16 bytes of aligned scalars: each eightbyte INTEGER if
   a field in it is, else SSE */
void eightbytes(const Field *fields, uint32_t count, Passing &out)
{
    out.kind = Passing::Kind::Registers;
    for (uint32_t i = 0; i < (out.size + 7) / 8; i++) {
        bool integer = false, used = false;
        for (uint32_t k = 0; k < count; k++)
            if (fields[k].offset / 8 == i) {
                used = true;
                if (!scalar_is_float(fields[k].scalar) && !fields[k].half)
                    integer = true;
            }
        /* (an eightbyte of padding alone is NO_CLASS: no register, a
           leading one too: clang passes the second alone, its offset kept) */
        if (!used)
            continue;
        uint32_t piece = out.pieces++;
        out.offsets[piece] = static_cast<uint8_t>(i * 8);
        if (integer)
            out.classes[piece] = vir::VirClassInt;
        else if (out.size - i * 8 <= 4)
            out.classes[piece] = vir::VirClassF32;
        else
            out.classes[piece] = vir::VirClassF64;
    }
}

bool arm64(const PassingRules &rules)
{
    return rules.target == vir::Target::A64Linux ||
           rules.target == vir::Target::A64Darwin;
}

/* SysV 3.2.3, a vector that is not of 8 or 16 bytes (or a <1 x double>) by
   clang's classes: up to 4 bytes INTEGER; past the widest register, an
   argument in memory and a result in up to four of them */
void sysv_vector(const PassingRules &rules, const VectorShape &of, bool result,
                 Passing &out)
{
    if (of.size <= 4) {
        out = one_register(vir::VirClassInt, of.size, of.align);
        return;
    }
    out = PassingRules::in_memory({.size = of.size, .align = of.align}, result);
    /* (of __int128, whatever the registers) */
    if (of.lane == VectorShape::Lane::Int128)
        return;
    if (of.size > 16 && of.size <= rules.vector_bytes) {
        out = one_register(vector_class(of.size), of.size, of.align);
        return;
    }
    if (!result || of.size > uint64_t{4} * rules.vector_bytes)
        return;
    out.kind = Passing::Kind::Registers;
    out.pieces = static_cast<uint8_t>(of.size / rules.vector_bytes);
    for (uint32_t i = 0; i < out.pieces; i++) {
        out.classes[i] = vector_class(rules.vector_bytes);
        out.offsets[i] = static_cast<uint8_t>(i * rules.vector_bytes);
    }
}

/* SysV 3.2.3, at most 16 bytes with vector members: a 16-byte vector is SSE
   and SSEUP, one of 8 bytes SSE; an eightbyte where fields overlap or meet is
   INTEGER if one of them is, else SSE, and SSEUP only if all are.  SSE with
   SSEUP is one vector register, an SSEUP after another class is SSE */
bool sysv_vector_eightbytes(const Field *fields, uint32_t count, bool result,
                            Passing &out)
{
    std::array<bool, 2> used = {}, integer = {};
    bool upper = true;
    for (uint32_t i = 0; i < count; i++) {
        const Field &field = fields[i];
        uint32_t bytes = field.vector;
        if (!bytes)
            bytes = scalar_size(field.scalar);
        if (field.offset % bytes) {
            out = PassingRules::in_memory(
                {.size = out.size, .align = out.align}, result);
            return true;
        }
        /* (clang gives a <1 x double> no class: not yet) */
        if (field.vector == 8 && field.scalar == Scalar::F64)
            return false;
        const uint64_t at = field.offset / 8;
        used[at] = true;
        if (bytes == 16)
            used[1] = true;
        else if (at == 1)
            upper = false;
        if (!field.vector && !field.half && !scalar_is_float(field.scalar))
            integer[at] = true;
    }
    if (used[1] && upper && !integer[0]) {
        out = one_register(vir::VirClassV128, out.size, out.align);
        return true;
    }
    out.kind = Passing::Kind::Registers;
    for (uint32_t i = 0; i < 2; i++) {
        if (!used[i])
            continue;
        uint32_t piece = out.pieces++;
        out.offsets[piece] = static_cast<uint8_t>(i * 8);
        if (integer[i])
            out.classes[piece] = vir::VirClassInt;
        else
            out.classes[piece] = vir::VirClassF64;
    }
    return true;
}

/* a class with vector members: AAPCS64's homogeneous short-vector
   aggregate in as many vector registers (C.2), one of over 16 bytes else by
   reference; SysV's single vector in one, over 16 bytes in memory */
bool with_vectors(const PassingRules &rules, const Field *fields,
                  uint32_t count, bool result, Passing &out)
{
    uint32_t bytes = fields[0].vector;
    bool homogeneous =
        bytes && count <= 4 && out.size == uint64_t{count} * bytes;
    bool overlapped = false, quads = false, others = false;
    /* (clang tells a homogeneous aggregate's vectors apart by size alone) */
    bool one_vector = bytes && bytes <= 16 && out.size == bytes;
    for (uint32_t i = 0; i < count; i++) {
        homogeneous = homogeneous && fields[i].vector == bytes &&
                      fields[i].scalar == fields[0].scalar &&
                      fields[i].offset == uint64_t{i} * bytes;
        overlapped =
            overlapped || (i && fields[i].offset == fields[i - 1].offset);
        one_vector = one_vector && fields[i].vector == bytes;
        quads = quads || is_binary128(fields[i]);
        others = others || !is_binary128(fields[i]);
    }
    if (overlapped && out.size <= 16) {
        /* a union: one of nothing but binary128 travels as that does (a
           homogeneous aggregate, SSE and SSEUP), one of vectors of its size
           as they do; AAPCS64 passes a mixed one in general registers */
        if (!others)
            out = rules.extended(Extended::Binary128, result);
        else if (!arm64(rules))
            return sysv_vector_eightbytes(fields, count, result, out);
        else if (one_vector && !quads)
            out = one_register(vector_class(bytes), out.size, out.align);
        else
            out = general_registers(out.size, out.align);
        return true;
    }
    /* SysV 3.2.3: a class of one 256- or 512-bit vector is SSE, SSEUP...:
       in one register of that width, as the vector itself */
    if (!arm64(rules) && homogeneous && count == 1 && bytes > 16 &&
        out.align == bytes && bytes <= rules.vector_bytes) {
        out = one_register(vector_class(bytes), out.size, out.align);
        return true;
    }
    if (homogeneous &&
        (arm64(rules) || count == 1 || (bytes == 8 && count == 2))) {
        out.kind = Passing::Kind::Registers;
        out.pieces = static_cast<uint8_t>(count);
        for (uint32_t i = 0; i < count; i++) {
            out.classes[i] = vector_class(bytes);
            out.offsets[i] = static_cast<uint8_t>(i * bytes);
        }
        return true;
    }
    if (out.size <= 16 && arm64(rules)) {
        /* AAPCS64 C.10, C.12: no homogeneous one, in general registers */
        out = general_registers(out.size, out.align);
        return true;
    }
    if (out.size <= 16)
        return sysv_vector_eightbytes(fields, count, result, out);
    out =
        PassingRules::in_memory({.size = out.size, .align = out.align}, result);
    return true;
}

} // namespace

Passing PassingRules::in_memory(const Extent &of, bool result)
{
    Passing out = {.size = of.size, .align = of.align};
    if (result)
        out.kind = Passing::Kind::Result;
    return out;
}

Passing PassingRules::extended(Extended kind, bool result) const
{
    switch (kind) {
    case Extended::Half: {
        /* the low two bytes of a vector register */
        Passing out = one_register(vir::VirClassF32, 2, 2);
        out.exact_size = true;
        return out;
    }
    case Extended::Binary128:
        return one_register(vir::VirClassV128, 16, 16);
    case Extended::X87: {
        /* SysV: class X87, a result in st(0) */
        if (!result)
            return in_memory({.size = 16, .align = 16}, false);
        Passing out = one_register(vir::VirClassV128, 16, 16);
        out.x87 = true;
        return out;
    }
    case Extended::X87Complex:
        /* SysV: class COMPLEX_X87, a result in st(0) and st(1) */
        if (!result || microsoft)
            return in_memory({.size = 32, .align = 16}, result);
        return {.kind = Passing::Kind::Registers,
                .pieces = 2,
                .classes = {vir::VirClassV128, vir::VirClassV128},
                .offsets = {0, 16},
                .size = 32,
                .align = 16,
                .x87 = true};
    case Extended::Int128:
        /* Windows x64: by the address of a copy, a result in xmm0 */
        if (microsoft && result)
            return one_register(vir::VirClassV128, 16, 16);
        if (microsoft)
            return in_memory({.size = 16, .align = 16}, false);
        /* (AAPCS64 C.8: an even pair) */
        return general_registers(16, 16);
    case Extended::BitInt128:
        break;
    }
    if (microsoft)
        return in_memory({.size = 16, .align = 16}, result);
    /* SysV: two eightbytes aligned as them; AAPCS64: as __int128 */
    if (!arm64(*this))
        return general_registers(16, 8);
    return general_registers(16, 16);
}

bool PassingRules::vector(const VectorShape &of, bool result,
                          Passing &out) const
{
    using Lane = VectorShape::Lane;
    Extent extent = {.size = of.size, .align = of.align};
    if (microsoft) {
        /* (of 16 bytes or more an argument is by the address of a copy as
           any other, a result in xmm0, a wider one through a pointer; 8 or
           less, of integers, is one integer register: the bits of a small
           class.  clang splits a vector of __int128 into 64-bit registers:
           not yet) */
        if (of.lane == Lane::Bit || of.lane == Lane::Int128)
            return false;
        if (of.size < 16) {
            out = one_register(vir::VirClassInt, of.size, of.align);
            return of.lane == Lane::Integer && std::has_single_bit(of.size);
        }
        out = in_memory(extent, result);
        if (result && of.size == 16)
            out = one_register(vir::VirClassV128, of.size, of.align);
        return true;
    }
    /* [impl.clang]: arm64 returns a <1 x i128> in x0 and x1 */
    if (arm64(*this) && result && of.size == 16 && of.lane == Lane::Int128) {
        out = general_registers(of.size, of.align);
        return true;
    }
    if (of.lane == Lane::Bit && (arm64(*this) || of.size > 8))
        return false;
    /* AAPCS64 C.3, C.4 and SysV: one vector or floating-point register (a
       <1 x double> argument of SysV in memory, clang's) */
    bool lone_double =
        !arm64(*this) && of.size == 8 && of.lane == Lane::Double && !result;
    if ((of.size == 16 || of.size == 8) && !lone_double) {
        out = one_register(vector_class(of.size), of.size, of.align);
        return true;
    }
    if (!arm64(*this)) {
        if (of.size > 4 && !lone_double &&
            (of.size < 16 || of.align > 256 || !std::has_single_bit(of.size)))
            return false;
        sysv_vector(*this, of, result, out);
        return true;
    }
    /* AAPCS64 B.4: a larger one by reference */
    if (of.size <= 16 || of.align > 16)
        return false;
    out = in_memory(extent, result);
    return true;
}

bool PassingRules::atomic_aggregate(const Extent &of, bool result,
                                    Passing &out) const
{
    if (microsoft)
        return false;
    /* in memory on x86-64, as the integers of its size on arm64 */
    out = in_memory(of, result);
    if (arm64(*this) && of.size <= 16)
        out = general_registers(of.size, of.align);
    return true;
}

/* Windows x64: a class of 1, 2, 4 or 8 bytes in one integer register, any
   other by the address of a copy (a result through a pointer in rcx),
   whatever its members.  Elsewhere over 64 bytes is in memory (SysV: over 16
   bytes, or one vector of at most 64; AAPCS64: over 16 bytes, or an HFA or
   HVA of at most four members of at most 16 bytes) */
bool PassingRules::aggregate_by_size(const Extent &of, bool result,
                                     Passing &out) const
{
    if (microsoft && of.size <= 8 && std::has_single_bit(of.size)) {
        out = one_register(vir::VirClassInt, of.size, of.align);
        return true;
    }
    out = in_memory(of, result);
    return microsoft || of.size > 64;
}

bool PassingRules::aggregate(Field *fields, uint32_t count, const Extent &of,
                             bool result, Passing &out) const
{
    if (aggregate_by_size(of, result, out))
        return true;
    std::sort(fields, fields + count, [](const Field &x, const Field &y) {
        return x.offset < y.offset;
    });
    /* (what in_memory found is the answer until a register is) */
    Passing memory = out;
    if (!count) {
        /* an empty class (clang's ABI lowering): a result is nothing on
           every target, an argument too on Apple's arm64 and SysV x86-64
           (no INTEGER or SSE eightbyte); AAPCS64 elsewhere passes it as
           one byte in a general register, as GCC does (one of size 0,
           [ext:gnu_zero_length_array]'s, nothing) */
        out.kind = Passing::Kind::Registers;
        if (!result && target == vir::Target::A64Linux && of.size)
            out = one_register(vir::VirClassInt, of.size, of.align);
        return true;
    }
    bool vectors = false, x87 = false, others = false, unaligned = false;
    for (uint32_t i = 0; i < count; i++) {
        const Field &field = fields[i];
        if (field.memory)
            return true;
        vectors = vectors || field.vector;
        x87 = x87 || field.x87;
        others = others || !field.x87;
        if (field.vector || field.x87)
            continue;
        uint32_t bytes = scalar_size(field.scalar);
        unaligned = unaligned || field.offset % bytes;
        if (field.offset + bytes > of.size)
            return false;
    }
    if (x87) {
        /* SysV 3.2.3: nothing but one long double (or a union of them) is
           class X87 as it is; with another field, or a second, in memory */
        if (!others && of.size == 16)
            out = extended(Extended::X87, result);
        return true;
    }
    if (vectors && !with_vectors(*this, fields, count, result, out))
        return false;
    if (!arm64(*this)) {
        /* SysV 3.2.3: over 16 bytes or with an unaligned field in memory */
        if (!vectors && of.size <= 16 && !unaligned)
            eightbytes(fields, count, out);
        return true;
    }
    /* AAPCS64 C.2, C.3: an HFA in floating-point registers; C.10, C.12: up
       to 16 bytes in general registers; B.4: larger by reference to a copy
       (VIR's memory group), a result through x8 */
    uint8_t h = 0;
    if (!vectors)
        h = homogeneous_class(fields, count, of.size);
    if (h) {
        uint32_t bytes = scalar_size(fields[0].scalar);
        out.kind = Passing::Kind::Registers;
        out.pieces = static_cast<uint8_t>(of.size / bytes);
        out.exact_size = true;
        for (uint32_t i = 0; i < out.pieces; i++) {
            out.classes[i] = h;
            out.offsets[i] = static_cast<uint8_t>(i * bytes);
        }
    } else if (!vectors && of.size <= 16) {
        out = general_registers(of.size, of.align);
    }
    /* AAPCS64 B.6, C.10: in registers, or a stack slot instead of them, it
       is aligned to 8 or 16 bytes as its members are; Apple's as the class
       is */
    if (target == vir::Target::A64Linux && out.kind != memory.kind) {
        out.align = std::min(out.align, 16U);
        if (of.natural_align <= 8)
            out.align = std::min(out.align, 8U);
    }
    return true;
}

} // namespace codegen::gen
