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
    Passing out = {.kind = Passing::Kind::Registers,
                   .pieces = static_cast<uint8_t>((size + 7) / 8),
                   .size = size,
                   .align = align};
    for (uint32_t i = 0; i < out.pieces; i++) {
        out.classes[i] = vir::VirClassInt;
        out.offsets[i] = static_cast<uint8_t>(i * 8);
    }
    return out;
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
           rules.target == vir::Target::A64Darwin ||
           rules.target == vir::Target::A64Windows;
}

/* SysV 3.2.3, a vector that is not of 8 or 16 bytes (or a <1 x double>) by
   clang's classes: up to 4 bytes INTEGER; past the widest register, an
   argument in memory and a result in up to four of them */
void result_in_vectors(const PassingRules &rules, const VectorShape &of,
                       Passing &out)
{
    out.kind = Passing::Kind::Registers;
    out.pieces = static_cast<uint8_t>(of.size / rules.vector_bytes);
    for (uint32_t i = 0; i < out.pieces; i++) {
        out.classes[i] = vector_class(rules.vector_bytes);
        out.offsets[i] = static_cast<uint8_t>(i * rules.vector_bytes);
    }
}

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
    result_in_vectors(rules, of, out);
}

/* [impl.clang], Windows x64 (LLVM's convention): a result in up to four of the widest registers the function has, a
   wider one through a pointer; an argument by the address of a copy, of as many parts as it has registers */
void microsoft_vector(const PassingRules &rules, const VectorShape &of,
                      bool result, Passing &out)
{
    out = PassingRules::in_memory({.size = of.size, .align = of.align}, result);
    const uint64_t parts = of.size / rules.vector_bytes;
    if (result && parts <= 1)
        out = one_register(vector_class(of.size), of.size, of.align);
    else if (result && parts <= 4)
        result_in_vectors(rules, of, out);
    if (result || parts <= 1 || parts > Passing::pieces_max)
        return;
    out.kind = Passing::Kind::Registers;
    out.pieces = static_cast<uint8_t>(parts);
    out.part_bytes = static_cast<uint8_t>(rules.vector_bytes);
}

/* [impl.clang]: arm64's result of at most 4 bytes, as LLVM makes its lanes
   legal: three in a general register each, two or four integers widened to
   fill d0, one lane or halves in s0 as they are */
void small_arm64_result(const VectorShape &of, Passing &out)
{
    if (of.lanes == 3) {
        out.pieces = 3;
        out.size = 3; /* (not the padding) */
        out.classes = {vir::VirClassInt, vir::VirClassInt, vir::VirClassInt};
        out.offsets = {0, 1, 2};
        return;
    }
    out.classes[0] = vir::VirClassF32;
    if (of.lanes == 1 || of.lane != VectorShape::Lane::Integer)
        return;
    out.classes[0] = vir::VirClassF64;
    out.widened_lane = static_cast<uint8_t>(of.size / of.lanes);
}

/* SysV 3.2.3, at most 16 bytes with vector members: a 16-byte vector is SSE
   and SSEUP, one of 8 bytes SSE; an eightbyte where fields overlap or meet is
   INTEGER if one of them is, else SSE, and SSEUP only if all are.  SSE with
   SSEUP is one vector register, an SSEUP after another class is SSE */
void sysv_vector_eightbytes(const Field *fields, uint32_t count, bool result,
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
            return;
        }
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
        return;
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
}

/* SysV 3.2.3, over 16 bytes: a class is in one 256- or 512-bit register if a
   vector at its start gives SSE and SSEUP and nothing else in it, as a
   union's other members, another class: the first eightbyte may be SSE twice
   and the others are SSEUP alone.  The vector is smaller than the class only
   in a union aligned past it (Lowering::sysv_in_memory) */
bool one_wide_vector(const PassingRules &rules, const Field *fields,
                     uint32_t count, const Passing &of)
{
    if (of.size > rules.vector_bytes)
        return false;
    bool whole = false;
    for (uint32_t i = 0; i < count; i++) {
        const Field &field = fields[i];
        if (field.vector >= 16) {
            if (field.offset)
                return false;
            whole = true;
            continue;
        }
        bool sse = field.vector || field.half || scalar_is_float(field.scalar);
        if (!sse || field.offset >= 8)
            return false;
    }
    return whole;
}

/* a class with vector members: AAPCS64's homogeneous short-vector aggregate
   (B.5: 1 to 4 members of one size, a union's repeating offsets) in as many
   vector registers (C.2), one of over 16 bytes else by reference; SysV's
   single vector in one, over 16 bytes in memory.  The fields are sorted by
   offset */
