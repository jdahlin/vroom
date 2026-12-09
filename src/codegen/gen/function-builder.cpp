/* function-builder.cpp: VIR built directly from a front end's calls
   (include/codegen/gen.h; doc/PLAN-cxx-vir.md CV1) */
#include <array>
#include <bit>
#include <stdlib.h>
#include <string.h>

#include "codegen/gen.h"
#include "common/fail.h"

namespace codegen::gen
{

template <class T> Array<T>::~Array()
{
    free(items);
}

template <class T> void Array<T>::push(const T &x)
{
    if (count == capacity) {
        uint32_t grown = 16;
        if (capacity)
            grown = capacity * 2;
        auto *p = static_cast<T *>(realloc(items, sizeof(T) * grown));
        if (!p)
            common::out_of_memory();
        items = p;
        capacity = grown;
    }
    items[count++] = x;
}

template class Array<uint32_t>;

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
    case Scalar::I64:
    case Scalar::U64:
        return vir::Type::I64;
    default:
        return vir::Type::I32;
    }
}

/* the type a scalar has as a register piece of a signature (9.1): VC_INT's
   is i64 or ptr */
static vir::Type piece_type(Scalar s)
{
    if (scalar_is_float(s) || s == Scalar::Ptr)
        return scalar_type(s);
    return vir::Type::I64;
}

static uint32_t log2_of(uint32_t n)
{
    return static_cast<uint32_t>(std::countr_zero(n));
}

/* ---- signatures (SPEC-vir.md 9) ---- */

void Signature::group(Array<uint32_t> &out, Scalar s, uint32_t flags)
{
    uint32_t piece = vir::VirClassInt;
    if (s == Scalar::F32)
        piece = vir::VirClassF32;
    else if (s == Scalar::F64)
        piece = vir::VirClassF64;
    out.push(VIR_GROUP_WORD0(vir::VirGroupReg, 1, piece, 0, 0, 0, flags));
    /* (the size and alignment its stack slot takes when the registers run
       out: Apple's arm64 packs scalars by them) */
    uint32_t size = scalar_size(s);
    out.push(VIR_GROUP_WORD1(size, log2_of(size)));
}

void Signature::group(Array<uint32_t> &out, const Passing &p, bool result,
                      uint32_t flags)
{
    switch (p.kind) {
    case Passing::Kind::Registers: {
        if (p.x87)
            flags |= vir::GROUP_X87;
        out.push(VIR_GROUP_WORD0(vir::VirGroupReg, p.pieces, p.classes[0],
                                 p.classes[1], p.classes[2], p.classes[3],
                                 flags));
        /* (no pieces: an empty group, which has no size) */
        if (!p.pieces) {
            out.push(VIR_GROUP_WORD1(0, 0));
            return;
        }
        /* (a record on the stack takes whole words) */
        uint64_t size = (p.size + 7) & ~static_cast<uint64_t>(7);
        if (p.scalar)
            size = p.size;
        out.push(VIR_GROUP_WORD1(size, log2_of(p.align)));
        return;
    }
    case Passing::Kind::Memory:
    case Passing::Kind::Result: {
        uint32_t kind = vir::VirGroupMem;
        if (result)
            kind = vir::VirGroupSret;
        out.push(VIR_GROUP_WORD0(kind, 0, 0, 0, 0, 0, flags));
        out.push(VIR_GROUP_WORD1(p.size, log2_of(p.align)));
        return;
    }
    }
}

void Signature::result(Scalar s)
{
    Array<uint32_t> words;
    group(words, s, 0);
    result_words = {words[0], words[1]};
    has_result = true;
}

void Signature::result(const Passing &p)
{
    Array<uint32_t> words;
    group(words, p, true);
    result_words = {words[0], words[1]};
    has_result = true;
}

void Signature::parameter(const Passing &p, bool unnamed)
{
    uint32_t flags = 0;
    if (unnamed)
        flags = VIR_GROUP_UNNAMED;
    group(argument_words, p, false, flags);
    groups++;
}

void Signature::parameter(Scalar s, bool unnamed)
{
    uint32_t flags = 0;
    if (unnamed)
        flags = VIR_GROUP_UNNAMED;
    group(argument_words, s, flags);
    groups++;
}

const uint32_t *Signature::words(uint32_t *count)
{
    built.clear();
    built.push(VIR_SIGNATURE_HEADER(groups, is_variadic));
    if (has_result) {
        built.push(result_words[0]);
        built.push(result_words[1]);
    } else {
        built.push(VIR_GROUP_WORD0(vir::VirGroupNone, 0, 0, 0, 0, 0, 0));
        built.push(0);
    }
    for (uint32_t i = 0; i < argument_words.size(); i++)
        built.push(argument_words[i]);
    *count = built.size();
    return built.data();
}

/* ---- the function ---- */

FunctionBuilder::FunctionBuilder(vir::Function *function, vir::Target target,
                                 uint32_t symbol, Signature &signature)
    : f(function)
{
    x86_64 = target == vir::Target::X8664linux;
    aapcs_list = target == vir::Target::A64Linux;
    vir::function_begin(f, target, symbol, 0);
    uint32_t n = 0;
    const uint32_t *w = signature.words(&n);
    f->signature = vir::extra_add(f, w, n);
    open_block();
}

void FunctionBuilder::variadic()
{
    f->flags |= vir::VirFunctionFlagVariadic;
}

