#include <utility>
/* function-builder.cpp: VIR built directly from a front end's calls
   (include/codegen/gen.h) */
#include "common/softfloat.h"
#include <algorithm>
#include <array>
#include <bit>
#include <stdlib.h>
#include <string.h>

#include "codegen/gen.h"
#include "common/bytes.h"
#include "common/fail.h"
#include "common/record-stream.h"

import vir;

namespace codegen::gen
{

/* ---- scalars ---- */

uint32_t scalar_size(Scalar s)
{
    switch (s) {
    case Scalar::Bool:
    case Scalar::I8:
    case Scalar::U8:
        return 1;
    case Scalar::I16:
    case Scalar::U16:
        return 2;
    case Scalar::I32:
    case Scalar::U32:
    case Scalar::F32:
        return 4;
    case Scalar::I64:
    case Scalar::U64:
    case Scalar::F64:
    case Scalar::Ptr:
    case Scalar::Externref:
        return 8;
    }
    return 8;
}

bool scalar_is_signed(Scalar s)
{
    return s == Scalar::I8 || s == Scalar::I16 || s == Scalar::I32 ||
           s == Scalar::I64;
}

bool scalar_is_float(Scalar s)
{
    return s == Scalar::F32 || s == Scalar::F64;
}

vir::Type scalar_type(Scalar s)
{
    switch (s) {
    case Scalar::F32:
        return vir::Type::F32;
    case Scalar::F64:
        return vir::Type::F64;
    case Scalar::Ptr:
        return vir::Type::Ptr;
    case Scalar::Externref:
        return vir::Type::Externref;
    case Scalar::I64:
    case Scalar::U64:
        return vir::Type::I64;
    default:
        return vir::Type::I32;
    }
}

/* whether a scalar is in a signature as it is anywhere */
static bool is_its_piece(Scalar s)
{
    return scalar_is_float(s) || s == Scalar::Ptr || s == Scalar::Externref;
}

/* the type a scalar has as a register piece of a signature (9.1): VC_INT's
   is i64 or ptr */
static vir::Type piece_type(Scalar s)
{
    if (is_its_piece(s))
        return scalar_type(s);
    return vir::Type::I64;
}

static uint32_t log2_of(uint32_t n)
{
    return static_cast<uint32_t>(std::countr_zero(n));
}

/* ---- signatures (SPEC-vir.md 9) ---- */

void Signature::group(common::Owned<common::vector<uint32_t>> &out, Scalar s,
                      uint32_t flags)
{
    uint32_t piece = vir::VirClassInt;
    if (s == Scalar::F32)
        piece = vir::VirClassF32;
    else if (s == Scalar::F64)
        piece = vir::VirClassF64;
    else if (s == Scalar::Externref)
        piece = vir::VirClassExternref;
    out.push_back(vir::group_word0(vir::VirGroupReg, 1, piece, 0, 0, 0, flags));
    /* (the size and alignment its stack slot takes when the registers run
       out: Apple's arm64 packs scalars by them) */
    uint32_t size = scalar_size(s);
    out.push_back(vir::group_word1(size, log2_of(size)));
}

void Signature::group(common::Owned<common::vector<uint32_t>> &out,
                      const Passing &p, bool result, uint32_t flags)
{
    if (p.is_arguments() && !result) {
        for (uint32_t i = 0; i < p.pieces; i++)
            group(out, p.part_bytes ? Scalar::Ptr : Scalar::I32, flags);
        return;
    }
    switch (p.kind) {
    case Passing::Kind::Registers: {
        if (p.x87)
            flags |= vir::GROUP_X87;
        if (p.simd)
            flags |= vir::GROUP_SIMD;
        if (p.pieces == 1 && p.offsets[0])
            flags |= vir::GROUP_SECOND_WORD;
        out.push_back(vir::group_word0(vir::VirGroupReg, p.pieces, p.classes[0],
                                       p.classes[1], p.classes[2], p.classes[3],
                                       flags));
        /* (no pieces: an empty group, which has no size) */
        if (!p.pieces) {
            out.push_back(vir::group_word1(0, 0));
            return;
        }
        /* (a record on the stack takes whole words) */
        const uint64_t size = valign_up(p.size, p.stack_unit);
        out.push_back(
            vir::group_word1(static_cast<uint32_t>(size), log2_of(p.align)));
        return;
    }
    case Passing::Kind::Memory:
    case Passing::Kind::Result: {
        uint32_t kind = vir::VirGroupMem;
        if (result)
            kind = vir::VirGroupSret;
        if (p.scalable)
            flags |= vir::GROUP_SCALABLE;
        out.push_back(vir::group_word0(kind, 0, 0, 0, 0, 0, flags));
        out.push_back(
            vir::group_word1(static_cast<uint32_t>(p.size), log2_of(p.align)));
        return;
    }
    }
}

void Signature::result(Scalar s)
{
    common::Owned<common::vector<uint32_t>> words;
    group(words, s, 0);
    result_words = {words[0], words[1]};
    has_result = true;
    result_is_pointer = s == Scalar::Ptr;
}

void Signature::result(const Passing &p)
{
    common::Owned<common::vector<uint32_t>> words;
    group(words, p, true);
    result_words = {words[0], words[1]};
    has_result = true;
}

void Signature::parameter(const Passing &p, bool unnamed)
{
    uint32_t flags = 0;
    if (unnamed)
        flags = vir::GROUP_UNNAMED;
    group(argument_words, p, false, flags);
    /* (each of a vector's lanes may be a group) */
    groups = argument_words.size() / 2;
}

void Signature::parameter(Scalar s, bool unnamed)
{
    uint32_t flags = 0;
    if (unnamed)
        flags = vir::GROUP_UNNAMED;
    group(argument_words, s, flags);
    if (s == Scalar::Ptr)
        pointers.push_back(groups);
    groups++;
}

const uint32_t *Signature::words(uint32_t *count, uint32_t pointer_bytes)
{
    built.clear();
    built.push_back(vir::signature_header(groups, is_variadic));
    if (is_microsoft)
        built[0] |= vir::SIGNATURE_MS;
    if (preserves_none)
        built[0] |= vir::SIGNATURE_PRESERVE_NONE;
    if (has_result) {
        built.push_back(result_words[0]);
        built.push_back(result_words[1]);
    } else {
        built.push_back(vir::group_word0(vir::VirGroupNone, 0, 0, 0, 0, 0, 0));
        built.push_back(0);
    }
    for (unsigned int argument_word : argument_words)
        built.push_back(argument_word);
    if (pointer_bytes != 8) {
        const uint32_t size =
            vir::group_word1(pointer_bytes, log2_of(pointer_bytes));

        /* (after the header two words of the result, two a parameter) */
        if (has_result && result_is_pointer)
            built[2] = size;
        for (unsigned int parameter : pointers)
            built[4 + 2 * parameter] = size;
    }
    *count = built.size();
    return built.data();
}

uint32_t pointer_bytes(vir::Target target)
{
    if (target == vir::Target::Wasm32)
        return 4;
    return 8;
}

/* ---- the function ---- */

FunctionBuilder::FunctionBuilder(vir::Function *function, vir::Target target,
                                 uint32_t symbol, Signature &signature,
                                 bool windows, bool wraps, bool signals)
    : f(function)
{
    microsoft = windows;
    signed_wraps = wraps;
    comparisons_signal = signals;
    if (windows)
        signature.microsoft();
    x86_64 = target == vir::Target::X8664linux;
    parameters_extended = x86_64 && !signature.is_of_microsoft();
    aapcs_list = target == vir::Target::A64Linux;
    vir::function_begin(f, target, symbol, 0);
    if (signals)
        f->flags |= vir::VirFunctionFlagFenv;
    uint32_t n = 0;
    const uint32_t *w = signature.words(&n, pointer_bytes(target));
    f->signature = vir::extra_add(f, w, n);
    open_block();
}

void FunctionBuilder::variadic()
{
    f->flags |= vir::VirFunctionFlagVariadic;
}

void FunctionBuilder::start_list(Value list)
{
    emit<vir::Op::VaStart>(0, list);
}

Place FunctionBuilder::list_field(Value list, int64_t at, Scalar s)
{
    return {.address = offset(list, at), .scalar = s, .align = scalar_size(s)};
}

Value FunctionBuilder::align_up(Value pointer, uint32_t align)
{
    Value address = convert(pointer, Scalar::Ptr, Scalar::U64);
    Value less =
        binary(Binary::Sub, integer(vir::Type::I64, 0), address, false, false);
    return offset(pointer, binary(Binary::And, less,
                                  integer(vir::Type::I64, int64_t{align} - 1),
                                  false, false));
}

Value FunctionBuilder::next_argument(Value list, const Passing &p,
                                     bool microsoft_list)
{
    /* Windows x64's va_list is a pointer to the next eight-byte word, as
       Apple's arm64 (a class not in one register is there by address) */
    if (microsoft || microsoft_list)
        return next_argument_darwin(list, p);
    if (x86_64)
        return next_argument_x64(list, p);
    if (f->target == vir::Target::A64Darwin ||
        f->target == vir::Target::A64Windows)
        return next_argument_darwin(list, p);
    if (aapcs_list)
        return next_argument_a64(list, p);
    if (vir::target_is_wasm(f->target))
        return next_argument_wasm(list, p);
    return {};
}

/* WebAssembly, as clang's WebAssemblyABIInfo::EmitVAArg: the list points at
   the next argument in the caller's buffer, each in slots of 4 bytes at its
   own alignment when that is more; an aggregate that is not a single
   element is there as the address of a copy */
Value FunctionBuilder::next_argument_wasm(Value list, const Passing &p)
{
    bool reference = p.kind != Passing::Kind::Registers;
    if (!reference && !p.pieces)
        return slot(8, 8);
    uint64_t size = p.size;
    uint32_t align = p.align;
    if (reference) { /* an address */
        size = pointer_bytes(f->target);
        align = static_cast<uint32_t>(size);
    }
    Place next = {.address = list, .scalar = Scalar::Ptr, .align = 8};
    Value here = load(next);
    if (align > 4)
        here = align_up(here, align);
    store(next, offset(here, static_cast<int64_t>((size + 3) / 4 * 4)));
    if (reference)
        return load({.address = here, .scalar = Scalar::Ptr, .align = 8});
    return here;
}

/* the bytes of piece i of p */
static uint64_t list_piece_bytes(const Passing &p, uint32_t i)
{
    uint64_t room = 8;
    if (p.classes[i] == vir::VirClassV128)
        room = 16;
    else if (p.classes[i] == vir::VirClassF32)
        room = 4;
    uint64_t left = p.size - p.offsets[i];
    if (left < room)
        return left;
    return room;
}

/* AAPCS64 appendix B, va_arg(): __stack at 0, __gr_top 8, __vr_top 16,
   __gr_offs 24, __vr_offs 28 */
Value FunctionBuilder::next_argument_a64(Value list, const Passing &p)
{
    bool reference = p.kind != Passing::Kind::Registers;
    uint64_t size = p.size;
    if (reference)
        size = 8;
    /* (an ignored empty class takes nothing) */
    if (!reference && !p.pieces)
        return slot(8, 8);
    bool floating = !reference && p.classes[0] != vir::VirClassInt;
    bool pair = !reference && p.align == 16;
    auto words = static_cast<int64_t>((size + 7) / 8);
    int64_t field = 24, top = 8, bytes = words * 8;
    if (floating) {
        field = 28;
        top = 16;
        bytes = 16 * int64_t{p.pieces};
    }
    Place found = {.address = slot(8, 8), .scalar = Scalar::Ptr, .align = 8};
    Label registers = label(), room = label(), stack = label(), done = label();
    Place offs = list_field(list, field, Scalar::I32);
    Value at = load(offs);
    Value zero = integer(vir::Type::I32, 0);
    branch_if(compare(Compare::Ge, at, zero, true), stack, registers);
    place(registers);
    if (pair && !floating)
        at = binary(
            Binary::And,
            binary(Binary::Add, at, integer(vir::Type::I32, 15), false, false),
            integer(vir::Type::I32, -16), false, false);
    Value next =
        binary(Binary::Add, at, integer(vir::Type::I32, bytes), false, false);
    store(offs, next);
    branch_if(compare(Compare::Gt, next, zero, true), stack, room);
    place(room);
    auto first_operand_306 = load(list_field(list, top, Scalar::Ptr));
    auto second_operand_306 = convert(at, Scalar::I32, Scalar::I64);
    Value area = offset(first_operand_306, second_operand_306);
    if (floating) {
        /* each member of a homogeneous aggregate from its own register's
           16 bytes */
        Value whole = slot((size + 15) & ~uint64_t{15}, 16);
        for (uint32_t i = 0; i < p.pieces; i++) {
            Value to = offset(whole, int64_t{p.offsets[i]});
            Value from = offset(area, 16 * int64_t{i});
            copy(to, 1, from, 8, list_piece_bytes(p, i));
        }
        area = whole;
    }
    store(found, area);
    branch(done);
    place(stack);
    Place overflow = list_field(list, 0, Scalar::Ptr);
    Value here = load(overflow);
    if (pair)
        here = align_up(here, 16);
    store(overflow, offset(here, words * 8));
    store(found, here);
    branch(done);
    place(done);
    Value result = load(found);
    if (reference)
        result = load({.address = result, .scalar = Scalar::Ptr, .align = 8});
    return result;
}

/* Apple's arm64: the list points at the next argument on the stack, in
   whole words (16-byte aligned ones at 16); a large aggregate is there as
   the address of a copy */
Value FunctionBuilder::next_argument_darwin(Value list, const Passing &p)
{
    bool reference = p.kind != Passing::Kind::Registers;
    /* (an ignored empty class takes nothing) */
    if (!reference && !p.pieces)
        return slot(8, 8);
    uint64_t size = p.size;
    if (reference)
        size = 8;
    Place next = {.address = list, .scalar = Scalar::Ptr, .align = 8};
    Value here = load(next);
    if (!reference && p.align == 16)
        here = align_up(here, 16);
    store(next, offset(here, static_cast<int64_t>((size + 7) / 8 * 8)));
    if (reference)
        return load({.address = here, .scalar = Scalar::Ptr, .align = 8});
    return here;
}

/* gp_offset at 0, fp_offset 4, overflow_arg_area 8, reg_save_area 16 */
Value FunctionBuilder::next_argument_x64(Value list, const Passing &p)
{
    if (p.kind == Passing::Kind::Registers && !p.pieces)
        return slot(8, 8);
    Place found = {.address = slot(8, 8), .scalar = Scalar::Ptr, .align = 8};
    Label stack = label(), done = label();
    if (p.kind == Passing::Kind::Registers) {
        int64_t general = 0, vectors = 0;
        for (uint32_t i = 0; i < p.pieces; i++) {
            if (p.classes[i] == vir::VirClassInt)
                general++;
            else
                vectors++;
        }
        Place gp = list_field(list, 0, Scalar::U32);
        Place fp = list_field(list, 4, Scalar::U32);
        if (general) {
            Label enough = label();
            Value limit = integer(vir::Type::I32, 48 - 8 * general);
            branch_if(compare(Compare::Gt, load(gp), limit, false), stack,
                      enough);
            place(enough);
        }
        if (vectors) {
            Label enough = label();
            Value limit = integer(vir::Type::I32, 176 - 16 * vectors);
            branch_if(compare(Compare::Gt, load(fp), limit, false), stack,
                      enough);
            place(enough);
        }
        Value area = load(list_field(list, 16, Scalar::Ptr));
        Value whole = slot((p.size + 15) & ~uint64_t{15}, 16);
        for (uint32_t i = 0; i < p.pieces; i++) {
            Place cursor = fp;
            int64_t step = 16;
            if (p.classes[i] == vir::VirClassInt) {
                cursor = gp;
                step = 8;
            }
            Value at = load(cursor);
            auto first_operand_398 = offset(whole, int64_t{p.offsets[i]});
            auto second_operand_398 =
                offset(area, convert(at, Scalar::U32, Scalar::I64));
            auto third_operand_398 = list_piece_bytes(p, i);
            copy(first_operand_398, 1, second_operand_398, 8,
                 third_operand_398);
            store(cursor, binary(Binary::Add, at, integer(vir::Type::I32, step),
                                 false, false));
        }
        store(found, whole);
        branch(done);
    } else {
        branch(stack);
    }
    place(stack);
    Place overflow = list_field(list, 8, Scalar::Ptr);
    Value here = load(overflow);
    if (p.align > 8)
        here = align_up(here, p.align);
    store(overflow,
          offset(here, static_cast<int64_t>((p.size + 7) & ~uint64_t{7})));
    store(found, here);
    branch(done);
    place(done);
    return load(found);
}

Value FunctionBuilder::is_known(Value a)
{
    if (is_constant(a) && a.type != vir::Type::Ptr)
        return integer(vir::Type::I32, 1);
    return emit<vir::Op::Isconst>(0, a);
}

Value FunctionBuilder::object_size(Value address, bool least)
{
    return emit<vir::Op::Objsize>(0, address,
                                  least ? vir::OBJECT_SIZE_LEAST : 0);
}

Value FunctionBuilder::bits(vir::Op op, Value a, uint16_t flags)
{
    if (const auto known =
            folded({.op = op, .type = a.type, .flags = flags, .a = a.id}))
        return *known;
    return emit_of<vir::Op::Clz, vir::Op::Ctz, vir::Op::Popcnt, vir::Op::Bswap>(
        op, a.type, flags, a);
}

/* x o y (o: Add, Sub or Mul; x and y as i64) in infinite precision,
   `stored` its low bits (i64); whether type `to` does not hold it */
Value FunctionBuilder::mixed_overflow(Binary o, Signed x, Signed y, Scalar to,
                                      Value &stored)
{
    auto op = [&](Binary what, Value l, Value m) {
        return binary(what, l, m, false, false);
    };
    auto word = [&](uint64_t v) {
        return integer(vir::Type::I64, static_cast<int64_t>(v));
    };
    Value zero = word(0);
    auto wide = [&](Value flag) {
        return convert(flag, Scalar::U32, Scalar::I64);
    };
    auto below = [&](Value l, Value m) {
        return wide(compare(Compare::Lt, l, m, false));
    };
    auto differs = [&](Value l, Value m) {
        return wide(compare(Compare::Ne, l, m, false));
    };
    /* v, negated if negative (0 or 1) */
    auto negated = [&](Value v, Value negative) {
        Value m = op(Binary::Sub, zero, negative);
        return op(Binary::Sub, op(Binary::Xor, v, m), m);
    };
    auto sign = [&](const Signed &v) {
        if (!v.is_signed)
            return zero;
        return wide(compare(Compare::Lt, v.value, zero, true));
    };
    Value xs = sign(x), ys = sign(y);
    Value xm = negated(x.value, xs), ym = negated(y.value, ys);
    if (o == Binary::Sub)
        ys = op(Binary::Xor, ys, word(1));
    Value magnitude, negative, over;
    if (o == Binary::Mul) {
        magnitude = op(Binary::Mul, xm, ym);
        negative = op(Binary::Xor, xs, ys);
        over = differs(multiply_high(xm, ym, false), zero);
    } else {
        Value apart = op(Binary::Xor, xs, ys);
        Value sum = op(Binary::Add, xm, ym);
        Value less = below(xm, ym);
        Value difference = negated(op(Binary::Sub, xm, ym), less);
        Value m = op(Binary::Sub, zero, apart);
        magnitude = op(Binary::Xor, sum,
                       op(Binary::And, op(Binary::Xor, sum, difference), m));
        /* of opposite signs: that of the larger */
        negative = op(Binary::Xor, xs, op(Binary::And, apart, less));
        Value wrapped = below(sum, xm);
        Value same_signs = op(Binary::Xor, apart, word(1));
        over = op(Binary::And, wrapped, same_signs);
    }
    stored = negated(magnitude, negative);
    uint32_t bits = scalar_size(to) * 8;
    uint64_t largest = ~uint64_t{0} >> (64 - bits);
    Value out_of_range;
    if (scalar_is_signed(to)) {
        largest >>= 1;
        out_of_range =
            below(op(Binary::Add, word(largest), negative), magnitude);
    } else {
        Value too_big = below(word(largest), magnitude);
        Value nonzero = differs(magnitude, zero);
        Value negative_nonzero = op(Binary::And, negative, nonzero);
        out_of_range = op(Binary::Or, too_big, negative_nonzero);
    }
    over = op(Binary::Or, over, out_of_range);
    return convert(over, Scalar::I64, Scalar::U32);
}

Value FunctionBuilder::absolute(Value a)
{
    return emit_of<vir::Op::Fabs>(vir::Op::Fabs, a.type, 0, a);
}

Value FunctionBuilder::atomic_load(const Place &p)
{
    vir::Type t = scalar_type(p.scalar);
    uint16_t flags = memory_flags(p);
    if (p.order == MemoryOrder::Relaxed)
        flags |= vir::VirInsnFlagRelaxed;
    return emit<vir::Op::Aload>(t, flags, p.address);
}

void FunctionBuilder::atomic_store(const Place &p, Value v)
{
    uint16_t flags = memory_flags(p);
    if (p.order == MemoryOrder::Relaxed)
        flags |= vir::VirInsnFlagRelaxed;
    else if (p.order == MemoryOrder::Release)
        flags |= vir::VirInsnFlagRelease;
    emit<vir::Op::Astore>(flags, p.address, v);
}

Value FunctionBuilder::atomic_exchange(const Place &p, Value v)
{
    return emit<vir::Op::Axchg>(v.type, memory_flags(p), p.address, v);
}

Value FunctionBuilder::atomic_add(const Place &p, Value v)
{
    return emit<vir::Op::Axadd>(v.type, memory_flags(p), p.address, v);
}

Value FunctionBuilder::atomic_compare_exchange(const Place &p, Value expected,
                                               Value desired)
{
    return emit<vir::Op::Acas>(expected.type, memory_flags(p), p.address,
                               expected, desired);
}

Value FunctionBuilder::multiply_high(Value a, Value b, bool is_signed)
{
    vir::Op op = vir::Op::Umulhi;
    if (is_signed)
        op = vir::Op::Smulhi;
    return emit_of<vir::Op::Umulhi, vir::Op::Smulhi>(op, vir::Type::I64, 0, a,
                                                     b);
}

Value FunctionBuilder::bitcast(Value a, vir::Type to)
{
    if (a.type == to)
        return a;
    return emit<vir::Op::Bitcast>(to, 0, a);
}

Value FunctionBuilder::x87(vir::Type t, Value a, Value b, uint32_t code)
{
    return emit<vir::Op::X87>(t, 0, a, b, code);
}

Value FunctionBuilder::half_extend(Value a, vir::Type to)
{
    return emit<vir::Op::Hext>(to, 0, a);
}

Value FunctionBuilder::half_round(Value a)
{
    return emit<vir::Op::Htrunc>(0, a);
}

void FunctionBuilder::fence()
{
    emit<vir::Op::Afence>(0);
}

void FunctionBuilder::barrier(vir::BarrierKind kind)
{
    emit<vir::Op::Barrier>(static_cast<uint16_t>(kind));
}

Value FunctionBuilder::frame_address(uint32_t level)
{
    return emit<vir::Op::Frameaddr>(0, level);
}

Value FunctionBuilder::jump_frame()
{
    if (f->target == vir::Target::A64Windows)
        return frame_address(vir::frame_level_entry);
    return frame_address(0);
}

Value FunctionBuilder::return_address(uint32_t level)
{
    return emit<vir::Op::Retaddr>(0, level);
}

void FunctionBuilder::open_block()
{
    vir::block_add(f, 0);
    terminated = false;
}

void FunctionBuilder::terminate(Value branch)
{
    terminators.push_back(branch.id);
    terminated = true;
}

Value FunctionBuilder::parameter(uint32_t g, Scalar s)
{
    vir::Type t = piece_type(s);
    uint16_t flags = 0;
    /* (x86-64 System V does not say so, but GCC's and clang's callers extend, and clang's callees
       read it; Microsoft's callers do not) */
    if (parameters_extended && scalar_size(s) < 4) {
        flags = static_cast<uint16_t>(scalar_size(s));
        if (scalar_is_signed(s))
            flags |= vir::VirInsnFlagMs;
    }
    return emit<vir::Op::Param>(t, flags, g, 0, 0);
}

/* a scalar from its signature piece (an integer in a whole register) */
Value FunctionBuilder::to_piece(Value v, Scalar s)
{
    if (is_its_piece(s))
        return v;
    /* (a 4-byte integer's upper half is unspecified in an argument or result, as clang
       leaves it: zero-extended, which a 32-bit operation already did; narrower ones are
       extended to 32 bits by their signedness, which callers rely on) */
    if (scalar_size(s) == 4)
        return convert(v, Scalar::U32, Scalar::U64);
    Scalar wide = Scalar::U64;
    if (scalar_is_signed(s))
        wide = Scalar::I64;
    return convert(v, s, wide);
}

Value FunctionBuilder::from_piece(Value v, Scalar s)
{
    if (is_its_piece(s))
        return v;
    return convert(v, Scalar::I64, s);
}

void FunctionBuilder::location(uint32_t at)
{
    /* (what came before the first is the function's own, which 0 says) */
    if (!f->location_count && at)
        f->locations[f->location_count++] = {.first = 0, .source_location = 0};
    vir::location_add(f, at);
}

void FunctionBuilder::describe(Value slot, uint32_t symbol, bool keep,
                               bool indirect)
{
    vir::Insn address = f->insns[slot.id];
    if (address.op != vir::Op::Slotaddr)
        return;
    if (keep)
        f->slot[address.a].flags |= vir::VirSlotFlagPinned;
    if (!symbol)
        return;
    vir::DebugValue *record = vir::debug_value_add(f, symbol, 0);
    if (!record)
        return;
    address.flags = vir::VIR_DEBUG_VALUE_MEMORY;
    address.b = static_cast<uint32_t>(indirect);
    address.c = 0;
    record->constant = address;
}

void FunctionBuilder::describe_value(Value value, uint32_t symbol)
{
    vir::debug_value_add(f, symbol, value.id);
}

void FunctionBuilder::describe_end(uint32_t symbol)
{
    vir::debug_value_add(f, symbol, 0);
}

Value FunctionBuilder::slot(uint64_t size, uint32_t align, int64_t hint,
                            uint32_t flags)
{
    uint32_t s = vir::slot_add(f, size, align, flags, hint);
    if (on_stack)
        stack_slots.push_back(s);
    return {vir::constant_add(f, vir::Op::Slotaddr, vir::Type::Ptr, s, 0, 0),
            vir::Type::Ptr};
}

Value FunctionBuilder::stack_allocate(Value bytes)
{
    uint64_t known = 0;
    /* (in the block that the function begins with, one of a size known is an object of the frame, as LLVM's: where the
       function is inlined, of the caller's, once for all the calls of a loop) */
    if (f->block_count == 1 && !terminated && constant_bits(bytes, known) &&
        known <= STATIC_ALLOCATION_MAX)
        return slot(std::max<uint64_t>(known, 1), 16);
    return emit<vir::Op::Alloca>(0, bytes);
}

Value FunctionBuilder::inline_assembly(uint32_t statement,
                                       const uint32_t *words, uint32_t count,
                                       vir::Type t)
{
    uint32_t list = vir::extra_add(f, words, count);
    return emit<vir::Op::Asm>(t, 0, vir::AsmTemplate{statement},
                              vir::Extra{list});
}

void FunctionBuilder::stencil(uint32_t code, Value block, uint32_t constants)
{
    /* rdi in (register 7), and an immediate (kind 1, no register); every
       caller-saved register clobbered */
    constexpr uint32_t rdi = 7;
    constexpr uint32_t immediate = 1U << 16 | 0xffU << 8 | 1;
    constexpr uint32_t caller_saved = 0x0fc7;
    const Value key = integer(vir::Type::I64, constants);
    std::array<uint32_t, 8> words = {
        0, 2, rdi << 8, block.id, immediate, key.id, caller_saved, UINT32_MAX};
    /* (VIR_ASM_STENCIL: code is not an asm statement's number) */
    inline_assembly(1U << 31 | code, words.data(), words.size(),
                    vir::Type::Void);
}

Value FunctionBuilder::function_test(Value pointer, uint32_t type)
{
    /* (one register out, one in, each of kind 0, and nothing clobbered) */
    const std::array<uint32_t, 7> words = {1, 1, 0, 0, pointer.id, 0, 0};
    return inline_assembly(1U << 31 | type, words.data(), words.size(),
                           vir::Type::I32);
}

Value FunctionBuilder::asm_result(Value statement, vir::Type t, uint32_t k)
{
    return emit<vir::Op::Proj>(t, 0, statement, k);
}

void FunctionBuilder::inline_assembly_goto(uint32_t statement,
                                           const uint32_t *words,
                                           uint32_t count, const Label *targets,
                                           uint32_t target_count)
{
    uint32_t list = vir::extra_add(f, words, count);
    uint32_t labels = target_count - 1;
    uint32_t at = vir::extra_add(f, &labels, 1);
    for (uint32_t i = 0; i < target_count; i++)
        vir::extra_add(f, &targets[i].id, 1);
    terminate(emit<vir::Op::Asmgoto>(vir::Type::Void, 0,
                                     vir::AsmTemplate{statement},
                                     vir::Extra{list}, vir::Extra{at}));
}

Value FunctionBuilder::stack_save()
{
    return emit<vir::Op::Stacksave>(0);
}

Value FunctionBuilder::set_jump(Value buffer)
{
    returns_again = true;
    return emit<vir::Op::Setjmp>(0, buffer);
}

void FunctionBuilder::long_jump(Value buffer)
{
    emit<vir::Op::Longjmp>(0, buffer);
    terminated = true;
}

void FunctionBuilder::stack_restore(Value saved)
{
    emit<vir::Op::Stackrestore>(0, saved);
}

Value FunctionBuilder::integer(vir::Type t, int64_t value)
{
    auto bits = static_cast<uint64_t>(value);
    if (t == vir::Type::I32)
        bits = static_cast<uint32_t>(value);
    return {vir::constant_add(f, vir::Op::Iconst, t, 0,
                              static_cast<uint32_t>(bits),
                              static_cast<uint32_t>(bits >> 32)),
            t};
}

Value FunctionBuilder::floating(vir::Type t, double value)
{
    auto bits = std::bit_cast<uint64_t>(value);
    if (t == vir::Type::F32)
        bits = common::float_of_kept(bits);
    return {vir::constant_add(f, vir::Op::Fconst, t, 0,
                              static_cast<uint32_t>(bits),
                              static_cast<uint32_t>(bits >> 32)),
            t};
}

Value FunctionBuilder::symbol_address(uint32_t symbol)
{
    return {
        vir::constant_add(f, vir::Op::Symaddr, vir::Type::Ptr, symbol, 0, 0),
        vir::Type::Ptr};
}

/* the tag of an access to the place: a volatile one has none (SPEC-vir.md 7.2) */
static uint32_t tag_of_access(const Place &p)
{
    if (p.is_volatile)
        return static_cast<uint32_t>(AliasTag::Anything);
    return static_cast<uint32_t>(p.tag);
}

uint16_t FunctionBuilder::memory_flags(const Place &p) const
{
    uint32_t size = scalar_size(p.scalar);
    if (p.scalar == Scalar::Ptr)
        size = pointer_bytes(f->target);
    uint32_t flags = log2_of(size) | log2_of(p.align) << 4;
    if (p.is_volatile)
        flags |= vir::VirInsnFlagVol;
    return static_cast<uint16_t>(flags);
}

namespace
{

Scalar unit_scalar(uint32_t bytes)
{
    switch (bytes) {
    case 1:
        return Scalar::U8;
    case 2:
        return Scalar::U16;
    case 4:
        return Scalar::U32;
    default:
        return Scalar::U64;
    }
}

} // namespace

/* the largest piece of 1, 2 or 4 bytes (8: the whole) of a bit-field's unit
   from byte done on */
Place FunctionBuilder::unit_piece(const Place &p, uint32_t done)
{
    uint32_t bytes = 8;
    while (bytes > p.unit - done)
        bytes /= 2;
    Place piece = p;
    if (done)
        piece.address = offset(p.address, static_cast<int64_t>(done));
    piece.scalar = unit_scalar(bytes);
    piece.width = 0;
    piece.tag = AliasTag::Anything;
    return piece;
}

/* the scalar of the most bytes, at most `left`, that one access reads */
static Scalar piece_of(uint32_t left)
{
    if (left >= 8)
        return Scalar::U64;
    if (left >= 4)
        return Scalar::U32;
    if (left >= 2)
        return Scalar::U16;
    return Scalar::U8;
}

/* bits as an integer of 64: the bytes that hold them, which may be nine at any
   address and no others, joined */
Value FunctionBuilder::load_bits(Value at, BitSpan bits, bool is_volatile)
{
    auto word = [this](uint64_t value) {
        return integer(vir::Type::I64, static_cast<int64_t>(value));
    };
    uint32_t bytes = (bits.shift + bits.width + 7) / 8;
    Value joined = word(0);
    for (uint32_t from = 0; from < bytes;) {
        Scalar scalar = piece_of(bytes - from);
        Value piece = convert(load({.address = offset(at, from),
                                    .scalar = scalar,
                                    .align = 1,
                                    .is_volatile = is_volatile}),
                              scalar, Scalar::U64);
        if (from == 0 && bits.shift)
            piece = binary(Binary::Shr, piece, word(bits.shift), false, false);
        if (from)
            piece = binary(Binary::Shl, piece, word(from * 8 - bits.shift),
                           false, false);
        joined = binary(Binary::Or, joined, piece, false, false);
        from += scalar_size(scalar);
    }
    if (uint32_t above = 64 - bits.width) {
        joined = binary(Binary::Shl, joined, word(above), false, false);
        joined =
            binary(Binary::Shr, joined, word(above), bits.is_signed, false);
    }
    return joined;
}

void FunctionBuilder::store_bits(Value at, BitSpan bits, Value value,
                                 bool is_volatile)
{
    auto word = [this](uint64_t number) {
        return integer(vir::Type::I64, static_cast<int64_t>(number));
    };
    uint32_t bytes = (bits.shift + bits.width + 7) / 8;
    uint64_t ones = ~uint64_t{0} >> (64 - bits.width);
    Value given = binary(Binary::And, value, word(ones), false, false);
    for (uint32_t from = 0; from < bytes;) {
        Scalar scalar = piece_of(bytes - from);
        uint64_t whole = ~uint64_t{0} >> (64 - scalar_size(scalar) * 8);
        uint64_t held = ones;
        Value piece = given;
        if (from == 0) {
            held <<= bits.shift;
            if (bits.shift)
                piece =
                    binary(Binary::Shl, piece, word(bits.shift), false, false);
        } else {
            uint32_t below = from * 8 - bits.shift;
            held >>= below;
            piece = binary(Binary::Shr, piece, word(below), false, false);
        }
        held &= whole;
        const Place access = {.address = offset(at, from),
                              .scalar = scalar,
                              .align = 1,
                              .is_volatile = is_volatile};
        if (held != whole) {
            Value old = convert(load(access), scalar, Scalar::U64);
            old = binary(Binary::And, old, word(whole & ~held), false, false);
            piece = binary(Binary::And, piece, word(held), false, false);
            piece = binary(Binary::Or, piece, old, false, false);
        }
        store(access, convert(piece, Scalar::U64, scalar));
        from += scalar_size(scalar);
    }
}

Value FunctionBuilder::load(const Place &p)
{
    if (p.width && !p.unit)
        return convert(load_bits(p.address,
                                 {.shift = p.shift,
                                  .width = p.width,
                                  .is_signed = scalar_is_signed(p.scalar)},
                                 p.is_volatile),
                       Scalar::U64, p.scalar);
    if (p.width) {
        /* the bits shifted to the top, then down, extended as the
           field's type says */
        Value bits;
        /* (3, 5, 6 or 7 bytes: pieces of 4, 2 and 1) */
        for (uint32_t done = 0; done < p.unit;) {
            Place piece = unit_piece(p, done);
            Value part = convert(load(piece), piece.scalar, Scalar::U64);
            if (done)
                bits = binary(Binary::Or, bits,
                              binary(Binary::Shl, part,
                                     integer(vir::Type::I64, 8 * done), false,
                                     false),
                              false, false);
            else
                bits = part;
            done += scalar_size(piece.scalar);
        }
        bool is_signed = scalar_is_signed(p.scalar);
        /* (one bit is then a test, and a field compared with a number a mask) */
        if (!is_signed && p.width < 64) {
            const auto mask =
                static_cast<int64_t>((uint64_t{1} << p.width) - 1);
            const Value low =
                binary(Binary::Shr, bits, integer(vir::Type::I64, p.shift),
                       false, false);
            return convert(binary(Binary::And, low,
                                  integer(vir::Type::I64, mask), false, false),
                           Scalar::U64, p.scalar);
        }
        Value top = binary(Binary::Shl, bits,
                           integer(vir::Type::I64, 64 - p.shift - p.width),
                           false, false);
        Value down =
            binary(Binary::Shr, top, integer(vir::Type::I64, 64 - p.width),
                   is_signed, false);
        Scalar wide = Scalar::U64;
        if (is_signed)
            wide = Scalar::I64;
        return convert(down, wide, p.scalar);
    }
    uint32_t flags = memory_flags(p);
    vir::Type t = scalar_type(p.scalar);
    /* (an integer narrower than its value's 32 bits is loaded into an i64, extended
       as its type says, then truncated) */
    if (!scalar_is_float(p.scalar) && p.scalar != Scalar::Ptr &&
        scalar_size(p.scalar) < 4) {
        if (scalar_is_signed(p.scalar))
            flags |= vir::VirInsnFlagMs;
        /* ([basic.fundamental]/10: a bool is false or true) */
        vir::LoadFacts facts;
        if (p.scalar == Scalar::Bool && !p.is_volatile)
            facts.bits = 1;
        Value wide =
            emit<vir::Op::Load>(vir::Type::I64, flags, p.address,
                                tag_of_access(p), vir::load_operand(facts));
        return emit<vir::Op::Trunc>(0, wide);
    }
    return emit<vir::Op::Load>(t, flags, p.address, tag_of_access(p), 0);
}

/* a vector access's width field is its lane's size (SPEC-vir.md 7.5.1) */
static uint16_t vector_flags(vir::Type t, uint32_t align)
{
    uint32_t lane = 4;
    if (t == vir::Type::I64x2 || t == vir::Type::F64x2 ||
        t == vir::Type::I64x4 || t == vir::Type::I64x8)
        lane = 8;
    else if (t == vir::Type::I16x8)
        lane = 2;
    return static_cast<uint16_t>(log2_of(lane) | log2_of(align) << 4);
}

Value FunctionBuilder::load_vector(Value address, vir::Type t, uint32_t align)
{
    return emit<vir::Op::Load>(t, vector_flags(t, align), address, 0, 0);
}

void FunctionBuilder::store_vector(Value address, Value v, uint32_t align)
{
    emit<vir::Op::Store>(vector_flags(v.type, align), address, v, 0);
}

Value FunctionBuilder::x86(vir::Type t, Value a, Value b, uint32_t code)
{
    return emit<vir::Op::X86>(t, 0, a, b, code);
}

Value FunctionBuilder::wasm(vir::Type t, Value x, Value y, uint32_t code)
{
    return emit<vir::Op::Wasm>(t, 0, x, y, code);
}

Value FunctionBuilder::neon(vir::Type t, Value x, Value y, uint32_t word)
{
    return emit<vir::Op::Neon>(t, 0, x, y, word);
}

Value FunctionBuilder::wasm_effect(vir::Type t, Value x, Value y, Value z,
                                   uint32_t row)
{
    return emit<vir::Op::Wasmeffect>(t, row, x, y, z);
}

Value FunctionBuilder::shuffle_bytes(vir::Type t, Value x, Value y,
                                     const std::array<uint8_t, 16> &choices)
{
    std::array<uint32_t, 4> words{};
    for (uint32_t k = 0; k < 16; k++)
        words[k / 4] |= uint32_t{choices[k]} << 8 * (k % 4);
    return emit<vir::Op::Vshuffle>(t, 0, x, y,
                                   vir::extra_add(f, words.data(), 4));
}

Value FunctionBuilder::x86_dot(vir::Type t, uint32_t flag, Value a, Value b,
                               Value c)
{
    return emit<vir::Op::X86Dot>(t, flag, a, b, c);
}

Value FunctionBuilder::x86_gather(vir::Type t, uint32_t flags, Value indices,
                                  Value base, Value source, Value mask)
{
    if (!mask)
        return emit<vir::Op::X86Gather>(t, flags, indices, base);
    Value lanes = emit<vir::Op::X86GatherMask>(t, flags, indices, base, mask);
    uint32_t blend = vir::VirInsnFlagDotBlend;
    if (flags & vir::VirInsnFlagGatherQwords)
        blend = vir::VirInsnFlagDotBlendPd;
    return x86_dot(t, blend, source, lanes, mask);
}

Value FunctionBuilder::x86_mask_load(uint32_t flags, Value address,
                                     Value others, Value mask)
{
    return emit<vir::Op::X86MaskLoad>(others.type, flags, address, others,
                                      mask);
}

void FunctionBuilder::x86_mask_store(uint32_t flags, Value address, Value v,
                                     Value mask)
{
    emit<vir::Op::X86MaskStore>(flags, address, v, mask);
}

FunctionBuilder::Words FunctionBuilder::shift_words(bool left, bool is_signed,
                                                    Words x, Value count)
{
    auto word = [&](uint64_t value) {
        return integer(vir::Type::I64, static_cast<int64_t>(value));
    };
    auto op = [&](Binary o, Value l, Value r) {
        return binary(o, l, r, false, false);
    };
    auto right = [&](Value v, Value n) {
        return binary(Binary::Shr, v, n, is_signed, false);
    };
    uint64_t known = 0;
    if (constant_bits(count, known)) {
        const uint64_t n = known & 63;
        if (known & 64) { /* (one word becomes the other) */
            Value filled = word(0);
            if (is_signed && !left)
                filled = right(x.high, word(63));
            Value moved = x.high;
            if (left)
                moved = x.low;
            if (n && left)
                moved = op(Binary::Shl, moved, word(n));
            else if (n)
                moved = right(moved, word(n));
            if (left)
                return {.low = filled, .high = moved};
            return {.low = moved, .high = filled};
        }
        if (!n)
            return x;
        if (left)
            return {.low = op(Binary::Shl, x.low, word(n)),
                    .high = op(Binary::Or, op(Binary::Shl, x.high, word(n)),
                               op(Binary::Shr, x.low, word(64 - n)))};
        return {.low = op(Binary::Or, op(Binary::Shr, x.low, word(n)),
                          op(Binary::Shl, x.high, word(64 - n))),
                .high = right(x.high, word(n))};
    }
    Value by = convert(count, Scalar::I32, Scalar::U64);
    Value within = op(Binary::And, by, word(63));
    Value whole =
        compare(Compare::Ne, op(Binary::And, by, word(64)), word(0), false);
    Value rest = op(Binary::Sub, word(63), within);
    /* (all ones when whole) */
    Value mask =
        op(Binary::Sub, word(0), convert(whole, Scalar::U32, Scalar::U64));
    auto choose = [&](Value set, Value otherwise) {
        return op(Binary::Or, op(Binary::And, set, mask),
                  op(Binary::And, otherwise,
                     op(Binary::Xor, mask, word(UINT64_MAX))));
    };
    if (left) {
        Value carried = op(Binary::Shr, op(Binary::Shr, x.low, word(1)), rest);
        Value shifted = op(Binary::Shl, x.low, within);
        Value upper = op(Binary::Or, op(Binary::Shl, x.high, within), carried);
        return {.low = choose(word(0), shifted),
                .high = choose(shifted, upper)};
    }
    Value carried = op(Binary::Shl, op(Binary::Shl, x.high, word(1)), rest);
    Value shifted = right(x.high, within);
    Value lower = op(Binary::Or, op(Binary::Shr, x.low, within), carried);
    Value filled = word(0);
    if (is_signed)
        filled = right(x.high, word(63));
    return {.low = choose(shifted, lower), .high = choose(filled, shifted)};
}

bool FunctionBuilder::is_constant(Value v) const
{
    /* constant_count is 0 until canon: ask the defining instruction */
    return v.id < f->insn_count && vir::opcode_is_constant(f->insns[v.id].op);
}

bool FunctionBuilder::constant_bits(Value v, uint64_t &bits) const
{
    if (v.id >= f->insn_count)
        return false;
    const vir::Insn &in = f->insns[v.id];
    if (in.op == vir::Op::Fconst &&
        (in.type == vir::Type::F32 || in.type == vir::Type::F64)) {
        bits = in.b;
        if (in.type == vir::Type::F64)
            bits |= uint64_t{in.c} << 32;
        return true;
    }
    if (in.op != vir::Op::Iconst)
        return false;
    bits = static_cast<uint64_t>(int64_t{static_cast<int32_t>(in.b)});
    if (in.type == vir::Type::I64)
        bits = uint64_t{in.b} | uint64_t{in.c} << 32;
    return true;
}

Value FunctionBuilder::extract_lane(vir::Type t, Value vec, uint32_t lane)
{
    return emit<vir::Op::Vextract>(t, 0, vec, lane);
}

Value FunctionBuilder::bit_select(vir::Type t, Value mask, Value x, Value y)
{
    return emit<vir::Op::Vbitsel>(t, 0, mask, x, y);
}

Value FunctionBuilder::splat(Value v)
{
    return emit<vir::Op::Vsplat>(vir::Type::I64x2, 0, v);
}

Value FunctionBuilder::splat_lanes(vir::Type t, Value v)
{
    return emit<vir::Op::Vsplat>(t, 0, v);
}

Value FunctionBuilder::vector_constant(vir::Type t, const uint32_t *words)
{
    return emit<vir::Op::Vconst>(
        t, 0, vir::extra_add(f, words, vir::type_size(t) / 4));
}

Value FunctionBuilder::insert_lane(vir::Type t, Value vec, Value v,
                                   uint32_t lane)
{
    return emit<vir::Op::Vinsert>(t, 0, vec, v, lane);
}

Value FunctionBuilder::low_lane(Value v)
{
    Value zero =
        emit<vir::Op::Vsplat>(vir::Type::I32x4, 0, integer(vir::Type::I32, 0));
    return emit<vir::Op::Vinsert>(vir::Type::I32x4, 0, zero, v, 0);
}

void FunctionBuilder::store(const Place &p, Value v)
{
    if (p.width && !p.unit) {
        store_bits(p.address, {.shift = p.shift, .width = p.width},
                   convert(v, p.scalar, Scalar::U64), p.is_volatile);
        return;
    }
    if (p.width) {
        uint64_t ones = ~uint64_t{0} >> (64 - p.width);
        uint64_t mask = ones << p.shift;
        Value moved = binary(Binary::Shl, convert(v, p.scalar, Scalar::U64),
                             integer(vir::Type::I64, p.shift), false, false);
        Value added = binary(
            Binary::And, moved,
            integer(vir::Type::I64, static_cast<int64_t>(mask)), false, false);
        for (uint32_t done = 0; done < p.unit;) {
            Place piece = unit_piece(p, done);
            uint32_t at = 8 * done;
            done += scalar_size(piece.scalar);
            /* (a field that is all of the piece is not read) */
            uint64_t whole =
                ~uint64_t{0} >> (64 - 8 * scalar_size(piece.scalar));
            Value old = integer(vir::Type::I64, 0);
            if (((mask >> at) & whole) != whole)
                old = convert(load(piece), piece.scalar, Scalar::U64);
            Value kept = binary(
                Binary::And, old,
                integer(vir::Type::I64, static_cast<int64_t>(~mask >> at)),
                false, false);
            Value part = added;
            if (at)
                part = binary(Binary::Shr, added, integer(vir::Type::I64, at),
                              false, false);
            store(piece, convert(binary(Binary::Or, kept, part, false, false),
                                 Scalar::U64, piece.scalar));
        }
        return;
    }
    emit<vir::Op::Store>(memory_flags(p), p.address, v, tag_of_access(p));
}

std::optional<Value> FunctionBuilder::folded(const vir::Insn &operation)
{
    uint64_t left = 0, right = 0;
    const vir::Op op = operation.op;
    const bool is_unary = op == vir::Op::Ext || op == vir::Op::Trunc ||
                          vir::integer_operands(operation) == 1;
    if (!is_unary && op != vir::Op::Icmp && !vir::integer_operands(operation))
        return {};
    const vir::Insn &a = f->insns[operation.a];
    if (!is_unary) {
        if (f->insns[operation.b].op != vir::Op::Iconst) {
            /* 0 + x, 0 * x and 1 * x */
            if (a.op != vir::Op::Iconst)
                return {};
            constant_bits({operation.a, a.type}, left);
            if ((op == vir::Op::Add && !left) ||
                (op == vir::Op::Mul && left == 1))
                return Value(operation.b, a.type);
            if (op == vir::Op::Mul && !left)
                return Value(operation.a, a.type);
            return {};
        }
        constant_bits({operation.b, a.type}, right);
    }
    if (a.op == vir::Op::Iconst) {
        int64_t result = 0;
        constant_bits({operation.a, a.type}, left);
        if (!vir::constant_fold(f, operation, static_cast<int64_t>(left),
                                static_cast<int64_t>(right), &result))
            return {};
        return integer(operation.type, result);
    }
    const bool changes_nothing =
        (op == vir::Op::Mul && right == 1) ||
        (!right &&
         (op == vir::Op::Add || op == vir::Op::Sub || op == vir::Op::Or ||
          op == vir::Op::Xor || op == vir::Op::Shl || op == vir::Op::Lshr ||
          op == vir::Op::Ashr));
    if (changes_nothing)
        return Value(operation.a, a.type);
    if (!right && (op == vir::Op::Mul || op == vir::Op::And))
        return Value(operation.b, a.type);
    return {};
}

Value FunctionBuilder::resized(vir::Op op, vir::Type t, uint32_t flags, Value v)
{
    if (const auto known = folded({.op = op,
                                   .type = t,
                                   .flags = static_cast<uint16_t>(flags),
                                   .a = v.id}))
        return *known;
    return emit_of<vir::Op::Ext, vir::Op::Trunc>(op, t, flags, v);
}

Value FunctionBuilder::binary(Binary op, Value a, Value b, bool is_signed,
                              bool no_signed_wrap)
{
    vir::Op o = vir::Op::Add;
    uint32_t flags = 0;
    bool is_float = a.type == vir::Type::F32 || a.type == vir::Type::F64 ||
                    a.type == vir::Type::F32x4 || a.type == vir::Type::F64x2;
    switch (op) {
    case Binary::Add:
        o = vir::Op::Add;
        if (is_float)
            o = vir::Op::Fadd;
        break;
    case Binary::Sub:
        o = vir::Op::Sub;
        if (is_float)
            o = vir::Op::Fsub;
        break;
    case Binary::Mul:
        o = vir::Op::Mul;
        if (is_float)
            o = vir::Op::Fmul;
        break;
    case Binary::Div:
        o = vir::Op::Udiv;
        if (is_float)
            o = vir::Op::Fdiv;
        else if (is_signed)
            o = vir::Op::Sdiv;
        break;
    case Binary::Rem:
        o = vir::Op::Urem;
        if (is_signed)
            o = vir::Op::Srem;
        break;
    case Binary::And:
        o = vir::Op::And;
        break;
    case Binary::Or:
        o = vir::Op::Or;
        break;
    case Binary::Xor:
        o = vir::Op::Xor;
        break;
    case Binary::Shl:
        o = vir::Op::Shl;
        break;
    case Binary::Shr:
        o = vir::Op::Lshr;
        if (is_signed)
            o = vir::Op::Ashr;
        break;
    }
    if (no_signed_wrap && !signed_wraps && !is_float &&
        (op == Binary::Add || op == Binary::Sub || op == Binary::Mul))
        flags = vir::VirInsnFlagNsw;
    if (const auto known =
            folded({.op = o, .type = a.type, .a = a.id, .b = b.id}))
        return *known;
    if ((op == Binary::Div || op == Binary::Rem) && !is_float) {
        Value reduced = divide_by_power_of_two(o, a, b);
        if (reduced.id)
            return reduced;
    }
    return emit_of<vir::Op::Add, vir::Op::Sub, vir::Op::Mul, vir::Op::Sdiv,
                   vir::Op::Udiv, vir::Op::Srem, vir::Op::Urem, vir::Op::And,
                   vir::Op::Or, vir::Op::Xor, vir::Op::Shl, vir::Op::Lshr,
                   vir::Op::Ashr, vir::Op::Fadd, vir::Op::Fsub, vir::Op::Fmul,
                   vir::Op::Fdiv>(o, a.type, flags, a, b);
}

Value FunctionBuilder::shift_left(Value v, uint32_t by, bool no_signed_wrap)
{
    uint16_t flags = 0;
    if (no_signed_wrap && !signed_wraps)
        flags = vir::VirInsnFlagNsw;
    const Value count = integer(v.type, by);
    if (const auto known = folded(
            {.op = vir::Op::Shl, .type = v.type, .a = v.id, .b = count.id}))
        return *known;
    return emit<vir::Op::Shl>(v.type, flags, v, count);
}

/* a division or remainder by a constant 2^k, k > 0, as shifts and masks
   (the lowerings emit the divide instruction); none: b is no such constant.
   A signed one rounds towards zero ([expr.mul]/4): the dividend is biased
   by 2^k - 1 when negative */
Value FunctionBuilder::divide_by_power_of_two(vir::Op o, Value a, Value b)
{
    if (a.type != vir::Type::I32 && a.type != vir::Type::I64)
        return {};
    const vir::Insn &k = f->insns[b.id];
    if (k.op != vir::Op::Iconst)
        return {};
    uint64_t divisor = static_cast<uint64_t>(k.c) << 32 | k.b;
    uint32_t width = 8 * vir::type_size(a.type);
    bool is_signed = o == vir::Op::Sdiv || o == vir::Op::Srem;
    if (divisor < 2 || !std::has_single_bit(divisor) ||
        (is_signed && divisor >> (width - 1)))
        return {};
    auto count = static_cast<uint32_t>(std::countr_zero(divisor));
    auto make = [this, &a](vir::Op made, Value x, uint64_t y) -> Value {
        Value right = integer(a.type, static_cast<int64_t>(y));
        return emit_of<vir::Op::Lshr, vir::Op::Ashr, vir::Op::And>(made, a.type,
                                                                   0, x, right);
    };
    if (o == vir::Op::Udiv)
        return make(vir::Op::Lshr, a, count);
    if (o == vir::Op::Urem)
        return make(vir::Op::And, a, divisor - 1);
    Value sign = make(vir::Op::Ashr, a, width - 1);
    Value bias = make(vir::Op::Lshr, sign, width - count);
    Value biased = emit<vir::Op::Add>(a.type, 0, a, bias);
    if (o == vir::Op::Sdiv)
        return make(vir::Op::Ashr, biased, count);
    Value whole = make(vir::Op::And, biased, ~(divisor - 1));
    return emit<vir::Op::Sub>(a.type, 0, a, whole);
}

Value FunctionBuilder::exact_quotient(Value a, Value b)
{
    const vir::Insn k = f->insns[b.id];
    const uint64_t divisor = static_cast<uint64_t>(k.c) << 32 | k.b;
    vir::Op o = vir::Op::Sdiv;
    if (k.op == vir::Op::Iconst && k.type == vir::Type::I64 &&
        std::has_single_bit(divisor)) {
        if (divisor == 1)
            return a;
        o = vir::Op::Ashr;
        b = integer(a.type, std::countr_zero(divisor));
    }
    const uint16_t flags = vir::VirInsnFlagExact;
    return emit_of<vir::Op::Sdiv, vir::Op::Ashr>(o, a.type, flags, a, b);
}

Value FunctionBuilder::negate(Value a)
{
    vir::Op o = vir::Op::Neg;
    if (a.type == vir::Type::F32 || a.type == vir::Type::F64 ||
        a.type == vir::Type::F32x4 || a.type == vir::Type::F64x2)
        o = vir::Op::Fneg;
    else if (const auto known = folded({.op = o, .type = a.type, .a = a.id}))
        return *known;
    return emit_of<vir::Op::Neg, vir::Op::Fneg>(o, a.type, 0, a);
}

Value FunctionBuilder::fused_multiply_add(Value a, Value b, Value c)
{
    return emit<vir::Op::Fma>(a.type, 0, a, b, c);
}

/* v is known without running the program, as clang folds it: a constant, or a conversion or arithmetic
   of constants, depth deep */
static bool float_is_constant(const vir::Function &f, uint32_t v,
                              uint32_t depth)
{
    const vir::Insn &in = f.insns[v];

    switch (in.op) {
    case vir::Op::Fconst:
    case vir::Op::Iconst:
        return true;
    case vir::Op::Fneg:
    case vir::Op::Fext:
    case vir::Op::Ftrunc:
    case vir::Op::S2f:
    case vir::Op::U2f:
    case vir::Op::Ext:
    case vir::Op::Trunc:
        return depth && float_is_constant(f, in.a, depth - 1);
    case vir::Op::Fadd:
    case vir::Op::Fsub:
    case vir::Op::Fmul:
    case vir::Op::Fdiv:
        return depth && float_is_constant(f, in.a, depth - 1) &&
               float_is_constant(f, in.b, depth - 1);
    default:
        return false;
    }
}

Product product_of(const vir::Function &f, uint32_t v)
{
    Product product = {.insn = v};

    if (f.insns[v].op == vir::Op::Fneg)
        product = {.insn = f.insns[v].a, .flags = vir::VirInsnFlagNegp};
    if (f.insns[product.insn].op != vir::Op::Fmul ||
        float_is_constant(f, product.insn, 8))
        return {};
    return product;
}

vir::Insn fused_sum(const vir::Function &f, bool subtracts, Product product,
                    bool product_is_left, uint32_t left, uint32_t right)
{
    const vir::Insn &multiply = f.insns[product.insn];
    uint32_t a = multiply.a, b = multiply.b, c = left;
    uint32_t flags = product.flags | vir::VirInsnFlagContracted;

    if (product_is_left)
        c = right;
    if (subtracts && product_is_left)
        flags ^= vir::VirInsnFlagNegc;
    else if (subtracts)
        flags ^= vir::VirInsnFlagNegp;
    /* (exact) */
    if (f.insns[a].op == vir::Op::Fneg)
        flags ^= vir::VirInsnFlagNegp, a = f.insns[a].a;
    if (f.insns[b].op == vir::Op::Fneg)
        flags ^= vir::VirInsnFlagNegp, b = f.insns[b].a;
    if (f.insns[c].op == vir::Op::Fneg)
        flags ^= vir::VirInsnFlagNegc, c = f.insns[c].a;
    return {.op = vir::Op::Fma,
            .type = multiply.type,
            .flags = static_cast<uint16_t>(flags),
            .a = a,
            .b = b,
            .c = c};
}

std::optional<Value>
FunctionBuilder::fused_with_product(bool subtracts, Value left, bool left_may,
                                    Value right, bool right_may)
{
    Product product;
    if (left_may)
        product = product_of(*f, left.id);
    const bool is_left = product.insn != 0;
    if (!is_left && right_may)
        product = product_of(*f, right.id);
    if (!product.insn)
        return std::nullopt;
    const vir::Insn sum =
        fused_sum(*f, subtracts, product, is_left, left.id, right.id);
    return emit<vir::Op::Fma>(sum.type, sum.flags, Value{sum.a, sum.type},
                              Value{sum.b, sum.type}, Value{sum.c, sum.type});
}

Value FunctionBuilder::square_root(Value a)
{
    return emit<vir::Op::Fsqrt>(a.type, 0, a);
}

/* the log2 of an alignment as an access's flags hold it: at most 32768 */
static uint32_t access_alignment(uint32_t align)
{
    align = std::min<uint32_t>(align, 32768);
    return log2_of(align);
}

void FunctionBuilder::copy(Value dst, uint32_t dst_align, Value src,
                           uint32_t src_align, uint64_t size, bool is_volatile)
{
    if (!size) /* (an empty class) */
        return;
    /* (an object of a register's size that has a name: a const one is then its value) */
    if (f->insns[src.id].op == vir::Op::Symaddr && size <= 8 &&
        std::has_single_bit(size)) {
        constexpr std::array words = {Scalar::U8, Scalar::U16, Scalar::U32,
                                      Scalar::U64};
        const Scalar word =
            words[static_cast<uint32_t>(std::countr_zero(size))];
        const Value v =
            load({.address = src, .scalar = word, .align = src_align});
        store({.address = dst, .scalar = word, .align = dst_align}, v);
        return;
    }
    uint32_t flags =
        access_alignment(dst_align) << 4 | access_alignment(src_align) << 8;
    if (is_volatile)
        flags |= vir::VirInsnFlagCopyVolatile;
    Value n = integer(vir::Type::I64, static_cast<int64_t>(size));
    emit<vir::Op::Memcpy>(flags, dst, src, n);
}

void FunctionBuilder::write_volatile(Value object, uint32_t align,
                                     uint64_t size)
{
    if (size > vir::VOLATILE_COPY_BYTES) {
        copy(object, align, object, align, size, true);
        return;
    }
    Place word = {.scalar = Scalar::U64, .align = std::min(align, 8U)};
    uint32_t bytes = 8;
    for (uint64_t at = 0; at < size; at += bytes) {
        while (bytes > size - at) {
            bytes /= 2;
            word.scalar = Scalar::U32;
            if (bytes == 2)
                word.scalar = Scalar::U16;
            else if (bytes == 1)
                word.scalar = Scalar::U8;
            word.align = std::min(align, bytes);
        }
        word.address = offset(object, static_cast<int64_t>(at));
        word.is_volatile = false;
        Value v = load(word);
        word.is_volatile = true;
        store(word, v);
    }
}

void FunctionBuilder::fill(Value dst, uint32_t align, uint8_t byte,
                           uint64_t size)
{
    if (!size) /* (an empty class) */
        return;
    uint32_t flags = access_alignment(align) << 4;
    Value b = integer(vir::Type::I32, byte);
    Value n = integer(vir::Type::I64, static_cast<int64_t>(size));
    emit<vir::Op::Memset>(flags, dst, b, n);
}

Value FunctionBuilder::offset(Value p, Value bytes)
{
    uint64_t known = 0;
    if (constant_bits(bytes, known))
        return offset(p, static_cast<int64_t>(known));
    return emit<vir::Op::Ptradd>(0, p, bytes);
}

Value FunctionBuilder::offset(Value p, int64_t bytes)
{
    if (!bytes)
        return p;
    const vir::Insn at = f->insns[p.id];
    /* (a slot's address, or a number: &((T *)0)->member.  A symbol's may have to be loaded, and is then best
       loaded once for all its offsets: the targets add one where they can) */
    const bool in_symbol = at.op == vir::Op::Symaddr && symbols &&
                           (this->*is_direct)(symbols, p, false);
    if (at.op == vir::Op::Slotaddr || at.op == vir::Op::Iconst || in_symbol) {
        const uint64_t sum = (static_cast<uint64_t>(at.c) << 32 | at.b) +
                             static_cast<uint64_t>(bytes);
        /* (an instruction has 32 bits for what is added to a slot) */
        const auto displacement = static_cast<int64_t>(sum);
        /* (16 MB: how far from a symbol the small code model may reach, clang's limit too) */
        constexpr int64_t SYMBOL_END = int64_t{16} << 20;
        if (at.op == vir::Op::Iconst ||
            (in_symbol ? displacement >= 0 && displacement < SYMBOL_END
                       : displacement == static_cast<int32_t>(displacement)))
            return {vir::constant_add(f, at.op, vir::Type::Ptr, at.a,
                                      static_cast<uint32_t>(sum),
                                      static_cast<uint32_t>(sum >> 32)),
                    vir::Type::Ptr};
    }
    return emit<vir::Op::Ptradd>(0, p, integer(vir::Type::I64, bytes));
}

Value FunctionBuilder::constant_address(Value p) const
{
    uint64_t bytes = 0;
    uint32_t base = p.id;

    while (f->insns[base].op == vir::Op::Ptradd) {
        uint64_t added = 0;
        if (!constant_bits({f->insns[base].b, vir::Type::I64}, added))
            return p;
        bytes += added;
        base = f->insns[base].a;
    }
    const vir::Insn at = f->insns[base];
    if (base == p.id || at.op != vir::Op::Symaddr)
        return p;
    bytes += uint64_t{at.c} << 32 | at.b;
    return {vir::constant_add(f, at.op, vir::Type::Ptr, at.a,
                              static_cast<uint32_t>(bytes),
                              static_cast<uint32_t>(bytes >> 32)),
            vir::Type::Ptr};
}

Value FunctionBuilder::difference(Value a, Value b)
{
    return emit<vir::Op::Psub>(0, a, b);
}

Value FunctionBuilder::compare_quiet(Compare c, Value a, Value b)
{
    /* fcmp: 0 oeq, 1 une, 2 olt, 3 ole, 4 ogt, 5 oge: Compare's order */
    return emit<vir::Op::Fcmp>(static_cast<uint32_t>(c), a, b);
}

Value FunctionBuilder::compare_order(Order order, Value a, Value b)
{
    return emit<vir::Op::Fcmp>(std::to_underlying(order), a, b);
}

Value FunctionBuilder::compare(Compare c, Value a, Value b, bool is_signed)
{
    auto code = static_cast<uint32_t>(c);
    if (a.type == vir::Type::F32 || a.type == vir::Type::F64) {
        if (comparisons_signal && c != Compare::Eq && c != Compare::Ne)
            return emit<vir::Op::Fcmp>(code | vir::VirInsnFlagSignals, a, b);
        return compare_quiet(c, a, b);
    }
    /* icmp: 0 eq, 1 ne, 2-5 signed lt le gt ge, 6-9 unsigned */
    if (c != Compare::Eq && c != Compare::Ne && !is_signed)
        code += 4;
    if (const auto known = folded({.op = vir::Op::Icmp,
                                   .type = vir::Type::I32,
                                   .flags = static_cast<uint16_t>(code),
                                   .a = a.id,
                                   .b = b.id}))
        return *known;
    uint64_t right = 1;
    if (c == Compare::Ne && constant_bits(b, right) && !right &&
        (f->insns[a.id].op == vir::Op::Icmp ||
         f->insns[a.id].op == vir::Op::Fcmp))
        return a;
    return emit<vir::Op::Icmp>(code, a, b);
}

Value FunctionBuilder::compare_lanes(Compare c, Value x, Value y,
                                     bool is_signed)
{
    auto code = static_cast<uint32_t>(c);

    if (x.type == vir::Type::F32x4)
        return emit<vir::Op::Vfcmp>(vir::Type::I32x4, code, x, y);
    if (x.type == vir::Type::F64x2)
        return emit<vir::Op::Vfcmp>(vir::Type::I64x2, code, x, y);
    if (c != Compare::Eq && c != Compare::Ne && !is_signed)
        code += 4;
    return emit<vir::Op::Vicmp>(x.type, code, x, y);
}

Value FunctionBuilder::opposite(Value condition)
{
    if (!is_last_comparison(condition))
        return compare(Compare::Eq, condition, integer(condition.type, 0),
                       false);
    vir::Insn &made = f->insns[condition.id];
    made.flags = static_cast<uint16_t>(std::to_underlying(
        vir::int_condition_inverted(vir::int_condition(&made))));
    return condition;
}

uint32_t FunctionBuilder::position() const
{
    return f->insn_count;
}

void FunctionBuilder::forget(uint32_t from)
{
    for (uint32_t i = from; i < f->insn_count; i++) {
        const vir::Insn &in = f->insns[i];
        const bool is_read =
            in.op == vir::Op::Load && !(in.flags & vir::VirInsnFlagVol);
        if (!is_read && (vir::opcode_info(in.op).effects & ~vir::VirEffectUf) !=
                            vir::VirEffectP)
            return;
    }
    for (uint32_t i = from; i < f->insn_count; i++)
        if (!vir::opcode_is_constant(f->insns[i].op))
            f->insns[i] = {.op = vir::Op::Nop, .type = vir::Type::Void};
}

bool FunctionBuilder::is_last_comparison(Value a) const
{
    if (terminated || f->insns[a.id].op != vir::Op::Icmp)
        return false;
    for (uint32_t i = f->insn_count - 1; i > a.id; i--)
        if (!vir::opcode_is_constant(f->insns[i].op))
            return false;
    return true;
}

Value FunctionBuilder::select(Value condition, Value yes, Value no)
{
    return emit<vir::Op::Select>(yes.type, 0, condition, yes, no);
}

Value FunctionBuilder::convert(Value a, Scalar from, Scalar to)
{
    vir::Type t = scalar_type(to);
    bool float_from = scalar_is_float(from), float_to = scalar_is_float(to);
    if (float_from && float_to) {
        if (a.type == t)
            return a;
        vir::Op o = vir::Op::Fext;
        if (t == vir::Type::F32)
            o = vir::Op::Ftrunc;
        return emit_of<vir::Op::Fext, vir::Op::Ftrunc>(o, t, 0, a);
    }
    /* (x86-64 lowers u2f of 64 bits to f64 only: a float, when the top bit
       is set, is the signed conversion of half the number, the low bit kept
       to round right, doubled) */
    if (x86_64 && t == vir::Type::F32 && !scalar_is_signed(from) &&
        a.type == vir::Type::I64) {
        Value one = integer(vir::Type::I64, 1);
        Value top = compare(Compare::Lt, a, integer(vir::Type::I64, 0), true);
        auto first_operand_1027 = binary(Binary::Shr, a, one, false, false);
        auto second_operand_1027 = binary(Binary::And, a, one, false, false);
        Value half = binary(Binary::Or, first_operand_1027, second_operand_1027,
                            false, false);
        Value from_half = emit<vir::Op::S2f>(t, 0, half);
        Value doubled = emit<vir::Op::Fadd>(t, 0, from_half, from_half);
        Value direct = emit<vir::Op::S2f>(t, 0, a);
        return emit<vir::Op::Select>(t, 0, top, doubled, direct);
    }
    if (float_to) {
        uint64_t known = 0;
        /* (a number of 32 bits is exact as a double; one that is rounded depends on the mode) */
        if (constant_bits(a, known) && scalar_size(from) <= 4) {
            double number = static_cast<uint32_t>(known);
            if (scalar_is_signed(from))
                number = static_cast<int32_t>(known);
            if (t == vir::Type::F64 ||
                static_cast<double>(static_cast<float>(number)) == number)
                return floating(t, number);
        }
        vir::Op o = vir::Op::U2f;
        if (scalar_is_signed(from))
            o = vir::Op::S2f;
        return emit_of<vir::Op::U2f, vir::Op::S2f>(o, t, 0, a);
    }
    /* (x86-64 has no f2u to 64 bits: clang's x | (y & x >> 63), x the
       signed conversion and y that of the number less 2^63, whose top bit x
       already has when the number is that large) */
    if (float_from && x86_64 && to == Scalar::U64) {
        Value limit = floating(a.type, 0x1p63);
        Value low = emit<vir::Op::F2s>(t, 0, a);
        Value less = emit<vir::Op::Fsub>(a.type, 0, a, limit);
        Value high = emit<vir::Op::F2s>(t, 0, less);
        Value large =
            binary(Binary::Shr, low, integer(vir::Type::I64, 63), true, false);
        return binary(Binary::Or, low,
                      binary(Binary::And, high, large, false, false), false,
                      false);
    }
    if (float_from) {
        /* (to 32 bits where every number of the result's type is one there: the shorter
           instruction, and one the vectorizer has lanes for) */
        const bool narrow = scalar_size(to) < 4 ||
                            (scalar_size(to) == 4 && scalar_is_signed(to));
        vir::Type wide = vir::Type::I64;
        Scalar made = Scalar::I64;
        if (narrow) {
            wide = vir::Type::I32;
            made = Scalar::I32;
        }
        vir::Op o = vir::Op::F2u;
        /* (x86-64 has no f2u to 64 bits: a narrower unsigned result is the
           signed one's low bits) */
        if (scalar_is_signed(to) || (x86_64 && scalar_size(to) < 8))
            o = vir::Op::F2s;
        Value w = emit_of<vir::Op::F2u, vir::Op::F2s>(o, wide, 0, a);
        return convert(w, made, to);
    }
    if (t == vir::Type::Ptr || a.type == vir::Type::Ptr) {
        if (a.type == t)
            return a;
        if (t == vir::Type::Ptr && a.type != vir::Type::I64)
            a = convert(a, from, Scalar::I64);
        uint64_t known = 0;
        if (t == vir::Type::Ptr && constant_bits(a, known))
            return integer(t, static_cast<int64_t>(known));
        if (t == vir::Type::Ptr)
            return emit<vir::Op::I2p>(0, a);
        Value w = emit<vir::Op::P2i>(0, a);
        return convert(w, Scalar::I64, to);
    }
    /* integers.  A register holds a scalar narrower than it extended as the
       scalar's signedness says.  First the register type: truncated, or
       extended as from says */
    Value v = a;
    if (v.type == vir::Type::I64 && t == vir::Type::I32)
        v = resized(vir::Op::Trunc, t, 0, v);
    else if (v.type == vir::Type::I32 && t == vir::Type::I64) {
        uint32_t flags = log2_of(4);
        if (scalar_is_signed(from))
            flags |= vir::VirInsnFlagMs;
        v = resized(vir::Op::Ext, t, flags, v);
    }
    /* then to's own extension, unless from's already is one */
    uint32_t size = scalar_size(to);
    if (size >= 4 || from == to)
        return v;
    if (scalar_size(from) < size &&
        (!scalar_is_signed(from) || scalar_is_signed(to)))
        return v;
    uint32_t flags = log2_of(size);
    if (scalar_is_signed(to))
        flags |= vir::VirInsnFlagMs;
    return resized(vir::Op::Ext, t, flags, v);
}

Label FunctionBuilder::label()
{
    label_blocks.push_back(0);
    return {label_blocks.size()};
}

void FunctionBuilder::place(Label l)
{
    /* a label directly after another (the open block has no instruction
       yet, and is not the entry) is the same block: a run of case labels
       is one switch target, not a chain of jumps */
    if (!terminated && f->block_count > 1 && f->block_count != unshared_block &&
        f->blocks[f->block_count - 1].insn_count == 0) {
        label_blocks[l.id - 1] = f->block_count;
        return;
    }
    if (!terminated)
        branch(l);
    open_block();
    label_blocks[l.id - 1] = f->block_count;
}

void FunctionBuilder::place_alone(Label l)
{
    place(l);
    unshared_block = f->block_count;
}

void FunctionBuilder::branch(Label to)
{
    terminate(emit<vir::Op::Br>(0, to, vir::Extra{0}));
}

void FunctionBuilder::branch_back(Label to)
{
    terminate(
        emit<vir::Op::Br>(uint16_t{vir::VirInsnFlagFinite}, to, vir::Extra{0}));
}

void FunctionBuilder::branch_if(Value condition, Label if_true, Label if_false,
                                std::optional<bool> expected)
{
    uint16_t hint = 0;
    if (expected)
        hint = *expected ? vir::VirInsnFlagLikely : vir::VirInsnFlagUnlikely;
    terminate(emit<vir::Op::Brif>(hint, condition, if_true, if_false));
}

void FunctionBuilder::branch_unless(Value condition, Label zero, Label not_zero,
                                    std::optional<bool> expected)
{
    if (!is_last_comparison(condition)) {
        branch_if(condition, not_zero, zero, expected);
        return;
    }
    if (expected)
        expected = !*expected;
    branch_if(opposite(condition), zero, not_zero, expected);
}

uint32_t FunctionBuilder::branch_later(Label if_true, Label if_false)
{
    branch_if(integer(vir::Type::I32, 0), if_true, if_false);
    return terminators[terminators.size() - 1];
}

void FunctionBuilder::settle(uint32_t branch, bool holds)
{
    vir::Insn &in = f->insns[branch];
    if (holds)
        in.c = in.b;
    else
        in.b = in.c;
}

void FunctionBuilder::edges(common::vector<Edge> &out)
{
    uint32_t block = 0;
    for (const uint32_t terminator : terminators) {
        while (terminator >=
               f->blocks[block].first + f->blocks[block].insn_count)
            block++;
        vir::OperandIterator it =
            vir::operand_iterator(f, &f->insns[terminator], true);
        while (const uint32_t *label = vir::operand_iterator_next(&it))
            out.push_back({.from = block + 1, .to = label_blocks[*label - 1]});
    }
}

void FunctionBuilder::switch_on(Value selector, Label fallback,
                                const SwitchArm *arms, uint32_t count)
{
    uint32_t stride = vir::switch_stride(selector.type);
    uint32_t at = vir::extra_add(f, &count, 1);
    for (uint32_t i = 0; i < count; i++) {
        std::array<uint32_t, 5> w = {};
        w[0] = static_cast<uint32_t>(arms[i].lo);
        if (stride == 5) {
            w[1] = static_cast<uint32_t>(arms[i].lo >> 32);
            w[2] = static_cast<uint32_t>(arms[i].hi);
            w[3] = static_cast<uint32_t>(arms[i].hi >> 32);
        } else {
            w[1] = static_cast<uint32_t>(arms[i].hi);
        }
        w[stride - 1] = arms[i].target.id;
        vir::extra_add(f, w.data(), stride);
    }
    terminate(emit<vir::Op::Switch>(0, selector, fallback, vir::Extra{at}));
}

void FunctionBuilder::hook(uint32_t symbol, uint32_t self)
{
    Signature two;
    two.parameter(Scalar::Ptr);
    two.parameter(Scalar::Ptr);
    std::array<Value, 2> arguments = {symbol_address(self), return_address(0)};
    call(symbol_address(symbol), two, arguments.data(), 2, Scalar::Ptr, false);
}

void FunctionBuilder::instrument(uint32_t enter, uint32_t exit, uint32_t self)
{
    exit_hook = exit;
    hooked = self;
    hook(enter, self);
}

void FunctionBuilder::return_value(Value v)
{
    if (exit_hook)
        hook(exit_hook, hooked);
    std::array<uint32_t, 2> words = {1, v.id};
    emit<vir::Op::Ret>(0, vir::Extra{vir::extra_add(f, words.data(), 2)});
    terminated = true;
}

void FunctionBuilder::return_scalar(Value v, Scalar s)
{
    if (exit_hook)
        hook(exit_hook, hooked);
    std::array<uint32_t, 2> words = {1, to_piece(v, s).id};
    uint16_t flags = 0;
    /* (Apple's arm64 has the callee extend) */
    if (scalar_size(s) < 4 && !scalar_is_float(s) &&
        f->target != vir::Target::A64Darwin)
        flags = static_cast<uint16_t>(scalar_size(s));
    emit<vir::Op::Ret>(flags, vir::Extra{vir::extra_add(f, words.data(), 2)});
    terminated = true;
}

void FunctionBuilder::return_void()
{
    if (exit_hook)
        hook(exit_hook, hooked);
    uint32_t none = 0;
    emit<vir::Op::Ret>(0, vir::Extra{vir::extra_add(f, &none, 1)});
    terminated = true;
}

void FunctionBuilder::trap()
{
    emit<vir::Op::Trap>(0);
    terminated = true;
}

void FunctionBuilder::unreachable()
{
    emit<vir::Op::Trap>(uint16_t{vir::VirInsnFlagUnreachable});
    terminated = true;
}

void FunctionBuilder::debugtrap(uint32_t immediate)
{
    emit<vir::Op::Debugtrap>(0, immediate);
}

void FunctionBuilder::prefetch(Value address, uint32_t locality, bool is_write)
{
    emit<vir::Op::Prefetch>(0, address, is_write ? 4 : locality);
}

void FunctionBuilder::hint(uint32_t word)
{
    emit<vir::Op::Hint>(0, word);
}

Value FunctionBuilder::fp_control()
{
    return emit<vir::Op::Fpcontrol>(0);
}

Value FunctionBuilder::rounding_mode()
{
    Value mode =
        binary(Binary::Add, fp_control(),
               integer(vir::Type::I64, int64_t{1} << 22), false, false);
    mode = binary(Binary::Shr, mode, integer(vir::Type::I64, 22), false, false);
    return binary(Binary::And, convert(mode, Scalar::I64, Scalar::I32),
                  integer(vir::Type::I32, 3), false, false);
}

Value FunctionBuilder::crc32c(Value seed, Value data, uint32_t width_log2)
{
    return emit<vir::Op::Crc32c64>(static_cast<uint16_t>(width_log2), seed,
                                   data);
}

Value FunctionBuilder::call_instruction(vir::Type t, Value callee,
                                        Signature &signature,
                                        const Value *arguments, uint32_t count)
{
    uint32_t n = 0;
    if (microsoft)
        signature.microsoft();
    const uint32_t *w = signature.words(&n, pointer_bytes(f->target));
    uint32_t sig = vir::extra_add(f, w, n);
    argument_words.clear();
    argument_words.push_back(count);
    for (uint32_t i = 0; i < count; i++)
        argument_words.push_back(arguments[i].id);
    uint32_t flags = 0;
    if (allocation)
        flags = vir::VirInsnFlagCallAllocation;
    allocation = false;
    if (!unwind.id) {
        uint32_t list =
            vir::extra_add(f, argument_words.data(), argument_words.size());
        if (musttail)
            flags |= vir::VirInsnFlagCallMusttail;
        musttail = false;
        return emit<vir::Op::Call>(t, flags, callee, vir::Extra{sig},
                                   vir::Extra{list});
    }
    Label normal = label();
    argument_words.push_back(normal.id);
    argument_words.push_back(unwind.id);
    uint32_t list =
        vir::extra_add(f, argument_words.data(), argument_words.size());
    Value made = emit<vir::Op::Invoke>(t, flags, callee, vir::Extra{sig},
                                       vir::Extra{list});
    terminate(made);
    /* (an invoke's normal block has the invoke as its only predecessor) */
    place_alone(normal);
    return made;
}

Value FunctionBuilder::thread_address(uint32_t symbol, int model)
{
    if (f->target != vir::Target::X8664linux) {
        auto m = static_cast<uint32_t>(model);
        if (f->target == vir::Target::A64Darwin)
            m = 3;
        else if (f->target == vir::Target::A64Windows)
            m = 4;
        return emit<vir::Op::Tlsaddr>(0, vir::SymbolRef{symbol}, m);
    }
    /* x86-64: the references to a symbol's TLS forms
       (CodegenReferenceTls*, internal.cppm), the kind in the top bits,
       as virbuild_tlsaddr makes them */
    auto reference = [](uint32_t kind, uint32_t s) {
        return (kind << 28) | (s & 0x0fffffffU);
    };
    /* Windows has one model: _tls_index and the TEB's array (the printer's) */
    if (microsoft)
        model = 0;
    if (model == 2) {
        Signature get;
        get.result(Scalar::Ptr);
        Label outer = unwind;
        unwind = {};
        Value v = call(symbol_address(reference(8, symbol)), get, nullptr, 0,
                       Scalar::Ptr, true);
        unwind = outer;
        return v;
    }
    if (model == 1)
        return symbol_address(reference(7, symbol));
    return symbol_address(reference(5, symbol));
}

void FunctionBuilder::personality(uint32_t symbol)
{
    f->flags |= vir::VirFunctionFlagEh;
    f->personality = symbol;
}

Value FunctionBuilder::landing_pad(Label pad, bool catch_all)
{
    place(pad);
    f->blocks[f->block_count - 1].flags |= vir::VirBlockFlagLpad;
    /* flags (bit 0: cleanup), the clause count, the clauses (0: catch-all) */
    std::array<uint32_t, 3> clauses = {1, 0, 0};
    uint32_t words = 2;
    if (catch_all) {
        clauses = {0, 1, 0};
        words = 3;
    }
    uint32_t list = vir::extra_add(f, clauses.data(), words);
    Value made = emit<vir::Op::Landingpad>(0, vir::Extra{list});
    return emit<vir::Op::Proj>(vir::Type::Ptr, 0, made, 0);
}

Value FunctionBuilder::landing_pad(Label pad, const uint32_t *types,
                                   uint32_t count, bool cleanup,
                                   Value &selector,
                                   std::optional<ExceptionFilter> filter)
{
    place(pad);
    f->blocks[f->block_count - 1].flags |= vir::VirBlockFlagLpad;
    uint32_t flags = 0;
    if (cleanup)
        flags = 1;
    uint32_t list = vir::extra_add(f, &flags, 1);
    /* (the clauses are counted in words) */
    uint32_t words = count;
    if (filter)
        words += 1 + filter->count;
    vir::extra_add(f, &words, 1);
    for (uint32_t i = 0; i < count; i++) {
        /* a clause is the symbol's reference + 1 */
        uint32_t clause = 0;
        if (types[i])
            clause = types[i] + 1;
        vir::extra_add(f, &clause, 1);
    }
    if (filter) {
        uint32_t clause = vir::LANDINGPAD_FILTER | filter->count;
        vir::extra_add(f, &clause, 1);
        for (uint32_t i = 0; i < filter->count; i++) {
            clause = filter->types[i] + 1;
            vir::extra_add(f, &clause, 1);
        }
    }
    Value made = emit<vir::Op::Landingpad>(0, vir::Extra{list});
    selector = emit<vir::Op::Proj>(vir::Type::I32, 0, made, 1);
    return emit<vir::Op::Proj>(vir::Type::Ptr, 0, made, 0);
}

Value FunctionBuilder::selects(Value selector, uint32_t type)
{
    Value id = emit<vir::Op::Ehtypeid>(0, vir::SymbolRef{type});
    return compare(Compare::Eq, selector, id, true);
}

void FunctionBuilder::suspend(Label l)
{
    terminate(emit<vir::Op::Suspend>(0, l));
}

void FunctionBuilder::end_slot(Value address)
{
    const vir::Insn &at = f->insns[address.id];
    if (terminated || at.op != vir::Op::Slotaddr || at.b || at.c)
        return;
    const Value size = integer(vir::Type::I64, 0);
    emit<vir::Op::Memset>(0, address, integer(vir::Type::I32, 0), size);
}

void FunctionBuilder::resume(Value exception)
{
    emit<vir::Op::Resume>(0, exception);
    terminated = true;
}

void FunctionBuilder::resume(Value exception, Value selector)
{
    emit<vir::Op::Unwind>(0, exception, selector);
    terminated = true;
}

Value FunctionBuilder::call(Value callee, Signature &signature,
                            const Value *arguments, uint32_t count,
                            Scalar result, bool has_result)
{
    vir::Type t = vir::Type::Void;
    if (has_result)
        t = piece_type(result);
    Value v = call_instruction(t, callee, signature, arguments, count);
    if (!has_result)
        return {};
    return from_piece(v, result);
}

/* ---- aggregates ---- */

/* the bytes of a vector register piece, 0 of another class */
static uint32_t vector_piece_bytes(uint8_t piece_class)
{
    if (piece_class == vir::VirClassV128)
        return 16;
    if (piece_class == vir::VirClassV256)
        return 32;
    if (piece_class == vir::VirClassV512)
        return 64;
    return 0;
}

static vir::Type class_type(uint8_t piece_class)
{
    if (piece_class == vir::VirClassF32)
        return vir::Type::F32;
    if (piece_class == vir::VirClassF64)
        return vir::Type::F64;
    if (piece_class == vir::VirClassV128)
        return vir::Type::I64x2;
    if (piece_class == vir::VirClassV256)
        return vir::Type::I64x4;
    if (piece_class == vir::VirClassV512)
        return vir::Type::I64x8;
    return vir::Type::I64;
}

void FunctionBuilder::parameter_is_reference(Value parameter,
                                             uint32_t alignment)
{
    vir::Insn &in = f->insns[parameter.id];

    if (in.op != vir::Op::Param || in.type != vir::Type::Ptr)
        return;
    const auto log2 =
        std::min(static_cast<uint32_t>(std::countr_zero(alignment)), 15u);
    in.flags |= static_cast<uint16_t>(vir::VirInsnFlagNonnull | log2 << 4);
}

void FunctionBuilder::parameter_is_readable(Value parameter, uint64_t bytes)
{
    vir::Insn &in = f->insns[parameter.id];

    if (in.op == vir::Op::Param && in.type == vir::Type::Ptr)
        in.c = static_cast<uint32_t>(std::min<uint64_t>(bytes, UINT32_MAX));
}

Value FunctionBuilder::parameter_piece(uint32_t g, uint32_t p,
                                       uint8_t piece_class)
{
    vir::Type t = class_type(piece_class);
    return emit<vir::Op::Param>(t, 0, g, p, 0);
}

uint32_t FunctionBuilder::parameter_pieces(uint32_t g, const Passing &p,
                                           Value *pieces)
{
    for (uint32_t i = 0; p.part_bytes && i < p.pieces; i++)
        pieces[i] = parameter(g + i, Scalar::Ptr);
    for (uint32_t i = 0; !p.part_bytes && i < p.pieces; i++)
        pieces[i] = p.is_arguments() ? parameter_piece(g + i, 0, p.classes[0])
                                     : parameter_piece(g, i, p.piece_class(i));
    return g + (p.is_arguments() ? p.pieces : 1);
}

Value FunctionBuilder::result_pointer()
{
    return emit<vir::Op::Param>(vir::Type::Ptr, 0, 0xffff, 0, 0);
}

/* piece i's bytes: up to the next piece, the end of the object, or 8 */
static uint64_t piece_bytes(const Passing &p, uint32_t i)
{
    uint64_t end = p.size;
    if (i + 1u < p.pieces)
        end = p.offsets[i + 1];
    uint64_t bytes = end - p.offsets[i];
    bytes = std::min<uint64_t>(bytes, 8);
    if (p.classes[i] == vir::VirClassF32)
        bytes = 4;
    return bytes;
}

static Scalar unsigned_of_bytes(uint32_t bytes)
{
    if (bytes == 4)
        return Scalar::U32;
    return bytes == 2 ? Scalar::U16 : Scalar::U8;
}

/* Passing::widened_lane: each lane from `from` to `to`, into its share of 8
   bytes or out of it; `align` is the packed ones' */
void FunctionBuilder::copy_widened(const Passing &p, Value to, Value from,
                                   uint32_t align, bool widens)
{
    const auto lane = static_cast<uint32_t>(p.widened_lane);
    const auto wide = static_cast<uint32_t>(8 * lane / p.size);
    for (uint32_t i = 0; i * lane < p.size; i++) {
        const Place packed = {.address =
                                  offset(widens ? from : to, int64_t{i} * lane),
                              .scalar = unsigned_of_bytes(lane),
                              .align = std::min(align, lane)};
        const Place widened = {
            .address = offset(widens ? to : from, int64_t{i} * wide),
            .scalar = unsigned_of_bytes(wide),
            .align = wide};
        const Place &source = widens ? packed : widened;
        const Place &target = widens ? widened : packed;
        store(target, convert(load(source), source.scalar, target.scalar));
    }
}

/* Passing::bits: each lane of the packed vector at address, a 0 or 1 */
void FunctionBuilder::load_bits(const Passing &p, Value address, Value *pieces)
{
    Value held;
    Scalar lane = Scalar::U8;
    if (p.bit_bytes) {
        held = slot(p.bits * uint64_t{p.bit_bytes}, 16);
        lane = unsigned_of_bytes(p.bit_bytes);
    }
    Value byte;
    for (uint32_t i = 0; i < p.bits; i++) {
        if (!(i % 8))
            byte = convert(load({.address = offset(address, int64_t{i / 8}),
                                 .scalar = Scalar::U8}),
                           Scalar::U8, Scalar::U64);
        const Value bit = binary(Binary::And,
                                 binary(Binary::Shr, byte,
                                        integer(vir::Type::I64, int64_t{i % 8}),
                                        false, false),
                                 integer(vir::Type::I64, 1), false, false);
        if (!p.bit_bytes)
            pieces[i] = bit;
        else
            store({.address = offset(held, int64_t{i} * p.bit_bytes),
                   .scalar = lane,
                   .align = p.bit_bytes},
                  convert(bit, Scalar::U64, lane));
    }
    if (const uint32_t bytes = vector_piece_bytes(p.classes[0]))
        pieces[0] = load_vector(held, class_type(p.classes[0]), bytes);
    else if (p.bit_bytes)
        pieces[0] = load({.address = held, .scalar = Scalar::F64, .align = 8});
}

/* ... and back: the vector at address from its lanes, whose bits but the
   lowest have no meaning */
void FunctionBuilder::store_bits(const Passing &p, Value address,
                                 const Value *pieces)
{
    Value held;
    Scalar lane = Scalar::U64;
    if (p.bit_bytes) {
        held = slot(p.bits * uint64_t{p.bit_bytes}, 16);
        lane = unsigned_of_bytes(p.bit_bytes);
        if (const uint32_t bytes = vector_piece_bytes(p.classes[0]))
            store_vector(held, pieces[0], bytes);
        else
            store({.address = held, .scalar = Scalar::F64, .align = 8},
                  pieces[0]);
    }
    Value byte;
    for (uint32_t i = 0; i < p.bits; i++) {
        Value from;
        if (p.bit_bytes)
            from =
                convert(load({.address = offset(held, int64_t{i} * p.bit_bytes),
                              .scalar = lane,
                              .align = p.bit_bytes}),
                        lane, Scalar::U64);
        else
            from = pieces[i];
        const Value bit = binary(
            Binary::Shl,
            binary(Binary::And, from, integer(vir::Type::I64, 1), false, false),
            integer(vir::Type::I64, int64_t{i % 8}), false, false);
        byte = i % 8 ? binary(Binary::Or, byte, bit, false, false) : bit;
        if (i % 8 == 7 || i + 1U == p.bits)
            store({.address = offset(address, int64_t{i / 8}),
                   .scalar = Scalar::U8},
                  convert(byte, Scalar::U64, Scalar::U8));
    }
}

/* the integer piece's bytes, a load of 1, 2, 4 or 8 bytes each, zero
   extended and combined (an odd size reads no byte past the object) */
void FunctionBuilder::load_pieces(const Passing &p, Value address,
                                  uint32_t align, Value *pieces)
{
    if (p.bits) {
        load_bits(p, address, pieces);
        return;
    }
    if (p.part_bytes) {
        const Value held = slot(p.size, p.part_bytes);
        copy(held, p.part_bytes, address, align, p.size);
        for (uint32_t i = 0; i < p.pieces; i++)
            pieces[i] = offset(held, int64_t{i} * p.part_bytes);
        return;
    }
    if (p.widened_lane) {
        Value held = slot(8, 8);
        copy_widened(p, held, address, align, true);
        pieces[0] = load({.address = held, .scalar = Scalar::F64, .align = 8});
        return;
    }
    for (uint32_t i = 0; i < p.pieces; i++) {
        Value at = offset(address, static_cast<int64_t>(p.offsets[i]));
        uint32_t a = align;
        while (a > 1 && p.offsets[i] % a)
            a /= 2;
        if (uint32_t bytes = vector_piece_bytes(p.classes[i])) {
            Value from = at;
            uint32_t from_align = a;
            if (from_align < 8) {
                from = slot(bytes, bytes);
                from_align = bytes;
                copy(from, from_align, at, a, bytes);
            }
            pieces[i] = load_vector(from, class_type(p.classes[i]), from_align);
            continue;
        }
        if (p.classes[i] == vir::VirClassF32) {
            /* (a half's piece is 4 bytes, its object 2) */
            if (p.size - p.offsets[i] < 4) {
                Value held = slot(4, 4);
                copy(held, 4, at, a, p.size - p.offsets[i]);
                at = held;
                a = 4;
            }
            pieces[i] =
                load({.address = at, .scalar = Scalar::F32, .align = a});
            continue;
        }
        uint64_t bytes = piece_bytes(p, i);
        if (p.classes[i] == vir::VirClassF64 && bytes == 8) {
            pieces[i] =
                load({.address = at, .scalar = Scalar::F64, .align = a});
            continue;
        }
        /* (an SSE piece of less than 8 bytes is a float's: F32 above) */
        Value word = integer(vir::Type::I64, 0);
        uint64_t done = 0;
        while (done < bytes) {
            uint64_t step = 8;
            while (step > bytes - done)
                step /= 2;
            static constexpr std::array<Scalar, 4> by_size = {
                Scalar::U8, Scalar::U16, Scalar::U32, Scalar::U64};
            Scalar s = by_size[log2_of(static_cast<uint32_t>(step))];
            uint32_t part_align = a;
            while (part_align > 1 && done % part_align)
                part_align /= 2;
            if (part_align > step)
                part_align = static_cast<uint32_t>(step);
            Value part =
                load({.address = offset(at, static_cast<int64_t>(done)),
                      .scalar = s,
                      .align = part_align});
            part = convert(part, s, Scalar::U64);
            if (done)
                part = binary(
                    Binary::Shl, part,
                    integer(vir::Type::I64, static_cast<int64_t>(done * 8)),
                    false, false);
            word = binary(Binary::Or, word, part, false, false);
            done += step;
        }
        pieces[i] = word;
        if (p.classes[i] == vir::VirClassF64)
            pieces[i] = bitcast(word, vir::Type::F64);
    }
}

void FunctionBuilder::store_pieces(const Passing &p, Value address,
                                   uint32_t align, const Value *pieces)
{
    if (p.bits) {
        store_bits(p, address, pieces);
        return;
    }
    for (uint32_t i = 0; p.part_bytes && i < p.pieces; i++)
        copy(offset(address, int64_t{i} * p.part_bytes), align, pieces[i],
             p.part_bytes, p.part_bytes);
    if (p.part_bytes)
        return;
    if (p.widened_lane) {
        Value held = slot(8, 8);
        store({.address = held, .scalar = Scalar::F64, .align = 8}, pieces[0]);
        copy_widened(p, address, held, align, false);
        return;
    }
    for (uint32_t i = 0; i < p.pieces; i++) {
        Value at = offset(address, static_cast<int64_t>(p.offsets[i]));
        uint32_t a = align;
        while (a > 1 && p.offsets[i] % a)
            a /= 2;
        if (uint32_t bytes = vector_piece_bytes(p.classes[i])) {
            if (a >= 8) {
                store_vector(at, pieces[i], a);
                continue;
            }
            Value held = slot(bytes, bytes);
            store_vector(held, pieces[i], bytes);
            copy(at, a, held, bytes, bytes);
            continue;
        }
        if (p.classes[i] == vir::VirClassF32) {
            if (p.size - p.offsets[i] < 4) {
                Value held = slot(4, 4);
                store({.address = held, .scalar = Scalar::F32, .align = 4},
                      pieces[i]);
                copy(at, a, held, 4, p.size - p.offsets[i]);
                continue;
            }
            store({.address = at, .scalar = Scalar::F32, .align = a},
                  pieces[i]);
            continue;
        }
        uint64_t bytes = piece_bytes(p, i);
        if (p.classes[i] == vir::VirClassF64 && bytes == 8) {
            store({.address = at, .scalar = Scalar::F64, .align = a},
                  pieces[i]);
            continue;
        }
        /* (an SSE piece of 5 to 7 bytes, a class of three halves: its bits
           as an integer, which the shifts take) */
        Value whole = bitcast(pieces[i], vir::Type::I64);
        uint64_t done = 0;
        while (done < bytes) {
            uint64_t step = 8;
            while (step > bytes - done)
                step /= 2;
            static constexpr std::array<Scalar, 4> by_size = {
                Scalar::U8, Scalar::U16, Scalar::U32, Scalar::U64};
            Scalar s = by_size[log2_of(static_cast<uint32_t>(step))];
            uint32_t part_align = a;
            while (part_align > 1 && done % part_align)
                part_align /= 2;
            if (part_align > step)
                part_align = static_cast<uint32_t>(step);
            Value part = whole;
            if (done)
                part = binary(
                    Binary::Shr, part,
                    integer(vir::Type::I64, static_cast<int64_t>(done * 8)),
                    false, false);
            store({.address = offset(at, static_cast<int64_t>(done)),
                   .scalar = s,
                   .align = part_align},
                  convert(part, Scalar::U64, s));
            done += step;
        }
    }
}

void FunctionBuilder::return_pieces(const Passing &p, const Value *pieces)
{
    if (exit_hook)
        hook(exit_hook, hooked);
    /* (a result of seven lanes) */
    std::array<uint32_t, 8> words = {};
    uint32_t n = 0;
    if (p.kind == Passing::Kind::Registers) {
        n = p.pieces;
        for (uint32_t i = 0; i < n; i++)
            words[1 + i] = pieces[i].id;
    }
    words[0] = n;
    emit<vir::Op::Ret>(0, vir::Extra{vir::extra_add(f, words.data(), 1 + n)});
    terminated = true;
}

void FunctionBuilder::call(Value callee, Signature &signature,
                           const Value *arguments, uint32_t count,
                           const Passing *result, Value *results)
{
    vir::Type t = vir::Type::Void;
    uint32_t pieces = 0;
    if (result && result->kind == Passing::Kind::Registers && result->pieces) {
        pieces = result->pieces;
        t = class_type(result->classes[0]);
        if (pieces > 1)
            t = vir::Type::Multi;
    }
    Value c = call_instruction(t, callee, signature, arguments, count);
    if (pieces == 1)
        results[0] = c;
    for (uint32_t i = 0; pieces > 1 && i < pieces; i++) {
        vir::Type pt = class_type(result->piece_class(i));
        results[i] = emit<vir::Op::Proj>(pt, 0, c, i);
    }
}

void FunctionBuilder::named_label(Label l, uint32_t reference)
{
    named_labels.push_back(l.id);
    named.references.push_back(reference);
}

void FunctionBuilder::indirect_branch(Value address)
{
    if (!dispatch.id) {
        dispatch = label();
        dispatch_address = slot(8, 8);
    }
    store({.address = dispatch_address, .scalar = Scalar::Ptr, .align = 8},
          address);
    branch(dispatch);
}

void FunctionBuilder::take_named_blocks(NamedBlocks &out)
{
    out.references.clear();
    for (unsigned int reference : named.references)
        out.references.push_back(reference);
    out.dispatches = dispatch.id != 0;
}

bool FunctionBuilder::labels_resolve()
{
    /* every target placed and VIR within its limits before anything is
       rewritten, so a refusal leaves the function as built */
    for (int rewrite = 0; rewrite < 2; rewrite++) {
        for (unsigned int terminator : terminators) {
            vir::Insn &in = f->insns[terminator];
            std::array<uint32_t *, 2> targets = {&in.a, nullptr};
            if (in.op == vir::Op::Asmgoto) {
                uint32_t *list = &f->extra[in.c];
                for (uint32_t i = 0; i <= list[0]; i++) {
                    uint32_t block = label_blocks[list[1 + i] - 1];
                    if (!block)
                        return false;
                    if (rewrite)
                        list[1 + i] = block - 1;
                }
                continue;
            }
            if (in.op == vir::Op::Switch) {
                uint32_t *list = &f->extra[in.c];
                uint32_t stride = vir::switch_stride(f->insns[in.a].type);
                for (uint32_t i = 0; i < list[0]; i++) {
                    uint32_t *arm = &list[1 + i * stride + stride - 1];
                    uint32_t block = label_blocks[*arm - 1];
                    if (!block)
                        return false;
                    if (rewrite)
                        *arm = block - 1;
                }
                targets = {&in.b, nullptr};
            }
            if (in.op == vir::Op::Ibr) {
                uint32_t *list = &f->extra[in.c];
                for (uint32_t i = 0; i < list[0]; i++) {
                    uint32_t block = label_blocks[list[1 + i] - 1];
                    if (!block)
                        return false;
                    if (rewrite) {
                        list[1 + i] = block - 1;
                        f->blocks[block - 1].flags |= vir::VirBlockFlagAddr;
                    }
                }
                continue;
            }
            if (in.op == vir::Op::Brif)
                targets = {&in.b, &in.c};
            if (in.op == vir::Op::Invoke) {
                uint32_t *list = &f->extra[in.c];
                targets = {&list[1 + list[0]], &list[2 + list[0]]};
            }
            for (uint32_t *t : targets) {
                if (!t)
                    continue;
                uint32_t block = label_blocks[*t - 1];
                if (!block)
                    return false;
                if (rewrite)
                    *t = block - 1;
            }
        }
        if (!rewrite && vir::is_failed())
            return false;
    }
    return true;
}

void FunctionBuilder::join_returns()
{
    common::vector<uint32_t> returns;
    for (const vir::Block &block : f->blocks_range()) {
        if (!block.insn_count)
            continue;
        const uint32_t last = block.first + block.insn_count - 1;
        const vir::Insn &end = f->insns[last];
        if (end.op != vir::Op::Ret || f->extra[end.c] != 1)
            continue;
        /* (what a musttail call gives is returned behind it) */
        if (block.insn_count > 1 && vir::op_is_call(f->insns[last - 1].op) &&
            (f->insns[last - 1].flags & vir::VirInsnFlagCallMusttail))
            continue;
        returns.push_back(last);
    }
    if (returns.size() < 2)
        return;
    const uint16_t flags = f->insns[returns[0]].flags;
    const vir::Type type = f->insns[f->extra[f->insns[returns[0]].c + 1]].type;
    for (const uint32_t at : returns)
        if (f->insns[at].flags != flags)
            return;
    const Label exit = label();
    for (const uint32_t at : returns) {
        /* (a return's list is how many, then the values: a jump's is the values) */
        const uint32_t values = f->insns[at].c + 1;
        f->insns[at] = {.op = vir::Op::Br,
                        .type = vir::Type::Void,
                        .a = exit.id,
                        .c = values};
        terminators.push_back(at);
    }
    place(exit);
    const Value joined = emit<vir::Op::Bparam>(type, 0);
    f->blocks[f->block_count - 1].parameter_count = 1;
    std::array<uint32_t, 2> words = {1, joined.id};
    emit<vir::Op::Ret>(flags, vir::Extra{vir::extra_add(f, words.data(), 2)});
    terminated = true;
}

bool FunctionBuilder::finish()
{
    /* (a second return of __builtin_setjmp finds each local as it was last written, on no path from there) */
    if (returns_again)
        for (uint32_t s = 0; s < f->slot_count; s++)
            f->slot[s].flags |= vir::VirSlotFlagPinned;
    if (dispatch.id) {
        if (!terminated)
            return false;
        place(dispatch);
    }
    /* (a computed goto in a function that takes no label's address goes nowhere) */
    if (dispatch.id && named_labels.empty())
        trap();
    if (dispatch.id && !named_labels.empty()) {
        Value to = load(
            {.address = dispatch_address, .scalar = Scalar::Ptr, .align = 8});
        uint32_t count = named_labels.size();
        uint32_t list = vir::extra_add(f, &count, 1);
        for (uint32_t k = 0; k < count; k++)
            vir::extra_add(f, &named_labels[k], 1);
        terminate(emit<vir::Op::Ibr>(0, to, vir::Extra{list}));
    }
    if (!terminated)
        return false; /* (the front end ends every path) */
    if (!labels_resolve())
        return false;
    if (frame_header)
        return frame_conversion(f, frame_header, stack_slots, &frame_bytes);
    empty_blocks_thread(f);
    return vir::canon(f);
}

/* a block with nothing in it that only jumps on: its predecessors jump on directly */
void empty_blocks_thread(vir::Function *f)
{
    if (f->debug_value_count)
        vir::debug_values_sort(f);
    for (uint32_t b = 0; b < f->block_count; b++) {
        vir::Insn *t =
            &f->insns[f->blocks[b].first + f->blocks[b].insn_count - 1];
        vir::OperandIterator it = {};
        uint32_t *to = nullptr;

        /* (an invoke's normal block has it as its only predecessor; its unwind block is a pad; an asm goto's
           targets are its own, and a computed goto's the labels whose address is taken) */
        if (!f->blocks[b].insn_count || t->op == vir::Op::Ibr ||
            t->op == vir::Op::Invoke || t->op == vir::Op::Asmgoto)
            continue;
        it = vir::operand_iterator(f, t, true);
        while ((to = vir::operand_iterator_next(&it)))
            for (int hop = 0; hop < 64 && *to; hop++) {
                const vir::Block &q = f->blocks[*to];
                const vir::Insn &jump = f->insns[q.first];
                /* (-g: a scope that ends in it keeps it) */
                const vir::DebugValue *begin = f->debug_values;
                const vir::DebugValue *end = begin + f->debug_value_count;
                const vir::DebugValue *at = std::lower_bound(
                    begin, end, q.first,
                    [](const vir::DebugValue &d, uint32_t first) {
                        return d.before < first;
                    });

                /* (a marked back edge is delete-loops'
                   to read) */
                if (q.insn_count != 1 || q.pad ||
                    (at != end && at->before == q.first) ||
                    jump.op != vir::Op::Br ||
                    (jump.flags & vir::VirInsnFlagFinite) || jump.a == *to ||
                    f->blocks[jump.a].parameter_count)
                    break;
                *to = jump.a;
            }
    }
}

void FunctionBuilder::mark_cold_blocks()
{
    cold_blocks_mark(f);
}

void cold_blocks_mark(vir::Function *f)
{
    bool any = false;

    for (const vir::Block &block : f->blocks_range()) {
        if (!block.insn_count)
            continue;
        const vir::Insn &end = f->insns[block.first + block.insn_count - 1];
        any =
            any || end.op == vir::Op::Trap ||
            (block.flags & vir::VirBlockFlagLpad) ||
            (end.op == vir::Op::Brif &&
             (end.flags & (vir::VirInsnFlagLikely | vir::VirInsnFlagUnlikely)));
    }
    if (!any)
        return;
    vir::PassContext pass = {};
    vir::cold_blocks_run(f, &pass);
}

/* ---- prebuilt functions ---- */

/* (zeroed memory is an empty vector: no constructor runs) */
PrebuiltFunctions *PrebuiltFunctions::create(vir::Target target)
{
    auto *p =
        static_cast<PrebuiltFunctions *>(calloc(1, sizeof(PrebuiltFunctions)));
    if (!p)
        common::out_of_memory();
    vir::unit_init(&p->unit);
    p->unit.version = 1;
    p->unit.target = target;
    return p;
}

void PrebuiltFunctions::destroy(PrebuiltFunctions *p)
{
    if (!p)
        return;
    vir::unit_free(&p->unit);
    p->~PrebuiltFunctions();
    free(p);
}

template <class Stream> void PrebuiltFunctions::records(Stream &stream)
{
    stream(always_inline, are_reduced);
    stream.elements(written);
    stream.elements(by_symbol);
    stream.elements(inline_costs);
    stream.elements(optimized_costs);
    stream.elements(optimized_times);
    stream.elements(returns_twice);
    stream.elements(labels);
    stream.elements(events);
    stream.elements(signatures);
    stream.elements(signature_starts);
    stream.elements(debug_words);
    stream.elements(debug_starts);
}

void PrebuiltFunctions::write(common::RecordWriter &stream)
{
    records(stream);
    vir::unit_write(stream.out, &unit);
}

const char *PrebuiltFunctions::read(common::RecordReader &stream)
{
    records(stream);
    if (!stream.ok)
        return "a damaged unit";
    vir::unit_free(&unit);
    vir::unit_init(&unit);
    const char *wrong = vir::unit_read(&unit, stream.at, stream.left);
    stream.take(stream.left);
    return wrong;
}

uint32_t PrebuiltFunctions::label_entry(uint32_t s) const
{
    for (uint32_t i = 0; i < labels.size(); i += 3 + labels[i + 1])
        if (labels[i] == s)
            return i + 1;
    return 0;
}

uint32_t PrebuiltFunctions::label_count(uint32_t s) const
{
    uint32_t at = label_entry(s);
    if (!at)
        return 0;
    return labels[at];
}

uint32_t PrebuiltFunctions::label_reference(uint32_t s, uint32_t k) const
{
    return labels[label_entry(s) + 2 + k];
}

bool PrebuiltFunctions::dispatches(uint32_t s) const
{
    uint32_t at = label_entry(s);
    return at && labels[at + 1];
}

const uint32_t *PrebuiltFunctions::debug_events(uint32_t s,
                                                uint32_t &count) const
{
    for (uint32_t i = 0; i < events.size(); i += 2 + events[i + 1])
        if (events[i] == s) {
            count = events[i + 1];
            return &events[i + 2];
        }
    count = 0;
    return nullptr;
}

void PrebuiltFunctions::prune_entries(common::vector<uint32_t> *entries,
                                      uint32_t fixed,
                                      const common::vector<uint8_t> &kept)
{
    uint32_t to = 0;
    for (uint32_t i = 0; i < entries->size();) {
        const uint32_t words = fixed + (*entries)[i + 1];
        if (kept[(*entries)[i]]) {
            memmove(&(*entries)[to], &(*entries)[i], words * sizeof(uint32_t));
            to += words;
        }
        i += words;
    }
    entries->resize(to);
}

void PrebuiltFunctions::prune(const common::vector<uint8_t> &kept)
{
    common::Owned<common::vector<uint8_t>> kept_functions;
    kept_functions.resize(unit.functions.size());
    for (uint32_t s = 0; s < by_symbol.size(); s++)
        if (by_symbol[s] && kept[s])
            kept_functions[by_symbol[s] - 1] = 1;
    /* the new places, plus 1 */
    common::Owned<common::vector<uint32_t>> places;
    places.resize(kept_functions.size());
    uint32_t to = 0;
    for (uint32_t i = 0; i < kept_functions.size(); i++) {
        if (!kept_functions[i])
            continue;
        inline_costs[to] = inline_costs[i];
        optimized_costs[to] = optimized_costs[i];
        optimized_times[to] = optimized_times[i];
        returns_twice[to] = returns_twice[i];
        places[i] = ++to;
    }
    inline_costs.resize(to);
    optimized_costs.resize(to);
    optimized_times.resize(to);
    returns_twice.resize(to);
    for (uint32_t &function : by_symbol)
        if (function)
            function = places[function - 1];
    vir::unit_functions_keep(&unit, kept_functions);
    prune_entries(&labels, 3, kept);
    prune_entries(&events, 2, kept);
    for (uint32_t s = 0; s < debug_starts.size(); s++)
        if (!kept[s])
            debug_starts[s] = 0;
}

void PrebuiltFunctions::debug_state_set(uint32_t s,
                                        const common::vector<uint32_t> &words)
{
    if (debug_starts.size() <= s)
        debug_starts.resize(s + 1);
    debug_starts[s] = debug_words.size() + 1;
    debug_words.append_range(words);
}

void PrebuiltFunctions::locations_append(common::vector<uint32_t> *out) const
{
    for (const vir::Function &f : unit.functions)
        for (uint32_t i = 0; i < f.location_count; i++)
            out->push_back(f.locations[i].source_location);
    for (uint32_t i = 0; i < events.size(); i += 2 + events[i + 1])
        for (uint32_t k = 0; k < events[i + 1]; k++) {
            const uint32_t event = events[i + 2 + k];
            if (event >> 28 == debug_event::Position)
                out->push_back(event & 0xfffffffU);
        }
}

void PrebuiltFunctions::add(uint32_t s, const vir::Function *f,
                            const NamedBlocks &named)
{
    if (!named.debug_events.empty()) {
        events.push_back(s);
        events.push_back(named.debug_events.size());
        for (unsigned int debug_event : named.debug_events)
            events.push_back(debug_event);
    }
    if (!named.references.empty()) {
        labels.push_back(s);
        labels.push_back(named.references.size());
        labels.push_back(static_cast<uint32_t>(named.dispatches));
        for (unsigned int reference : named.references)
            labels.push_back(reference);
    }
    while (by_symbol.size() <= s)
        by_symbol.push_back(0);
    while (written.size() <= s)
        written.push_back(0);
    written[s] = static_cast<uint8_t>(
        (written[s] & 4U) | static_cast<unsigned>(named.unprotected) << 1 |
        static_cast<unsigned>(named.stays) << 3);
    vir::function_save(&unit, f, s);
    by_symbol[s] = unit.functions.size();
    returns_twice.push_back(0);
    optimized_costs.push_back(UINT32_MAX);
    optimized_times.push_back(UINT32_MAX);
    inline_costs.push_back(vir::inline_cost(&unit.functions.back()));
}

void PrebuiltFunctions::signature_note(uint32_t s, const uint32_t *words,
                                       uint32_t count)
{
    while (signature_starts.size() <= s)
        signature_starts.push_back(0);
    if (signature_starts[s])
        return;
    signature_starts[s] = signatures.size() + 1;
    for (uint32_t i = 0; i < count; i++)
        signatures.push_back(words[i]);
}

const uint32_t *PrebuiltFunctions::signature(uint32_t s) const
{
    if (const vir::Function *f = find(s))
        return &f->extra[f->signature];
    if (s >= signature_starts.size() || !signature_starts[s])
        return nullptr;
    return &signatures[signature_starts[s] - 1];
}

void PrebuiltFunctions::reduced_set(uint32_t s, const vir::Function *f,
                                    uint32_t cost)
{
    const uint32_t at = by_symbol[s] - 1;
    vir::function_store(&unit, at, f);
    returns_twice[at] = 0;
    optimized_costs[at] = cost;
    inline_costs[at] = vir::inline_cost(&unit.functions[at]);
}

bool PrebuiltFunctions::unprotected(uint32_t s) const
{
    return s < written.size() && (written[s] & 2);
}

void PrebuiltFunctions::inline_written_note(uint32_t s)
{
    while (written.size() <= s)
        written.push_back(0);
    written[s] |= 4;
}

bool PrebuiltFunctions::inline_written(uint32_t s) const
{
    return s < written.size() && (written[s] & 4);
}

bool PrebuiltFunctions::load(uint32_t s, vir::Function *f) const
{
    if (s >= by_symbol.size() || !by_symbol[s])
        return false;
    vir::function_load(f, &unit, by_symbol[s] - 1);
    return true;
}

} // namespace codegen::gen