void with_vectors(const PassingRules &rules, const Field *fields,
                  uint32_t count, bool result, Passing &out)
{
    /* (clang tells a homogeneous aggregate's vectors apart by size alone,
       and a binary128 from them) */
    const uint32_t bytes = fields[0].vector;
    bool homogeneous = bytes != 0;
    uint32_t members = 0;
    for (uint32_t i = 0; i < count && homogeneous; i++) {
        homogeneous = fields[i].vector == bytes &&
                      fields[i].offset % bytes == 0 &&
                      fields[i].offset / bytes <= members &&
                      is_binary128(fields[i]) == is_binary128(fields[0]);
        if (fields[i].offset / bytes == members)
            members++;
    }
    homogeneous = homogeneous && out.size == uint64_t{members} * bytes;
    if (!arm64(rules) && out.size > 16 &&
        one_wide_vector(rules, fields, count, out)) {
        out = one_register(vector_class(out.size), out.size, out.align);
        return;
    }
    bool registers = members <= 4;
    if (!arm64(rules))
        registers = out.size <= 16;
    if (homogeneous && registers) {
        out.kind = Passing::Kind::Registers;
        out.pieces = static_cast<uint8_t>(members);
        for (uint32_t i = 0; i < members; i++) {
            out.classes[i] = vector_class(bytes);
            out.offsets[i] = static_cast<uint8_t>(i * bytes);
        }
        return;
    }
    if (out.size > 16) {
        out = PassingRules::in_memory({.size = out.size, .align = out.align},
                                      result);
        return;
    }
    /* AAPCS64 C.10, C.12: no homogeneous one, in general registers */
    if (arm64(rules))
        out = general_registers(out.size, out.align);
    else
        sysv_vector_eightbytes(fields, count, result, out);
}

/* SysV 3.2.3, 16 bytes with a long double, the fields in declaration order,
   which the merging depends on: INTEGER with X87 or X87UP is INTEGER, either
   with SSE is MEMORY.  X87 before INTEGER, padding in the integer's record, is
   in memory as an argument but in rax and rdx as a result ([impl.clang], GCC
   too).  False: in memory */