void FunctionBuilder::start_list(Value list)
{
    insn(vir::Op::VaStart, vir::Type::Void, 0, list.id, 0, 0);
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

Value FunctionBuilder::next_argument(Value list, const Passing &p)
{
    if (x86_64)
        return next_argument_x64(list, p);
    if (f->target == vir::Target::A64Darwin)
        return next_argument_darwin(list, p);
    if (aapcs_list)
        return next_argument_a64(list, p);
    return {};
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
    Value area = offset(load(list_field(list, top, Scalar::Ptr)),
                        convert(at, Scalar::I32, Scalar::I64));
    if (floating) {
        /* each member of a homogeneous aggregate from its own register's
           16 bytes */
        Value whole = slot((size + 15) & ~uint64_t{15}, 16);
        for (uint32_t i = 0; i < p.pieces; i++)
            copy(offset(whole, int64_t{p.offsets[i]}), 1,
                 offset(area, 16 * int64_t{i}), 8, list_piece_bytes(p, i));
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
            copy(offset(whole, int64_t{p.offsets[i]}), 1,
                 offset(area, convert(at, Scalar::U32, Scalar::I64)), 8,
                 list_piece_bytes(p, i));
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

Value FunctionBuilder::bits(vir::Op op, Value a, uint16_t flags)
{
    return {insn(op, a.type, flags, a.id, 0, 0), a.type};
}

Value FunctionBuilder::constant_p(Value a)
{
    return {insn(vir::Op::ConstantP, vir::Type::I32, 0, a.id, 0, 0),
            vir::Type::I32};
}

Value FunctionBuilder::atomic_load(const Place &p)
{
    vir::Type t = scalar_type(p.scalar);
    return {insn(vir::Op::Aload, t, memory_flags(p), p.address.id, 0, 0), t};
}

void FunctionBuilder::atomic_store(const Place &p, Value v)
{
    insn(vir::Op::Astore, vir::Type::Void, memory_flags(p), p.address.id, v.id,
         0);
}

Value FunctionBuilder::atomic_exchange(const Place &p, Value v)
{
    return {
        insn(vir::Op::Axchg, v.type, memory_flags(p), p.address.id, v.id, 0),
        v.type};
}

Value FunctionBuilder::atomic_add(const Place &p, Value v)
{
    return {
        insn(vir::Op::Axadd, v.type, memory_flags(p), p.address.id, v.id, 0),
        v.type};
}

Value FunctionBuilder::atomic_compare_exchange(const Place &p, Value expected,
                                               Value desired)
{
    return {insn(vir::Op::Acas, expected.type, memory_flags(p), p.address.id,
                 expected.id, desired.id),
            expected.type};
}

Value FunctionBuilder::multiply_high(Value a, Value b, bool is_signed)
{
    vir::Op op = vir::Op::Umulhi;
    if (is_signed)
        op = vir::Op::Smulhi;
    return {insn(op, vir::Type::I64, 0, a.id, b.id, 0), vir::Type::I64};
}

Value FunctionBuilder::bitcast(Value a, vir::Type to)
{
    if (a.type == to)
        return a;
    return {insn(vir::Op::Bitcast, to, 0, a.id, 0, 0), to};
}

Value FunctionBuilder::x87(vir::Type t, Value a, Value b, uint32_t code)
{
    return {insn(vir::Op::X87, t, 0, a.id, b.id, code), t};
}

Value FunctionBuilder::half_extend(Value a, vir::Type to)
{
    return {insn(vir::Op::Hext, to, 0, a.id, 0, 0), to};
}

Value FunctionBuilder::half_round(Value a)
{
    return {insn(vir::Op::Htrunc, vir::Type::I32, 0, a.id, 0, 0),
            vir::Type::I32};
}

void FunctionBuilder::fence()
{
    insn(vir::Op::Afence, vir::Type::Void, 0, 0, 0, 0);
}

Value FunctionBuilder::frame_address(uint32_t level)
{
    return {insn(vir::Op::Frameaddr, vir::Type::Ptr, 0, level, 0, 0),
            vir::Type::Ptr};
}

Value FunctionBuilder::return_address(uint32_t level)
{
    return {insn(vir::Op::Retaddr, vir::Type::Ptr, 0, level, 0, 0),
            vir::Type::Ptr};
}

void FunctionBuilder::open_block()
{
    vir::block_add(f, 0);
    terminated = false;
}

uint32_t FunctionBuilder::insn(vir::Op op, vir::Type t, uint32_t flags,
                               uint32_t a, uint32_t b, uint32_t c)
{
    /* code after a return or a jump: a block of its own nothing reaches,
       which canon removes */
    if (terminated)
        open_block();
    return vir::insn_add(f, op, t, flags, a, b, c);
}

void FunctionBuilder::terminate(uint32_t i)
{
    terminators.push(i);
    terminated = true;
}

Value FunctionBuilder::parameter(uint32_t g, Scalar s)
{
    vir::Type t = piece_type(s);
    return {insn(vir::Op::Param, t, 0, g, 0, 0), t};
}

/* a scalar from its signature piece (an integer in a whole register) */
Value FunctionBuilder::to_piece(Value v, Scalar s)
{
    if (scalar_is_float(s) || s == Scalar::Ptr)
        return v;
    Scalar wide = Scalar::U64;
    if (scalar_is_signed(s))
        wide = Scalar::I64;
    return convert(v, s, wide);
}

Value FunctionBuilder::from_piece(Value v, Scalar s)
{
    if (scalar_is_float(s) || s == Scalar::Ptr)
        return v;
    return convert(v, Scalar::I64, s);
}

void FunctionBuilder::location(uint32_t at)
{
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
    vir::debug_value_add(f, symbol, 0);
    address.flags = vir::VIR_DEBUG_VALUE_MEMORY;
    address.b = static_cast<uint32_t>(indirect);
    address.c = 0;
    f->debug_values[f->debug_value_count - 1].constant = address;
}

/* only a slot of this many bytes is reused: smaller ones are promoted or coloured */
static constexpr uint64_t SlotReuseMinimum = 256;

void FunctionBuilder::slot_release(Value a)
{
    const vir::Insn &in = f->insns[a.id];

    if (in.op != vir::Op::Slotaddr || f->slot[in.a].size < SlotReuseMinimum)
        return;
    for (uint32_t i = 0; i < released_slots.size(); i++)
        if (released_slots[i] == in.a)
            return;
    released_slots.push(in.a);
}

Value FunctionBuilder::slot(uint64_t size, uint32_t align)
{
    for (uint32_t i = 0; size >= SlotReuseMinimum && i < released_slots.size();
         i++) {
        uint32_t s = released_slots[i];

        if (f->slot[s].size < size || f->slot[s].align < align)
            continue;
        released_slots[i] = released_slots[released_slots.size() - 1];
        released_slots.pop();
        return {
            vir::constant_add(f, vir::Op::Slotaddr, vir::Type::Ptr, s, 0, 0),
            vir::Type::Ptr};
    }
    /* (no proposed frame offset: a hint would overlay slots, SPEC-vir.md 6.8) */
    uint32_t s = vir::slot_add(f, size, align, 0, INT64_MIN);
    return {vir::constant_add(f, vir::Op::Slotaddr, vir::Type::Ptr, s, 0, 0),
            vir::Type::Ptr};
}

Value FunctionBuilder::stack_allocate(Value bytes)
{
    return {insn(vir::Op::Alloca, vir::Type::Ptr, 0, bytes.id, 0, 0),
            vir::Type::Ptr};
}

Value FunctionBuilder::inline_assembly(uint32_t statement,
                                       const uint32_t *words, uint32_t count,
                                       vir::Type t)
{
    uint32_t list = vir::extra_add(f, words, count);
    return {insn(vir::Op::Asm, t, 0, statement, list, 0), t};
}

void FunctionBuilder::stencil(uint32_t record, Value block)
{
    /* rdi in (register 7); every caller-saved register clobbered, as the
       walker's stencils */
    constexpr uint32_t rdi = 7;
    constexpr uint32_t caller_saved = 0x0fc7;
    std::array<uint32_t, 6> words = {
        0, 1, rdi << 8, block.id, caller_saved, UINT32_MAX};
    /* (VIR_ASM_STENCIL: record is not an asm statement's) */
    inline_assembly(1U << 31 | record, words.data(), 6, vir::Type::Void);
}

Value FunctionBuilder::asm_result(Value statement, vir::Type t, uint32_t k)
{
    return {insn(vir::Op::Proj, t, 0, statement.id, k, 0), t};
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
    terminate(insn(vir::Op::Asmgoto, vir::Type::Void, 0, statement, list, at));
}

Value FunctionBuilder::stack_save()
{
    return {insn(vir::Op::Stacksave, vir::Type::Ptr, 0, 0, 0, 0),
            vir::Type::Ptr};
}

void FunctionBuilder::drop(Value v)
{
    f->insns[v.id] = vir::Insn{.op = vir::Op::Nop, .type = vir::Type::Void};
}

void FunctionBuilder::stack_restore(Value saved)
{
    insn(vir::Op::Stackrestore, vir::Type::Void, 0, saved.id, 0, 0);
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
        bits = std::bit_cast<uint32_t>(static_cast<float>(value));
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

uint16_t FunctionBuilder::memory_flags(const Place &p) const
{
    uint32_t flags = log2_of(scalar_size(p.scalar)) | log2_of(p.align) << 4;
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
    return piece;
}

Value FunctionBuilder::load(const Place &p)
{
    if (p.width && p.unit == 9) {
        /* a field of up to 64 bits that spans 9 bytes: the low 8 bytes
           shifted down, the last byte shifted up above them */
        Place low = p;
        low.scalar = Scalar::U64;
        low.width = 0;
        low.unit = 0;
        Place high = low;
        high.address = offset(p.address, 8);
        high.scalar = Scalar::U8;
        Value joined = binary(
            Binary::Or,
            binary(Binary::Shr, load(low), integer(vir::Type::I64, p.shift),
                   false, false),
            binary(Binary::Shl, convert(load(high), Scalar::U8, Scalar::U64),
                   integer(vir::Type::I64, 64 - p.shift), false, false),
            false, false);
        bool is_signed = scalar_is_signed(p.scalar);
        Value top = binary(Binary::Shl, joined,
                           integer(vir::Type::I64, 64 - p.width), false, false);
        Value down =
            binary(Binary::Shr, top, integer(vir::Type::I64, 64 - p.width),
                   is_signed, false);
        Scalar wide = Scalar::U64;
        if (is_signed)
            wide = Scalar::I64;
        return convert(down, wide, p.scalar);
    }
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
    /* (an integer narrower than its register is loaded into an i64, extended
       as its type says, then truncated: the form the walker gives the
       simplifier) */
    if (!scalar_is_float(p.scalar) && p.scalar != Scalar::Ptr &&
        t == vir::Type::I32) {
        if (scalar_is_signed(p.scalar))
            flags |= vir::VirInsnFlagMs;
        Value wide = {
            insn(vir::Op::Load, vir::Type::I64, flags, p.address.id, 0, 0),
            vir::Type::I64};
        return {insn(vir::Op::Trunc, vir::Type::I32, 0, wide.id, 0, 0),
                vir::Type::I32};
    }
    return {insn(vir::Op::Load, t, flags, p.address.id, 0, 0), t};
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
    return {insn(vir::Op::Load, t, vector_flags(t, align), address.id, 0, 0),
            t};
}

void FunctionBuilder::store_vector(Value address, Value v, uint32_t align)
{
    insn(vir::Op::Store, vir::Type::Void, vector_flags(v.type, align),
         address.id, v.id, 0);
}

Value FunctionBuilder::x86(vir::Type t, Value a, Value b, uint32_t code)
{
    return {insn(vir::Op::X86, t, 0, a.id, b.id, code), t};
}

bool FunctionBuilder::is_constant(Value v) const
{
    /* constant_count is 0 until canon: ask the defining instruction */
    return v.id < f->insn_count && vir::opcode_is_constant(f->insns[v.id].op);
}

Value FunctionBuilder::bit_select(vir::Type t, Value mask, Value x, Value y)
{
    return {insn(vir::Op::Vbitsel, t, 0, mask.id, x.id, y.id), t};
}

Value FunctionBuilder::splat(Value v)
{
    return {insn(vir::Op::Vsplat, vir::Type::I64x2, 0, v.id, 0, 0),
            vir::Type::I64x2};
}

Value FunctionBuilder::low_lane(Value v)
{
    uint32_t zero = insn(vir::Op::Vsplat, vir::Type::I32x4, 0,
                         integer(vir::Type::I32, 0).id, 0, 0);
    return {insn(vir::Op::Vinsert, vir::Type::I32x4, 0, zero, v.id, 0),
            vir::Type::I32x4};
}

void FunctionBuilder::store(const Place &p, Value v)
{
    if (p.width && p.unit == 9) {
        /* the low 8 bytes take the field's low bits, the last byte the
           rest (shift + width - 64 of them) */
        uint64_t ones = ~uint64_t{0} >> (64 - p.width);
        uint64_t low_mask = ones << p.shift;
        uint32_t rest = p.shift + p.width - 64;
        uint64_t high_mask = (uint64_t{1} << rest) - 1;
        Value bits = binary(Binary::And, convert(v, p.scalar, Scalar::U64),
                            integer(vir::Type::I64, static_cast<int64_t>(ones)),
                            false, false);
        Place low = p;
        low.scalar = Scalar::U64;
        low.width = 0;
        low.unit = 0;
        Place high = low;
        high.address = offset(p.address, 8);
        high.scalar = Scalar::U8;
        Value new_low = binary(
            Binary::Or,
            binary(Binary::And, load(low),
                   integer(vir::Type::I64, static_cast<int64_t>(~low_mask)),
                   false, false),
            binary(Binary::Shl, bits, integer(vir::Type::I64, p.shift), false,
                   false),
            false, false);
        Value new_high = binary(
            Binary::Or,
            binary(Binary::And, convert(load(high), Scalar::U8, Scalar::U64),
                   integer(vir::Type::I64, static_cast<int64_t>(~high_mask)),
                   false, false),
            binary(Binary::Shr, bits, integer(vir::Type::I64, 64 - p.shift),
                   false, false),
            false, false);
        store(low, new_low);
        store(high, convert(new_high, Scalar::U64, Scalar::U8));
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
            /* (a volatile field that is all of the piece is not read, as
               clang's) */
            uint64_t whole =
                ~uint64_t{0} >> (64 - 8 * scalar_size(piece.scalar));
            Value old = integer(vir::Type::I64, 0);
            if (!p.is_volatile || ((mask >> at) & whole) != whole)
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
    insn(vir::Op::Store, vir::Type::Void, memory_flags(p), p.address.id, v.id,
         0);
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
    if (no_signed_wrap && !is_float &&
        (op == Binary::Add || op == Binary::Sub || op == Binary::Mul))
        flags = vir::VirInsnFlagNsw;
    if ((op == Binary::Div || op == Binary::Rem) && !is_float) {
        Value reduced = divide_by_power_of_two(o, a, b);
        if (reduced.id)
            return reduced;
    }
    return {insn(o, a.type, flags, a.id, b.id, 0), a.type};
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
        return {insn(made, a.type, 0, x.id, right.id, 0), a.type};
    };
    if (o == vir::Op::Udiv)
        return make(vir::Op::Lshr, a, count);
    if (o == vir::Op::Urem)
        return make(vir::Op::And, a, divisor - 1);
    Value sign = make(vir::Op::Ashr, a, width - 1);
    Value bias = make(vir::Op::Lshr, sign, width - count);
    Value biased = {insn(vir::Op::Add, a.type, 0, a.id, bias.id, 0), a.type};
    if (o == vir::Op::Sdiv)
        return make(vir::Op::Ashr, biased, count);
    Value whole = make(vir::Op::And, biased, ~(divisor - 1));
    return {insn(vir::Op::Sub, a.type, 0, a.id, whole.id, 0), a.type};
}

Value FunctionBuilder::negate(Value a)
{
    vir::Op o = vir::Op::Neg;
    if (a.type == vir::Type::F32 || a.type == vir::Type::F64)
        o = vir::Op::Fneg;
    return {insn(o, a.type, 0, a.id, 0, 0), a.type};
}

Value FunctionBuilder::square_root(Value a)
{
    return {insn(vir::Op::Fsqrt, a.type, 0, a.id, 0, 0), a.type};
}

/* the log2 of an alignment as an access's flags hold it: at most 32768 */
static uint32_t access_alignment(uint32_t align)
{
    if (align > 32768)
        align = 32768;
    return log2_of(align);
}

void FunctionBuilder::copy(Value dst, uint32_t dst_align, Value src,
                           uint32_t src_align, uint64_t size)
{
    uint32_t flags =
        access_alignment(dst_align) << 4 | access_alignment(src_align) << 8;
    Value n = integer(vir::Type::I64, static_cast<int64_t>(size));
    insn(vir::Op::Memcpy, vir::Type::Void, flags, dst.id, src.id, n.id);
}

void FunctionBuilder::fill(Value dst, uint32_t align, uint8_t byte,
                           uint64_t size)
{
    uint32_t flags = access_alignment(align) << 4;
    Value b = integer(vir::Type::I32, byte);
    Value n = integer(vir::Type::I64, static_cast<int64_t>(size));
    insn(vir::Op::Memset, vir::Type::Void, flags, dst.id, b.id, n.id);
}

Value FunctionBuilder::offset(Value p, Value bytes)
{
    return {insn(vir::Op::Ptradd, vir::Type::Ptr, 0, p.id, bytes.id, 0),
            vir::Type::Ptr};
}

Value FunctionBuilder::offset(Value p, int64_t bytes)
{
    if (!bytes)
        return p;
    return offset(p, integer(vir::Type::I64, bytes));
}

Value FunctionBuilder::difference(Value a, Value b)
{
    return {insn(vir::Op::Psub, vir::Type::I64, 0, a.id, b.id, 0),
            vir::Type::I64};
}

Value FunctionBuilder::compare(Compare c, Value a, Value b, bool is_signed)
{
    auto code = static_cast<uint32_t>(c);
    if (a.type == vir::Type::F32 || a.type == vir::Type::F64) {
        /* fcmp: 0 oeq, 1 une, 2 olt, 3 ole, 4 ogt, 5 oge: Compare's order */
        return {insn(vir::Op::Fcmp, vir::Type::I32, code, a.id, b.id, 0),
                vir::Type::I32};
    }
    /* icmp: 0 eq, 1 ne, 2-5 signed lt le gt ge, 6-9 unsigned */
    if (c != Compare::Eq && c != Compare::Ne && !is_signed)
        code += 4;
    return {insn(vir::Op::Icmp, vir::Type::I32, code, a.id, b.id, 0),
            vir::Type::I32};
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
        return {insn(o, t, 0, a.id, 0, 0), t};
    }
    /* (x86-64 lowers u2f of 64 bits to f64 only: a float, when the top bit
       is set, is the signed conversion of half the number, the low bit kept
       to round right, doubled) */
    if (x86_64 && t == vir::Type::F32 && !scalar_is_signed(from) &&
        a.type == vir::Type::I64) {
        Value one = integer(vir::Type::I64, 1);
        Value top = compare(Compare::Lt, a, integer(vir::Type::I64, 0), true);
        Value half =
            binary(Binary::Or, binary(Binary::Shr, a, one, false, false),
                   binary(Binary::And, a, one, false, false), false, false);
        Value from_half = {insn(vir::Op::S2f, t, 0, half.id, 0, 0), t};
        Value doubled = {
            insn(vir::Op::Fadd, t, 0, from_half.id, from_half.id, 0), t};
        Value direct = {insn(vir::Op::S2f, t, 0, a.id, 0, 0), t};
        return {insn(vir::Op::Select, t, 0, top.id, doubled.id, direct.id), t};
    }
    if (float_to) {
        vir::Op o = vir::Op::U2f;
        if (scalar_is_signed(from))
            o = vir::Op::S2f;
        return {insn(o, t, 0, a.id, 0, 0), t};
    }
    /* (x86-64 has no f2u to 64 bits: clang's x | (y & x >> 63), x the
       signed conversion and y that of the number less 2^63, whose top bit x
       already has when the number is that large) */
    if (float_from && x86_64 && to == Scalar::U64) {
        Value limit = floating(a.type, 0x1p63);
        Value low = {insn(vir::Op::F2s, t, 0, a.id, 0, 0), t};
        Value less = {insn(vir::Op::Fsub, a.type, 0, a.id, limit.id, 0),
                      a.type};
        Value high = {insn(vir::Op::F2s, t, 0, less.id, 0, 0), t};
        Value large =
            binary(Binary::Shr, low, integer(vir::Type::I64, 63), true, false);
        return binary(Binary::Or, low,
                      binary(Binary::And, high, large, false, false), false,
                      false);
    }
    if (float_from) {
        vir::Type wide = vir::Type::I64;
        vir::Op o = vir::Op::F2u;
        /* (x86-64 has no f2u to 64 bits: a narrower unsigned result is the
           signed one's low bits) */
        if (scalar_is_signed(to) || (x86_64 && scalar_size(to) < 8))
            o = vir::Op::F2s;
        Value w = {insn(o, wide, 0, a.id, 0, 0), wide};
        return convert(w, Scalar::I64, to);
    }
    if (t == vir::Type::Ptr || a.type == vir::Type::Ptr) {
        if (a.type == t)
            return a;
        if (t == vir::Type::Ptr && a.type != vir::Type::I64)
            a = convert(a, from, Scalar::I64);
        if (t == vir::Type::Ptr)
            return {insn(vir::Op::I2p, t, 0, a.id, 0, 0), t};
        Value w = {insn(vir::Op::P2i, vir::Type::I64, 0, a.id, 0, 0),
                   vir::Type::I64};
        return convert(w, Scalar::I64, to);
    }
    /* integers.  A register holds a scalar narrower than it extended as the
       scalar's signedness says.  First the register type: truncated, or
       extended as from says */
    Value v = a;
    if (v.type == vir::Type::I64 && t == vir::Type::I32)
        v = {insn(vir::Op::Trunc, t, 0, v.id, 0, 0), t};
    else if (v.type == vir::Type::I32 && t == vir::Type::I64) {
        uint32_t flags = log2_of(4);
        if (scalar_is_signed(from))
            flags |= vir::VirInsnFlagMs;
        v = {insn(vir::Op::Ext, t, flags, v.id, 0, 0), t};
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
    return {insn(vir::Op::Ext, t, flags, v.id, 0, 0), t};
}

Label FunctionBuilder::label()
{
    label_blocks.push(0);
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

void FunctionBuilder::branch(Label to)
{
    uint32_t none = 0;
    terminate(insn(vir::Op::Br, vir::Type::Void, 0, to.id, 0,
                   vir::extra_add(f, &none, 1)));
}

void FunctionBuilder::branch_if(Value condition, Label if_true, Label if_false)
{
    terminate(insn(vir::Op::Brif, vir::Type::Void, 0, condition.id, if_true.id,
                   if_false.id));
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
    terminate(insn(vir::Op::Switch, vir::Type::Void, 0, selector.id,
                   fallback.id, at));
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
    insn(vir::Op::Ret, vir::Type::Void, 0, 0, 0,
         vir::extra_add(f, words.data(), 2));
    terminated = true;
}

void FunctionBuilder::return_void()
{
    if (exit_hook)
        hook(exit_hook, hooked);
    uint32_t none = 0;
    insn(vir::Op::Ret, vir::Type::Void, 0, 0, 0, vir::extra_add(f, &none, 1));
    terminated = true;
}

void FunctionBuilder::trap()
{
    insn(vir::Op::Trap, vir::Type::Void, 0, 0, 0, 0);
    terminated = true;
}

uint32_t FunctionBuilder::call_instruction(vir::Type t, Value callee,
                                           Signature &signature,
                                           const Value *arguments,
                                           uint32_t count)
{
    uint32_t n = 0;
    const uint32_t *w = signature.words(&n);
    uint32_t sig = vir::extra_add(f, w, n);
    argument_words.clear();
    argument_words.push(count);
    for (uint32_t i = 0; i < count; i++)
        argument_words.push(arguments[i].id);
    if (!unwind.id) {
        uint32_t list =
            vir::extra_add(f, argument_words.data(), argument_words.size());
        uint32_t flags = 0;
        if (musttail)
            flags = vir::VirInsnFlagCallMusttail;
        musttail = false;
        return insn(vir::Op::Call, t, flags, callee.id, sig, list);
    }
    Label normal = label();
    argument_words.push(normal.id);
    argument_words.push(unwind.id);
    uint32_t list =
        vir::extra_add(f, argument_words.data(), argument_words.size());
    uint32_t made = insn(vir::Op::Invoke, t, 0, callee.id, sig, list);
    terminate(made);
    place(normal);
    /* (an invoke's normal block has the invoke as its only predecessor: no
       label placed next is that block) */
    unshared_block = f->block_count;
    return made;
}

Value FunctionBuilder::thread_address(uint32_t symbol, int model)
{
    if (f->target != vir::Target::X8664linux) {
        auto m = static_cast<uint32_t>(model);
        if (f->target == vir::Target::A64Darwin)
            m = 3;
        return {insn(vir::Op::Tlsaddr, vir::Type::Ptr, 0, symbol, m, 0),
                vir::Type::Ptr};
    }
    /* x86-64: the walker's references to a symbol's TLS forms
       (CodegenReferenceTls*, codegen-internal.h), the kind in the top bits,
       as virbuild_tlsaddr makes them */
    auto reference = [](uint32_t kind, uint32_t s) {
        return (kind << 28) | (s & 0x0fffffffU);
    };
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
        return offset(symbol_address(reference(6, 0)),
                      convert(symbol_address(reference(7, symbol)), Scalar::Ptr,
                              Scalar::I64));
    return symbol_address(reference(5, symbol));
}

void FunctionBuilder::personality(uint32_t symbol)
{
    f->flags |= vir::VirFunctionFlagEh;
    f->personality = symbol;
}

Value FunctionBuilder::filter_pad(Label pad, const uint32_t *types,
                                  uint32_t count, Value *selector)
{
    place(pad);
    f->blocks[f->block_count - 1].flags |= vir::VirBlockFlagLpad;
    /* cleanup, the words of the one clause, the filter and its types */
    std::array<uint32_t, 3 + 64> clauses = {1, 1 + count,
                                            vir::LANDINGPAD_FILTER | count};
    for (uint32_t i = 0; i < count; i++)
        clauses[3 + i] = types[i] + 1;
    uint32_t list = vir::extra_add(f, clauses.data(), 3 + count);
    uint32_t made = insn(vir::Op::Landingpad, vir::Type::Multi, 0, list, 0, 0);
    Value exception = {insn(vir::Op::Proj, vir::Type::Ptr, 0, made, 0, 0),
                       vir::Type::Ptr};
    *selector = {insn(vir::Op::Proj, vir::Type::I32, 0, made, 1, 0),
                 vir::Type::I32};
    return exception;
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
    uint32_t made = insn(vir::Op::Landingpad, vir::Type::Multi, 0, list, 0, 0);
    return {insn(vir::Op::Proj, vir::Type::Ptr, 0, made, 0, 0), vir::Type::Ptr};
}

Value FunctionBuilder::landing_pad(Label pad, const uint32_t *types,
                                   uint32_t count, bool cleanup,
                                   Value &selector)
{
    place(pad);
    f->blocks[f->block_count - 1].flags |= vir::VirBlockFlagLpad;
    uint32_t flags = 0;
    if (cleanup)
        flags = 1;
    uint32_t list = vir::extra_add(f, &flags, 1);
    vir::extra_add(f, &count, 1);
    for (uint32_t i = 0; i < count; i++) {
        /* a clause is the symbol's reference + 1 */
        uint32_t clause = 0;
        if (types[i])
            clause = types[i] + 1;
        vir::extra_add(f, &clause, 1);
    }
    uint32_t made = insn(vir::Op::Landingpad, vir::Type::Multi, 0, list, 0, 0);
    selector = {insn(vir::Op::Proj, vir::Type::I32, 0, made, 1, 0),
                vir::Type::I32};
    return {insn(vir::Op::Proj, vir::Type::Ptr, 0, made, 0, 0), vir::Type::Ptr};
}

Value FunctionBuilder::selects(Value selector, uint32_t type)
{
    Value id = {insn(vir::Op::Ehtypeid, vir::Type::I32, 0, type, 0, 0),
                vir::Type::I32};
    return compare(Compare::Eq, selector, id, true);
}

void FunctionBuilder::resume(Value exception)
{
    insn(vir::Op::Resume, vir::Type::Void, 0, exception.id, 0, 0);
    terminated = true;
}

Value FunctionBuilder::call(Value callee, Signature &signature,
                            const Value *arguments, uint32_t count,
                            Scalar result, bool has_result)
{
    vir::Type t = vir::Type::Void;
    if (has_result)
        t = piece_type(result);
    Value v = {call_instruction(t, callee, signature, arguments, count), t};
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

Value FunctionBuilder::parameter_piece(uint32_t g, uint32_t p,
                                       uint8_t piece_class)
{
    vir::Type t = class_type(piece_class);
    return {insn(vir::Op::Param, t, 0, g, p, 0), t};
}

Value FunctionBuilder::result_pointer()
{
    return {insn(vir::Op::Param, vir::Type::Ptr, 0, 0xffff, 0, 0),
            vir::Type::Ptr};
}

/* piece i's bytes: up to the next piece, the end of the object, or 8 */
static uint64_t piece_bytes(const Passing &p, uint32_t i)
{
    uint64_t end = p.size;
    if (i + 1u < p.pieces)
        end = p.offsets[i + 1];
    uint64_t bytes = end - p.offsets[i];
    if (bytes > 8)
        bytes = 8;
    if (p.classes[i] == vir::VirClassF32)
        bytes = 4;
    return bytes;
}

/* the integer piece's bytes, a load of 1, 2, 4 or 8 bytes each, zero
   extended and combined (an odd size reads no byte past the object) */
void FunctionBuilder::load_pieces(const Passing &p, Value address,
                                  uint32_t align, Value *pieces)
{
    if (p.lane) {
        Value held = slot(8, 8);
        store({.address = held, .scalar = Scalar::I64, .align = 8},
              integer(vir::Type::I64, 0));
        uint64_t lanes = p.size / p.lane;
        for (uint64_t i = 0; i < lanes; i++)
            copy(offset(held, static_cast<int64_t>(i * (8 / lanes))), 1,
                 offset(address, static_cast<int64_t>(i * p.lane)), 1, p.lane);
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
                copy(held, 4, at, a, 2);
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
    if (p.lane) {
        Value held = slot(8, 8);
        store({.address = held, .scalar = Scalar::F64, .align = 8}, pieces[0]);
        uint64_t lanes = p.size / p.lane;
        for (uint64_t i = 0; i < lanes; i++)
            copy(offset(address, static_cast<int64_t>(i * p.lane)), 1,
                 offset(held, static_cast<int64_t>(i * (8 / lanes))), 1,
                 p.lane);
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
                copy(at, a, held, 4, 2);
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
    std::array<uint32_t, 5> words = {0, 0, 0, 0, 0};
    uint32_t n = 0;
    if (p.kind == Passing::Kind::Registers) {
        n = p.pieces;
        for (uint32_t i = 0; i < n; i++)
            words[1 + i] = pieces[i].id;
    }
    words[0] = n;
    insn(vir::Op::Ret, vir::Type::Void, 0, 0, 0,
         vir::extra_add(f, words.data(), 1 + n));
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
    uint32_t c = call_instruction(t, callee, signature, arguments, count);
    if (pieces == 1)
        results[0] = {c, t};
    for (uint32_t i = 0; pieces > 1 && i < pieces; i++) {
        vir::Type pt = class_type(result->classes[i]);
        results[i] = {insn(vir::Op::Proj, pt, 0, c, i, 0), pt};
    }
}

/* ---- classification ---- */

namespace
{
/* AAPCS64 B.5: a homogeneous floating-point aggregate of 1 to 4 members of
   one floating type: its class, else 0.  The fields are sorted by offset; a
   union's members repeat offsets */
uint8_t homogeneous_class(const Field *fields, uint32_t count, uint64_t size)
{
    if (!count)
        return 0;
    Scalar s = fields[0].scalar;
    if (s != Scalar::F32 && s != Scalar::F64)
        return 0;
    uint64_t bytes = scalar_size(s);
    uint64_t members = 0;
    for (uint32_t i = 0; i < count; i++) {
        if (fields[i].scalar != s || fields[i].offset % bytes)
            return 0;
        uint64_t at = fields[i].offset / bytes;
        if (at > members)
            return 0;
        if (at == members)
            members++;
    }
    if (members > 4 || size != members * bytes)
        return 0;
    if (s == Scalar::F32)
        return vir::VirClassF32;
    return vir::VirClassF64;
}
/* a class with vector members: AAPCS64's homogeneous short-vector
   aggregate in as many vector registers (C.2), one of over 16 bytes else by
   reference; SysV's single vector in one, over 16 bytes in memory */
bool classify_vectors(vir::Target target, const Field *fields, uint32_t count,
                      bool result, Passing &out, uint32_t vector_bytes)
{
    uint64_t size = out.size;
    uint32_t bytes = fields[0].vector;
    bool homogeneous = bytes && count <= 4 && size == uint64_t{count} * bytes;
    for (uint32_t i = 0; homogeneous && i < count; i++)
        homogeneous = fields[i].vector == bytes &&
                      fields[i].offset == uint64_t{i} * bytes;
    bool a64 =
        target == vir::Target::A64Linux || target == vir::Target::A64Darwin;
    if (!a64 && target != vir::Target::X8664linux)
        return false;
    /* SysV 3.2.3: a class of one 256- or 512-bit vector is SSE, SSEUP...:
       in one register of that width, as the vector itself */
    if (!a64 && homogeneous && count == 1 && (bytes == 32 || bytes == 64) &&
        out.align == bytes && bytes <= vector_bytes) {
        out.kind = Passing::Kind::Registers;
        out.pieces = 1;
        out.classes[0] = vir::VirClassV256;
        if (bytes == 64)
            out.classes[0] = vir::VirClassV512;
        return true;
    }
    if (homogeneous && (a64 || count == 1 || (bytes == 8 && count == 2))) {
        if (out.align > 16)
            return false;
        out.kind = Passing::Kind::Registers;
        out.pieces = static_cast<uint8_t>(count);
        for (uint32_t i = 0; i < count; i++) {
            out.classes[i] = vir::VirClassF64;
            if (bytes == 16)
                out.classes[i] = vir::VirClassV128;
            out.offsets[i] = static_cast<uint8_t>(i * bytes);
        }
        return true;
    }
    if (size <= 16 || out.align > 16)
        return false;
    out.kind = Passing::Kind::Memory;
    if (result)
        out.kind = Passing::Kind::Result;
    return true;
}
} // namespace

bool classify(vir::Target target, const Field *fields, uint32_t count,
              uint64_t size, uint32_t align, bool result, Passing &out,
              uint32_t vector_bytes)
{
    out = {};
    out.size = size;
    out.align = align;
    if (!count) {
        /* an empty class (clang's ABI lowering): a result is nothing on
           every target, an argument too on Apple's arm64 and SysV x86-64
           (no INTEGER or SSE eightbyte); AAPCS64 elsewhere passes it as
           one byte in a general register, as GCC does (one of size 0,
           [ext:gnu_zero_length_array]'s, nothing) */
        out.kind = Passing::Kind::Registers;
        if (!result && target == vir::Target::A64Linux && size) {
            out.pieces = 1;
            out.classes[0] = vir::VirClassInt;
        }
        return true;
    }
    for (uint32_t i = 0; i < count; i++)
        if (fields[i].vector) {
            /* (a union with a vector member in a register: not yet; one over
               16 bytes is in memory whatever its members) */
            for (uint32_t k = 1; k < count && size <= 16; k++)
                if (fields[k].offset == fields[k - 1].offset)
                    return false;
            return classify_vectors(target, fields, count, result, out,
                                    vector_bytes);
        }
    bool unaligned = false;
    for (uint32_t i = 0; i < count; i++) {
        uint32_t bytes = scalar_size(fields[i].scalar);
        if (fields[i].offset % bytes)
            unaligned = true;
        if (fields[i].offset + bytes > size)
            return false;
    }
    Passing::Kind in_memory = Passing::Kind::Memory;
    if (result)
        in_memory = Passing::Kind::Result;
    if (target == vir::Target::A64Linux || target == vir::Target::A64Darwin) {
        /* AAPCS64 C.2, C.3: an HFA in floating-point registers; C.10, C.12:
           up to 16 bytes in general registers; B.4: larger by reference to a
           copy (VIR's memory group), a result through x8 */
        uint8_t h = homogeneous_class(fields, count, size);
        if (h) {
            out.kind = Passing::Kind::Registers;
            uint64_t bytes = scalar_size(fields[0].scalar);
            out.pieces = static_cast<uint8_t>(size / bytes);
            for (uint32_t i = 0; i < out.pieces; i++) {
                out.classes[i] = h;
                out.offsets[i] = static_cast<uint8_t>(i * bytes);
            }
            return true;
        }
        if (size > 16) {
            out.kind = in_memory;
            return true;
        }
        out.kind = Passing::Kind::Registers;
        out.pieces = static_cast<uint8_t>((size + 7) / 8);
        for (uint32_t i = 0; i < out.pieces; i++) {
            out.classes[i] = vir::VirClassInt;
            out.offsets[i] = static_cast<uint8_t>(i * 8);
        }
        return true;
    }
    if (target != vir::Target::X8664linux)
        return false;
    /* SysV 3.2.3: over 16 bytes or with an unaligned field in memory; else
       each eightbyte INTEGER if a field in it is, else SSE */
    if (size > 16 || unaligned) {
        out.kind = in_memory;
        return true;
    }
    out.kind = Passing::Kind::Registers;
    out.pieces = 0;
    for (uint32_t i = 0; i < (size + 7) / 8; i++) {
        bool integer = false, used = false;
        for (uint32_t k = 0; k < count; k++)
            if (fields[k].offset / 8 == i) {
                used = true;
                if (!scalar_is_float(fields[k].scalar) && !fields[k].half)
                    integer = true;
            }
        /* (an eightbyte of padding alone is NO_CLASS: no register.  A
           leading one: not yet) */
        if (!used && !out.pieces)
            return false;
        if (!used)
            continue;
        uint32_t piece = out.pieces++;
        out.offsets[piece] = static_cast<uint8_t>(i * 8);
        if (integer)
            out.classes[piece] = vir::VirClassInt;
        else if (size - i * 8 <= 4)
            out.classes[piece] = vir::VirClassF32;
        else
            out.classes[piece] = vir::VirClassF64;
    }
    return true;
}

void FunctionBuilder::named_label(Label l, uint32_t reference)
{
    named_labels.push(l.id);
    named.references.push(reference);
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
    for (uint32_t k = 0; k < named.references.size(); k++)
        out.references.push(named.references[k]);
    out.dispatches = dispatch.id != 0;
}

bool FunctionBuilder::finish()
{
    if (dispatch.id) {
        if (!terminated || !named_labels.size())
            return false;
        place(dispatch);
        Value to = load(
            {.address = dispatch_address, .scalar = Scalar::Ptr, .align = 8});
        uint32_t count = named_labels.size();
        uint32_t list = vir::extra_add(f, &count, 1);
        for (uint32_t k = 0; k < count; k++)
            vir::extra_add(f, &named_labels[k], 1);
        terminate(insn(vir::Op::Ibr, vir::Type::Void, 0, to.id, 0, list));
    }
    if (!terminated)
        return false; /* (the front end ends every path) */
    /* every target placed and VIR within its limits before anything is
       rewritten, so a refusal leaves the function as built */
    for (int rewrite = 0; rewrite < 2; rewrite++) {
        for (uint32_t k = 0; k < terminators.size(); k++) {
            vir::Insn &in = f->insns[terminators[k]];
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
    return vir::canon(f);
}

/* ---- prebuilt functions ---- */

/* (zeroed memory is an empty Array: no constructor runs) */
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
    p->by_symbol.~Array();
    p->labels.~Array();
    p->stack_objects.~Array();
    free(p);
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

void PrebuiltFunctions::add(uint32_t s, const vir::Function *f,
                            const NamedBlocks &named)
{
    if (named.debug_events.size()) {
        events.push(s);
        events.push(named.debug_events.size());
        for (uint32_t k = 0; k < named.debug_events.size(); k++)
            events.push(named.debug_events[k]);
    }
    if (named.references.size()) {
        labels.push(s);
        labels.push(named.references.size());
        labels.push(static_cast<uint32_t>(named.dispatches));
        for (uint32_t k = 0; k < named.references.size(); k++)
            labels.push(named.references[k]);
    }
    while (by_symbol.size() <= s)
        by_symbol.push(0);
    while (stack_objects.size() <= s)
        stack_objects.push(0);
    stack_objects[s] =
        static_cast<uint8_t>(static_cast<unsigned>(named.stack_object) |
                             static_cast<unsigned>(named.unprotected) << 1);
    vir::function_save(&unit, f, s);
    by_symbol[s] = unit.function_count;
}

bool PrebuiltFunctions::stack_object(uint32_t s) const
{
    return s < stack_objects.size() && (stack_objects[s] & 1);
}

bool PrebuiltFunctions::unprotected(uint32_t s) const
{
    return s < stack_objects.size() && (stack_objects[s] & 2);
}

bool PrebuiltFunctions::load(uint32_t s, vir::Function *f) const
{
    if (s >= by_symbol.size() || !by_symbol[s])
        return false;
    vir::function_load(f, &unit, by_symbol[s] - 1);
    return true;
}

} // namespace codegen::gen