bool with_x87(const Field *fields, uint32_t count, bool result, Passing &out)
{
    enum class Merged : uint8_t { None, Integer, Sse, X87, Memory };
    std::array<Merged, 2> merged = {Merged::None, Merged::None};
    for (uint32_t i = 0; i < count; i++) {
        const Field &field = fields[i];
        Merged one = Merged::Integer;
        uint32_t bytes = field.vector;
        if (field.x87)
            bytes = 16;
        else if (!bytes)
            bytes = scalar_size(field.scalar);
        if (field.x87)
            one = Merged::X87;
        else if (field.vector || field.half || scalar_is_float(field.scalar))
            one = Merged::Sse;
        if (field.offset % bytes)
            return false;
        for (uint64_t at = field.offset / 8; at * 8 < field.offset + bytes;
             at++) {
            Merged &here = merged[at];
            if (here == Merged::None || here == one)
                here = one;
            else if (here != Merged::Memory &&
                     (here == Merged::Integer || one == Merged::Integer))
                here = Merged::Integer;
            else
                here = Merged::Memory;
        }
    }
    bool x87_first = merged[0] == Merged::X87 && merged[1] == Merged::Integer;
    if (merged[0] == Merged::Memory ||
        (merged[0] != merged[1] && !(result && x87_first)))
        return false;
    if (merged[1] == Merged::Integer)
        out = general_registers(out.size, out.align);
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

Passing PassingRules::variadic(const Passing &named) const
{
    if (target != vir::Target::A64Windows ||
        named.kind != Passing::Kind::Registers || !named.pieces)
        return named;
    if (named.size > 16)
        return in_memory({.size = named.size, .align = named.align}, false);
    uint32_t align = 8;
    if (named.align >= 16)
        align = 16;
    return general_registers(named.size, align);
}

Passing PassingRules::unnamed(const Passing &named)
{
    if (named.kind == Passing::Kind::Registers &&
        (named.classes[0] == vir::VirClassV256 ||
         named.classes[0] == vir::VirClassV512 || named.part_bytes))
        return in_memory({.size = named.size, .align = named.align}, false);
    return named;
}

Passing PassingRules::extended(Extended kind, bool result) const
{
    switch (kind) {
    case Extended::Half: {
        /* the low two bytes of a vector register */
        Passing out = one_register(vir::VirClassF32, 2, 2);
        out.stack_unit = 1;
        return out;
    }
    case Extended::Binary128:
        /* (Windows x64, as MinGW's GCC: by the address of a copy, a result through a pointer; long double too) */
        if (microsoft)
            return in_memory({.size = 16, .align = 16}, result);
        return one_register(vir::VirClassV128, 16, binary128_align);
    case Extended::X87: {
        /* SysV: class X87, a result in st(0) */
        if (!result || microsoft)
            return in_memory({.size = 16, .align = 16}, result);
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
    /* WebAssembly, as the C front end here (arch/wasm/codegen/abi.cpp): one
       of 16 bytes is one v128, any other in memory, which no other
       compiler defines */
    if (vir::target_is_wasm(target)) {
        out = in_memory(extent, result);
        if (of.size == 16) {
            out = one_register(vir::VirClassV128, of.size, of.align);
            out.simd = wasm_simd;
        }
        return true;
    }
    if (microsoft) {
        /* [impl.clang]: an argument is by the address of a copy, of 16-byte
           alignment at least, a result in xmm0, of a wider one see
           microsoft_vector(); one lane is passed as its scalar.  (clang splits a vector
           of __int128 and one of three integers into registers: the first
           not yet, the second in one integer register here) */
        if (of.lane == Lane::Bit || of.lane == Lane::Int128)
            return false;
        if (of.size < 16) {
            const bool is_integer = of.lane == Lane::Integer;
            if (!std::has_single_bit(of.size))
                return false;
            if (is_integer &&
                (of.lanes == 1 || !std::has_single_bit(of.lanes))) {
                out = one_register(vir::VirClassInt, of.size, of.align);
                return true;
            }
            out =
                one_register(of.size == 8 ? vir::VirClassF64 : vir::VirClassF32,
                             of.size, of.align);
            if (!result && of.lanes > 1)
                out = in_memory({.size = of.size, .align = 16}, false);
            return true;
        }
        microsoft_vector(*this, of, result, out);
        return true;
    }
    /* [impl.clang]: arm64 returns a <1 x i128> in x0 and x1 */
    if (arm64(*this) && result && of.size == 16 && of.lane == Lane::Int128) {
        out = general_registers(of.size, of.align);
        return true;
    }
    /* [impl.clang]: an argument of up to 32 bits is an i32: one general
       register, or on the stack a word, of Apple's 4 bytes whatever the
       vector's size */
    if (arm64(*this) && !result && of.size <= 4) {
        out = one_register(vir::VirClassInt, of.size, of.align);
        if (target == vir::Target::A64Darwin)
            out.stack_unit = 4;
        return true;
    }
    if (of.lane == Lane::Bit && (arm64(*this) || of.size > 8))
        return bits(of, result, out);
    if (arm64(*this) && of.size <= 4) {
        out = one_register(vir::VirClassInt, of.size, of.align);
        small_arm64_result(of, out);
        return true;
    }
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

/* [impl.clang] a vector of bool, as LLVM legalizes one of i1, but for the
   small ones above and SysV's of at most 64 lanes, which are passed as their
   bytes */
bool PassingRules::bits(const VectorShape &of, bool result, Passing &out) const
{
    const auto lanes = static_cast<uint8_t>(std::min(of.lanes, 255U));
    const Passing each = {.kind = Passing::Kind::Registers,
                          .pieces = lanes,
                          .classes = {vir::VirClassInt, vir::VirClassInt,
                                      vir::VirClassInt, vir::VirClassInt},
                          .size = of.size,
                          .align = of.align,
                          .bits = lanes};
    out = in_memory({.size = of.size, .align = of.align}, result);
    if (!arm64(*this)) {
        /* (LLVM's of more than 256 lanes in AVX's registers: not yet) */
        if (of.size > 32 && vector_bytes >= 32)
            return false;
        if (!result && lanes <= 128)
            out = each;
        return true;
    }
    if (!result) {
        if (lanes == 64 || lanes == 128)
            out = each;
        else if (of.size <= 16)
            out = one_register(vector_class(of.size), of.size, of.align);
        return true;
    }
    if (lanes > 8 && lanes != 16)
        return true;
    out = each;
    /* (a piece has a class, and no other has one) */
    for (uint32_t i = lanes; i < out.classes.size(); i++)
        out.classes[i] = vir::VirClassNone;
    if (lanes == 1) {
        out = one_register(vir::VirClassInt, of.size, of.align);
    } else if (lanes == 16) {
        out.pieces = 1;
        out.classes = {vir::VirClassV128};
        out.bit_bytes = 1;
    } else if (std::has_single_bit(lanes)) {
        out.pieces = 1;
        out.classes = {vir::VirClassF64};
        out.bit_bytes = static_cast<uint8_t>(8 / lanes);
    }
    return true;
}

bool PassingRules::atomic_vector(const VectorShape &of, bool result,
                                 Passing &out) const
{
    if (microsoft)
        return atomic_aggregate({.size = of.size, .align = of.align}, result,
                                out);
    /* [impl.clang]: on arm64 as LLVM passes the value: one of 8 or 16 bytes is
       in a vector register (others are in several, or in parts of one: not
       yet) */
    if (arm64(*this))
        return (of.size == 8 || of.size == 16) &&
               of.lane != VectorShape::Lane::Bit &&
               of.lane != VectorShape::Lane::Int128 && vector(of, result, out);
    /* (one of up to 4 bytes, of bits or of __int128: LLVM's own choice of
       registers: not yet) */
    if (of.size <= 4 || of.lane == VectorShape::Lane::Bit ||
        of.lane == VectorShape::Lane::Int128)
        return false;
    /* clang's class of the type is MEMORY, but it passes what is no
       aggregate as the value it is: as a vector is returned.  (As an
       argument not yet where LLVM differs once the registers run out: one of
       8 bytes takes 16 of the stack, one in several registers is split) */
    return vector(of, true, out) &&
           (result || (of.size > 8 && out.pieces <= 1));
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
    bool no_elements = false;
    uint32_t kept = 0;
    for (uint32_t i = 0; i < count; i++) {
        if (fields[i].no_elements)
            no_elements = arm64(*this);
        else
            fields[kept++] = fields[i];
    }
    count = kept;
    if (vir::target_is_wasm(target)) {
        /* the WebAssembly C ABI (clang's WebAssemblyABIInfo): an empty
           class is nothing, one whose only member is a scalar of its size
           is that scalar, any other is by the address of a copy (a result
           through a pointer) */
        if (!count) {
            out.kind = Passing::Kind::Registers;
            return true;
        }
        const Field &only = fields[0];
        if (count == 1 && !only.offset && only.vector == 16 && of.size == 16) {
            out = one_register(vir::VirClassV128, of.size, of.align);
            /* (a binary128, whose scalar is F64, is two i64) */
            out.simd = wasm_simd && only.scalar != Scalar::F64;
            return true;
        }
        if (count == 2 && only.wide_integer && !only.offset && of.size == 16) {
            out = general_registers(of.size, of.align);
            return true;
        }
        uint32_t bytes = scalar_size(only.scalar);
        if (only.scalar == Scalar::Ptr)
            bytes = pointer_bytes(target);
        if (count != 1 || only.vector || only.x87 || only.memory || only.half ||
            only.offset || bytes != of.size)
            return true;
        uint8_t piece = vir::VirClassInt;
        if (only.scalar == Scalar::F32)
            piece = vir::VirClassF32;
        else if (only.scalar == Scalar::F64)
            piece = vir::VirClassF64;
        out = one_register(piece, of.size, of.align);
        /* (an i32 for one of at most 4 bytes, as the scalar) */
        out.stack_unit = 1;
        return true;
    }
    /* (what in_memory found is the answer until a register is) */
    Passing memory = out;
    if (!count) {
        /* an empty class (clang's ABI lowering): a result is nothing on
           every target, an argument too on Apple's arm64 and SysV x86-64
           (no INTEGER or SSE eightbyte); AAPCS64 elsewhere passes it as
           one byte in a general register, as GCC does (one of size 0,
           [ext:gnu_zero_length_array]'s, nothing) */
        out.kind = Passing::Kind::Registers;
        if (!result && of.size &&
            (target == vir::Target::A64Linux ||
             target == vir::Target::A64Windows))
            out = one_register(vir::VirClassInt, of.size, of.align);
        return true;
    }
    bool vectors = false, x87 = false, unaligned = false;
    for (uint32_t i = 0; i < count; i++) {
        const Field &field = fields[i];
        if (field.memory)
            return true;
        vectors = vectors || field.vector;
        x87 = x87 || field.x87;
        if (field.vector || field.x87)
            continue;
        uint32_t bytes = scalar_size(field.scalar);
        unaligned = unaligned || field.offset % bytes;
        if (field.offset + bytes > of.size)
            return false;
    }
    if (x87) {
        /* SysV 3.2.3: nothing but one long double (or a union of them) is
           class X87 as it is */
        if (of.size == 16 && with_x87(fields, count, result, out) &&
            out.kind == memory.kind)
            out = extended(Extended::X87, result);
        return true;
    }
    std::sort(fields, fields + count, [](const Field &x, const Field &y) {
        return x.offset < y.offset;
    });
    if (vectors && no_elements)
        vectors = of.size > 16;
    else if (vectors)
        with_vectors(*this, fields, count, result, out);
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
    if (!vectors && !no_elements)
        h = homogeneous_class(fields, count, of.size);
    if (h) {
        uint32_t bytes = scalar_size(fields[0].scalar);
        out.kind = Passing::Kind::Registers;
        out.pieces = static_cast<uint8_t>(of.size / bytes);
        out.stack_unit = 1;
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
