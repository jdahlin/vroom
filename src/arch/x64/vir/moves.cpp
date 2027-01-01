/* x86-64 lowering of VIR: register names and sizes, constants, the allocator's edits, edge copies, labels and jumps. */
module;

#include <utility>
#include <algorithm>
#include <array>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "common/fail.h"

module codegen;

import :internal;
import :x64_lowering;

extern "C++" {

namespace codegen
{

int x64_vir_register_number(uint8_t r)
{
    if (r == vir::VirRegisterNone)
        return X64RegisterNone;
    return r == vir::VirRegisterScratch0   ? R11
           : r == vir::VirRegisterScratch1 ? Xmm15
           : vir::register_class_of(r) && vir::register_number(r) >= 16
               ? X64_VECTOR_HIGH + vir::register_number(r) - 16
           : vir::register_class_of(r) ? Xmm0 + vir::register_number(r)
                                       : vir::register_number(r);
}

int x64_vir_type_size(vir::Type t)
{
    if (vir::type_is_vector(t)) {
        return 16;
    }
    if (t == vir::Type::I32 || t == vir::Type::F32) {
        return 4;
    }
    return 8;
}

int64_t x64_vir_constant_bits(const vir::Insn *i)
{
    return static_cast<int64_t>(static_cast<uint64_t>(i->c) << 32 | i->b);
}

void x64_vir_text_append(X64VirContext *context, const char *s)
{
    Record *r = x64_record_emit(context->context, X64OpRaw);
    r->offset = static_cast<int32_t>(context->context->raw.n);
    r->reference = static_cast<uint32_t>(strlen(s));
    common::vtext_string_append(&context->context->raw, s);
}

/* ARM-compatible probe bits 0..7; bit 8 is a definition store, 10 an edge
 * exchange. Bit 9 only maps ordinary lowering (which may branch).
 * Mapping brackets emitted sites (including
 * layout duplicates), not just the allocator's static edit list. Raw records
 * deliberately stop folds: compare probes to a similarly mapped control. */
void vx_mark(X64VirContext *context, bool begin, unsigned bit, uint32_t b,
             uint32_t pos, uint32_t v, uint32_t dst, uint32_t src, uint32_t to)
{
    if (!context->map)
        return;
    std::array<char, 384> text;
    if (!begin) {
        x64_vir_text_append(context, "\t# vl-end\n");
        return;
    }
    uint32_t slot = v ? context->allocation->slot[v] : vir::BLOCK_NONE;
    uint32_t param = 0;
    if (to != vir::BLOCK_NONE)
        for (uint32_t j = 0; j < context->function->blocks[to].parameter_count;
             j++) {
            uint32_t q = context->function->blocks[to].first + j;
            uint32_t loc =
                context->allocation
                    ->operand_registers[context->allocation->block_offsets[to] +
                                        j];
            if (loc == vir::VirRegisterNone &&
                context->allocation->slot[q] != vir::BLOCK_NONE)
                loc = vir::LOCATION_SLOT | context->allocation->slot[q];
            if (loc == dst) {
                param = q;
                break;
            }
        }
    const char *type_text = "void";
    if (v)
        type_text = vir::type_name(context->function->insns[v].type);
    snprintf(text.data(), sizeof text,
             "\t# vl-site id=%u bit=%u b=%u pos=%u v=%u dst=%u src=%u to=%u "
             "param=%u slot=%u off=%lld op=%s ty=%s bits=%llu\n",
             context->site++, bit, b, pos, v, dst, src, to, param, slot,
             static_cast<long long>(
                 slot == vir::BLOCK_NONE ? 0 : context->spill[slot]),
             v ? vir::opcode_info(context->function->insns[v].op).name : "none",
             type_text,
             static_cast<unsigned long long>(
                 v && v < context->function->constant_count
                     ? x64_vir_constant_bits(&context->function->insns[v])
                     : 0));
    x64_vir_text_append(context, text.data());
}
void vx_probe(X64VirContext *context, unsigned bit)
{
    if (context->probe & (1u << bit))
        x64_vir_text_append(context, "\tnop\n");
}
void x64_vir_simd_emit(X64VirContext *context, const char *op, int d, int a,
                       int b)
{
    char s[160];

    if (context->avx && d != a && x64_vex_three_operands(op)) {
        snprintf(s, sizeof s, "\tv%s\t%%xmm%d, %%xmm%d, %%xmm%d\n", op,
                 b - Xmm0, a - Xmm0, d - Xmm0);
        x64_vir_text_append(context, s);
        return;
    }
    if (d == b && d != a && x64_vir_vector_commutes(op))
        std::swap(a, b); /* (VirEditSwap: b dies here, and a lives on) */
    /* A three-address noncommutative operation may overwrite its second source. */
    int out = 0;
    if (d == b && d != a) {
        out = (Xmm0 + 14);
    } else {
        out = d;
    }
    if (out != a)
        x64_record_emit_three_registers(context->context, X64OpMov, 16, out, a,
                                        X64RegisterNone);
    snprintf(s, sizeof s, "\t%s\t%%xmm%d, %%xmm%d\n", op, b - Xmm0, out - Xmm0);
    x64_vir_text_append(context, s);
    if (out != d)
        x64_record_emit_three_registers(context->context, X64OpMov, 16, d, out,
                                        X64RegisterNone);
}

/* d = a op the 16 bytes at memory */
void x64_vir_simd_memory_emit(X64VirContext *context, const char *op, int d,
                              int a, const char *memory)
{
    std::array<char, 160> text = {};
    if (context->avx && d != a && x64_vex_three_operands(op)) {
        snprintf(text.data(), sizeof text, "\tv%s\t%s, %%xmm%d, %%xmm%d\n", op,
                 memory, a - Xmm0, d - Xmm0);
        x64_vir_text_append(context, text.data());
        return;
    }
    x64_mov(context->context, d, a);
    snprintf(text.data(), sizeof text, "\t%s\t%s, %%xmm%d\n", op, memory,
             d - Xmm0);
    x64_vir_text_append(context, text.data());
}

/* VIR's x86 operation: two-address, so d takes a first; a unary one reads b
   = a from there */
void x64_vir_x86_emit(X64VirContext *context, uint32_t code, int d, int a,
                      int b, const char *memory)
{
    const char *mnemonic = x64_x86_code_mnemonic(code);
    char op[64];
    int source = b;

    if (code & X64X86Shift) {
        std::array<char, 96> text;
        if (d != a)
            x64_record_emit_three_registers(context->context, X64OpMov, 16, d,
                                            a, X64RegisterNone);
        snprintf(text.data(), sizeof text, "\t%s\t$%u, %%xmm%d\n", mnemonic,
                 code >> 16 & 0xff, d - Xmm0);
        x64_vir_text_append(context, text.data());
        return;
    }
    if (code & X64X86Unary)
        source = a;
    /* (a scalar one keeps the upper lanes of a, the others write all of d) */
    const size_t length = strlen(mnemonic);
    if (!memory && (code & X64X86Unary) && length > 2 &&
        strcmp(mnemonic + length - 2, "ss") != 0 &&
        strcmp(mnemonic + length - 2, "sd") != 0)
        a = d;
    if (code & X64X86Immediate)
        snprintf(op, sizeof op, "%s\t$%u,", mnemonic, code >> 16 & 0xff);
    else
        snprintf(op, sizeof op, "%s", mnemonic);
    if (memory) {
        x64_vir_simd_memory_emit(context, op, d, a, memory);
        return;
    }
    x64_vir_simd_emit(context, op, d, a, source);
}

void x64_vir_x86_wide_emit(X64VirContext *context, uint32_t code, int d, int a,
                           int b, vir::Type type, const char *memory)
{
    const char *mnemonic = x64_x86_code_mnemonic(code);
    std::array<char, 128> text;
    char r = 'y';

    if (type == vir::Type::I64x8) {
        r = 'z';
        /* EVEX names the bitwise ones by a lane width */
        if (!strcmp(mnemonic, "pand"))
            mnemonic = "pandq";
        else if (!strcmp(mnemonic, "por"))
            mnemonic = "porq";
        else if (!strcmp(mnemonic, "pxor"))
            mnemonic = "pxorq";
        else if (!strcmp(mnemonic, "cmpps") || !strcmp(mnemonic, "cmppd")) {
            /* a float compare into a mask register, its bits back to lanes */
            char lane = 'q';

            if (mnemonic[strlen(mnemonic) - 1] == 's')
                lane = 'd';
            snprintf(text.data(), sizeof text,
                     "\tv%s\t$%u, %%zmm%d, %%zmm%d, %%k1\n"
                     "\tvpmovm2%c\t%%k1, %%zmm%d\n",
                     mnemonic, code >> 16 & 0xff, x64_vector_index(b),
                     x64_vector_index(a), lane, x64_vector_index(d));
            x64_vir_text_append(context, text.data());
            return;
        } else if (!strncmp(mnemonic, "pcmp", 4)) {
            /* AVX-512 compares into a mask register: its bits back to lanes
             * (k1 holds nothing across instructions here) */
            std::array<char, 8> predicate = {};
            if (code & X64X86Immediate)
                snprintf(predicate.data(), sizeof predicate, "$%u, ",
                         code >> 16 & 0xff);
            snprintf(text.data(), sizeof text,
                     "\tv%s\t%s%%zmm%d, %%zmm%d, %%k1\n"
                     "\tvpmovm2%c\t%%k1, %%zmm%d\n",
                     mnemonic, predicate.data(), x64_vector_index(b),
                     x64_vector_index(a), mnemonic[strlen(mnemonic) - 1],
                     x64_vector_index(d));
            x64_vir_text_append(context, text.data());
            return;
        }
    }
    uint32_t immediate = 0;

    if (!(code & (X64X86Shift | X64X86Unary | X64X86Immediate)) &&
        x64_x86_shift_immediate_code(code, 0, &immediate))
        /* a shift by a count: the count in an xmm register */
        snprintf(text.data(), sizeof text,
                 "\tv%s\t%%xmm%d, %%%cmm%d, %%%cmm%d\n", mnemonic,
                 x64_vector_index(b), r, x64_vector_index(a), r,
                 x64_vector_index(d));
    else if (code & X64X86Shift)
        snprintf(text.data(), sizeof text, "\tv%s\t$%u, %%%cmm%d, %%%cmm%d\n",
                 mnemonic, code >> 16 & 0xff, r, x64_vector_index(a), r,
                 x64_vector_index(d));
    else if (code & X64X86Unary) {
        if (code & X64X86Immediate)
            snprintf(text.data(), sizeof text,
                     "\tv%s\t$%u, %%%cmm%d, %%%cmm%d\n", mnemonic,
                     code >> 16 & 0xff, r, x64_vector_index(a), r,
                     x64_vector_index(d));
        else
            snprintf(text.data(), sizeof text, "\tv%s\t%%%cmm%d, %%%cmm%d\n",
                     mnemonic, r, x64_vector_index(a), r, x64_vector_index(d));
    } else if (code & X64X86Immediate) {
        snprintf(text.data(), sizeof text,
                 "\tv%s\t$%u, %%%cmm%d, %%%cmm%d, %%%cmm%d\n", mnemonic,
                 code >> 16 & 0xff, r, x64_vector_index(b), r,
                 x64_vector_index(a), r, x64_vector_index(d));
    } else if (memory) {
        snprintf(text.data(), sizeof text, "\tv%s\t%s, %%%cmm%d, %%%cmm%d\n",
                 mnemonic, memory, r, x64_vector_index(a), r,
                 x64_vector_index(d));
    } else {
        snprintf(text.data(), sizeof text,
                 "\tv%s\t%%%cmm%d, %%%cmm%d, %%%cmm%d\n", mnemonic, r,
                 x64_vector_index(b), r, x64_vector_index(a), r,
                 x64_vector_index(d));
    }
    x64_vir_text_append(context, text.data());
}

/* d += addend, without writing the flags: rematerialization may run between a
   compare and its branch.  d may be the general temporary itself (a stack
   argument, a slot-to-slot edge move), which leaves no register for an addend
   past 32 bits: it is added in steps */
static void x64_vir_addend_add(X64VirContext *context, int d, int64_t addend)
{
    if (d != context->general_temporary &&
        addend != static_cast<int32_t>(addend)) {
        x64_record_emit_three_registers(context->context, X64OpMovi, 8,
                                        context->general_temporary,
                                        X64RegisterNone, X64RegisterNone)
            ->immediate = addend;
        x64_record_emit_three_registers(context->context, X64OpLeascale, 8, d,
                                        d, context->general_temporary);
        return;
    }
    while (addend) {
        int64_t step = addend;
        if (step > INT32_MAX)
            step = INT32_MAX;
        if (step < INT32_MIN)
            step = INT32_MIN;
        CodegenLvalue at = {.kind = CodegenLvalueRegister,
                            .register_number = static_cast<uint8_t>(d),
                            .offset = step};
        x64_record_emit_memory(context->context, X64OpLea, 8, d, &at, false);
        addend -= step;
    }
}

bool x64_vir_is_constant_splat(const vir::Function *f, const vir::Insn *i)
{
    return i->op == vir::Op::Vsplat && (f->insns[i->a].op == vir::Op::Iconst ||
                                        f->insns[i->a].op == vir::Op::Fconst);
}

bool x64_vir_is_constant_float(const vir::Function *f, const vir::Insn &in)
{
    return in.op == vir::Op::Bitcast &&
           (in.type == vir::Type::F32 || in.type == vir::Type::F64) &&
           f->insns[in.a].op == vir::Op::Iconst;
}

/* the 64 bits every pair of a constant splat's lanes hold */
static uint64_t splat_pattern(const vir::Function *f, const vir::Insn *i)
{
    auto bits = static_cast<uint64_t>(x64_vir_constant_bits(&f->insns[i->a]));
    if (i->type == vir::Type::I16x8)
        return (bits & 0xffff) * 0x0001000100010001;
    if (x64_vir_type_size(vir::type_element(i->type)) == 4)
        return (bits & 0xffffffff) * 0x0000000100000001;
    return bits;
}

/* the place of a constant vector in the function's pool; the pool's size: it is full, or there is
   none in a Windows frame */
static uint32_t
vector_pool_index(X64LoweringContext *x64,
                  const X64LoweringContext::VectorConstant &constant)
{
    uint32_t k = 0;
    if (x64->winframe)
        return static_cast<uint32_t>(x64->vector_pool.size());
    while (k < x64->vector_pool_count &&
           (x64->vector_pool[k].bytes != constant.bytes ||
            x64->vector_pool[k].words != constant.words))
        k++;
    if (k == x64->vector_pool_count && k < x64->vector_pool.size())
        x64->vector_pool[x64->vector_pool_count++] = constant;
    return k;
}

/* the 16 bytes of a constant splat, as the pool has them */
static X64LoweringContext::VectorConstant splat_constant(uint64_t pattern)
{
    X64LoweringContext::VectorConstant constant = {.words = {}, .bytes = 16};
    for (uint32_t w = 0; w < 4; w++)
        constant.words[w] = static_cast<uint32_t>(pattern >> (w % 2 * 32));
    return constant;
}

/* a constant vector of 16 bytes as the memory operand of its reader */
static bool
constant_vector_fold(X64VirContext *context, uint32_t b, uint32_t v,
                     const X64LoweringContext::VectorConstant &constant)
{
    X64LoweringContext *x64 = context->context->x64_context;
    if (!context->context->unit->options->opt || constant.bytes != 16 ||
        !x64_vir_next_reads_memory(context, b, v, 0))
        return false;
    const uint32_t entry = vector_pool_index(x64, constant);
    if (entry >= x64->vector_pool.size())
        return false;
    snprintf(context->vector_address, sizeof context->vector_address,
             ".LCPV%u_%u(%%rip)", context->context->walk_state->function_symbol,
             entry);
    context->vector_load = v;
    return true;
}

/* constant splat v as the memory operand of its reader (x64_vir_splat_fold) */
bool x64_vir_constant_splat_fold(X64VirContext *context, uint32_t b, uint32_t v)
{
    X64LoweringContext *x64 = context->context->x64_context;
    const uint64_t pattern =
        splat_pattern(context->function, &context->function->insns[v]);

    if (!pattern || pattern == ~uint64_t{0} || x64->winframe)
        return false;
    if (vir::type_size(context->function->insns[v].type) == 16)
        return constant_vector_fold(context, b, v, splat_constant(pattern));
    const uint32_t lane = x64_vir_splat_fold(context, b, v, pattern);
    if (!lane)
        return false;
    const uint32_t entry =
        codegen::x64_float_pool_index(x64, static_cast<int64_t>(pattern));
    if (entry >= x64->float_pool.size())
        return false;
    snprintf(context->vector_address, sizeof context->vector_address,
             ".LCPI%u_%u(%%rip){1to%u}",
             context->context->walk_state->function_symbol, entry, 64 / lane);
    context->vector_load = v;
    return true;
}

/* The digits of the form name its operands in the order destination, second, memory: 231 adds to
   d, 213 multiplies d and adds what may be in memory, 132 multiplies d by that. */
void x64_vir_fma_emit(X64VirContext *context, const vir::Insn &in, int d, int a,
                      int b, int c)
{
    const bool is_product_negated = in.flags & vir::VirInsnFlagNegp;
    const char *operation = "add";
    const char *negated = "";
    const char *lanes = "sd";
    const uint32_t loaded = context->vector_load;
    std::array<char, 160> text = {};

    if (in.flags & vir::VirInsnFlagNegc)
        operation = "sub";
    if (is_product_negated)
        negated = "n";
    if (in.type == vir::Type::F32)
        lanes = "ss";
    else if (in.type == vir::Type::F32x4)
        lanes = "ps";
    else if (in.type == vir::Type::F64x2)
        lanes = "pd";
    context->vector_load = 0;
    /* a factor in memory is b, a factor that d is, is a */
    if (loaded && in.a == loaded)
        std::swap(a, b);
    const bool factor_loaded = loaded && in.c != loaded;
    if (!factor_loaded && d == b)
        std::swap(a, b);

    const char *form = "213";
    int second = b, last = c;
    if (factor_loaded && d == a) {
        form = "132";
        second = c;
    } else if (factor_loaded || (d == c && in.c != loaded)) {
        form = "231";
        second = a;
        last = b;
        if (d != c)
            x64_mov(context->context, d, c);
    } else if (d != a) {
        x64_mov(context->context, d, a);
    }
    std::array<char, 12> number = {};
    const char *operand = context->vector_address;
    if (!loaded) {
        snprintf(number.data(), sizeof number, "%%xmm%d", last - Xmm0);
        operand = number.data();
    }
    snprintf(text.data(), sizeof text, "\tvf%sm%s%s%s\t%s, %%xmm%d, %%xmm%d\n",
             negated, operation, form, lanes, operand, second - Xmm0, d - Xmm0);
    x64_vir_text_append(context, text.data());
}

/* d = b * c + a, fused: the form that writes the register d is, and reads the operand that is in
   memory last (231: d += x * y; 213: d = d * x + y; 132: d = d * y + x) */
void x64_vir_fused_emit(X64VirContext *context, const vir::Insn *i, int d,
                        int a, int b, int c)
{
    std::array<char, 128> text = {};
    const char *memory = nullptr;
    char r = 'z';
    std::array<char, 16> name = {};
    const char *sign = "", *operation = "add", *lanes = "ps";

    if (i->type == vir::Type::I64x4)
        r = 'y';
    if (i->flags & vir::VirInsnFlagDotFmaNegativeProduct)
        sign = "n";
    if (i->flags & vir::VirInsnFlagDotFmaNegativeAddend)
        operation = "sub";
    if ((i->flags & vir::VirInsnFlagDotLanes) == vir::VirInsnFlagDotQwords)
        lanes = "pd";
    snprintf(name.data(), sizeof name, "vf%sm%s", sign, operation);
    if (context->vector_load) {
        if (i->a == context->vector_load) {
            /* the addend in memory: a factor becomes the result */
            if (d == c)
                std::swap(b, c);
            if (d != b) {
                snprintf(text.data(), sizeof text,
                         "\tvmovaps\t%%%cmm%d, %%%cmm%d\n", r,
                         x64_vector_index(b), r, x64_vector_index(d));
                x64_vir_text_append(context, text.data());
            }
            snprintf(text.data(), sizeof text,
                     "\t%s213%s\t%s, %%%cmm%d, %%%cmm%d\n", name.data(), lanes,
                     context->vector_address, r, x64_vector_index(c), r,
                     x64_vector_index(d));
            x64_vir_text_append(context, text.data());
            context->vector_load = 0;
            return;
        }
        if (i->b == context->vector_load)
            b = c;
        memory = context->vector_address;
        context->vector_load = 0;
        if (d == b && d != a) {
            snprintf(text.data(), sizeof text,
                     "\t%s132%s\t%s, %%%cmm%d, %%%cmm%d\n", name.data(), lanes,
                     memory, r, x64_vector_index(a), r, x64_vector_index(d));
            x64_vir_text_append(context, text.data());
            return;
        }
    } else if (d != a && (d == b || d == c)) {
        int other = b;
        if (d == b)
            other = c;
        snprintf(text.data(), sizeof text,
                 "\t%s213%s\t%%%cmm%d, %%%cmm%d, %%%cmm%d\n", name.data(),
                 lanes, r, x64_vector_index(a), r, x64_vector_index(other), r,
                 x64_vector_index(d));
        x64_vir_text_append(context, text.data());
        return;
    }
    if (d != a) {
        snprintf(text.data(), sizeof text, "\tvmovaps\t%%%cmm%d, %%%cmm%d\n", r,
                 x64_vector_index(a), r, x64_vector_index(d));
        x64_vir_text_append(context, text.data());
    }
    if (memory)
        snprintf(text.data(), sizeof text,
                 "\t%s231%s\t%s, %%%cmm%d, %%%cmm%d\n", name.data(), lanes,
                 memory, r, x64_vector_index(b), r, x64_vector_index(d));
    else
        snprintf(text.data(), sizeof text,
                 "\t%s231%s\t%%%cmm%d, %%%cmm%d, %%%cmm%d\n", name.data(),
                 lanes, r, x64_vector_index(c), r, x64_vector_index(b), r,
                 x64_vector_index(d));
    x64_vir_text_append(context, text.data());
}

/* ... of a splat of 16 bytes; of a wider one, which is broadcast: none */
static uint32_t splat_place(X64LoweringContext *x64, uint64_t pattern,
                            uint32_t bytes)
{
    if (bytes != 16)
        return static_cast<uint32_t>(x64->vector_pool.size());
    return vector_pool_index(x64, splat_constant(pattern));
}

/* d = a with the sign of each lane turned (or cleared), by a mask in the constant pool; false: it
   has no room, or -O0, whose constants are made where they are read */
bool x64_vir_sign_lower(X64VirContext *context, const vir::Insn *i, int d,
                        int a)
{
    const bool negates = i->op == vir::Op::Fneg;
    uint64_t signs = 0x8000000080000000;
    const char *name = "andps";

    if (vir::type_element(i->type) == vir::Type::F64)
        signs = 0x8000000000000000;
    if (!context->context->unit->options->opt || vir::type_size(i->type) > 16)
        return false;
    if (negates)
        name = "xorps";
    else
        signs = ~signs;
    X64LoweringContext *x64 = context->context->x64_context;
    const uint32_t place = splat_place(x64, signs, 16);
    if (place >= x64->vector_pool.size())
        return false;
    std::array<char, 48> memory = {};
    snprintf(memory.data(), memory.size(), ".LCPV%u_%u(%%rip)",
             context->context->walk_state->function_symbol, place);
    x64_vir_simd_memory_emit(context, name, d, a, memory.data());
    return true;
}

void x64_vir_constant_splat_lower(X64VirContext *context, const vir::Insn *i,
                                  int d)
{
    std::array<char, 160> text = {};
    const uint64_t pattern = splat_pattern(context->function, i);
    const uint32_t bytes = vir::type_size(i->type);
    const int at = x64_vector_index(d);
    const bool high = x64_register_is_high_vector(d);
    X64LoweringContext *x64 = context->context->x64_context;
    char letter = 'x';
    if (bytes == 32)
        letter = 'y';
    else if (bytes == 64)
        letter = 'z';

    if (!pattern && high) {
        snprintf(text.data(), sizeof text,
                 "\tvpxorq\t%%zmm%d, %%zmm%d, %%zmm%d\n", at, at, at);
    } else if (!pattern && bytes > 16) {
        /* (the VEX xor of the low half clears the whole register) */
        snprintf(text.data(), sizeof text,
                 "\tvpxor\t%%xmm%d, %%xmm%d, %%xmm%d\n", at, at, at);
    } else if (!pattern) {
        snprintf(text.data(), sizeof text, "\tpxor\t%%xmm%d, %%xmm%d\n", at,
                 at);
    } else if (pattern == ~uint64_t{0} && bytes == 64) {
        snprintf(text.data(), sizeof text,
                 "\tvpternlogd\t$255, %%zmm%d, %%zmm%d, %%zmm%d\n", at, at, at);
    } else if (pattern == ~uint64_t{0} && bytes == 32) {
        snprintf(text.data(), sizeof text,
                 "\tvpcmpeqd\t%%ymm%d, %%ymm%d, %%ymm%d\n", at, at, at);
    } else if (pattern == ~uint64_t{0}) {
        snprintf(text.data(), sizeof text, "\tpcmpeqd\t%%xmm%d, %%xmm%d\n", at,
                 at);
    } else if (const uint32_t place = splat_place(x64, pattern, bytes);
               place < x64->vector_pool.size()) {
        snprintf(text.data(), sizeof text,
                 "\tmovups\t.LCPV%u_%u(%%rip), %%xmm%d\n",
                 context->context->walk_state->function_symbol, place, at);
    } else {
        auto bits = static_cast<int64_t>(pattern);
        /* (no pool in a Windows frame, or a full one: a general register) */
        if (x64->winframe || codegen::x64_float_pool_index(x64, bits) >=
                                 x64->float_pool.size()) {
            const int scratch = context->general_temporary;
            x64_record_emit_move_immediate(context->context, scratch, bits);
            if (bytes == 64)
                snprintf(text.data(), sizeof text,
                         "\tvpbroadcastq\t%%%s, %%zmm%d\n",
                         x64_register_names_64[scratch], at);
            else if (bytes == 32)
                snprintf(text.data(), sizeof text,
                         "\tvmovq\t%%%s, %%xmm%d\n\tvpbroadcastq\t%%xmm%d, "
                         "%%ymm%d\n",
                         x64_register_names_64[scratch], at, at, at);
            else
                snprintf(text.data(), sizeof text,
                         "\tmovq\t%%%s, %%xmm%d\n\tpunpcklqdq\t%%xmm%d, "
                         "%%xmm%d\n",
                         x64_register_names_64[scratch], at, at, at);
        } else {
            const uint32_t function =
                context->context->walk_state->function_symbol;
            const uint32_t entry = codegen::x64_float_pool_index(x64, bits);
            if (bytes > 16)
                snprintf(text.data(), sizeof text,
                         "\tvpbroadcastq\t.LCPI%u_%u(%%rip), %%%cmm%d\n",
                         function, entry, letter, at);
            else
                snprintf(text.data(), sizeof text,
                         "\tmovq\t.LCPI%u_%u(%%rip), %%xmm%d\n"
                         "\tpunpcklqdq\t%%xmm%d, %%xmm%d\n",
                         function, entry, at, at, at);
        }
    }
    x64_vir_text_append(context, text.data());
}

/* `name $immediate, from, to` */
static void shuffle_text(X64VirContext *context, const char *name,
                         uint32_t immediate, int from, int to)
{
    std::array<char, 80> text = {};
    snprintf(text.data(), text.size(), "\t%s\t$%u, %%xmm%d, %%xmm%d\n", name,
             immediate, from, to);
    x64_vir_text_append(context, text.data());
}
static void vector_immediate_text(X64VirContext *context, const char *name,
                                  uint32_t immediate, int to)
{
    std::array<char, 80> text = {};
    snprintf(text.data(), text.size(), "\t%s\t$%u, %%xmm%d\n", name, immediate,
             to);
    x64_vir_text_append(context, text.data());
}
static void vector_text(X64VirContext *context, const char *name, int from,
                        int to)
{
    std::array<char, 80> text = {};
    snprintf(text.data(), text.size(), "\t%s\t%%xmm%d, %%xmm%d\n", name, from,
             to);
    x64_vir_text_append(context, text.data());
}
static void vector_move(X64VirContext *context, int from, int to)
{
    if (from != to)
        vector_text(context, "movaps", from, to);
}

/* d = the vector whose low half is low and whose high one is high (vjoin).  The half's register is
   named at its own width: what lies above it is not part of the value */
void x64_vir_join_lower(X64VirContext *context, const vir::Insn *i, int d,
                        int low, int high)
{
    std::array<char, 96> text = {};

    if (i->type == vir::Type::I64x8)
        snprintf(text.data(), sizeof text,
                 "\tvinserti64x4\t$1, %%ymm%d, %%zmm%d, %%zmm%d\n",
                 x64_vector_index(high), x64_vector_index(low),
                 x64_vector_index(d));
    else
        snprintf(text.data(), sizeof text,
                 "\tvinsertf128\t$1, %%xmm%d, %%ymm%d, %%ymm%d\n",
                 x64_vector_index(high), x64_vector_index(low),
                 x64_vector_index(d));
    x64_vir_text_append(context, text.data());
}

/* d = the low or the high half of a (vhalf) */
void x64_vir_half_lower(X64VirContext *context, const vir::Insn *i, int d,
                        int a)
{
    std::array<char, 96> text = {};
    const bool of_zmm = i->type == vir::Type::I64x4;

    if (!i->b && d == a)
        return; /* (the register's low half is the value) */
    if (!i->b && of_zmm)
        snprintf(text.data(), sizeof text, "\tvmovdqu64\t%%zmm%d, %%zmm%d\n",
                 x64_vector_index(a), x64_vector_index(d));
    else if (!i->b)
        snprintf(text.data(), sizeof text, "\tvmovaps\t%%xmm%d, %%xmm%d\n",
                 x64_vector_index(a), x64_vector_index(d));
    else if (of_zmm)
        snprintf(text.data(), sizeof text,
                 "\tvextracti64x4\t$1, %%zmm%d, %%ymm%d\n", x64_vector_index(a),
                 x64_vector_index(d));
    else
        snprintf(text.data(), sizeof text,
                 "\tvextractf128\t$1, %%ymm%d, %%xmm%d\n", x64_vector_index(a),
                 x64_vector_index(d));
    x64_vir_text_append(context, text.data());
}

static vir::ByteShuffleForm shuffle_form(const vir::Function *f,
                                         const vir::Insn &in)
{
    vir::ByteShuffle from = {};
    for (uint32_t k = 0; k < 16; k++)
        from[k] =
            static_cast<uint8_t>(f->extra[in.c + k / 4] >> (k % 4 * 8) & 0xff);
    return vir::byte_shuffle_classify(from);
}

/* v is, through bitcasts, a vector of floats: a unit of its own computes with those */
static bool is_of_floats(const vir::Function *f, uint32_t v)
{
    while (f->insns[v].op == vir::Op::Bitcast)
        v = f->insns[v].a;
    return f->insns[v].type == vir::Type::F32x4 ||
           f->insns[v].type == vir::Type::F64x2 ||
           (f->insns[v].op == vir::Op::X86 &&
            x64_x86_operator_of_floats(f->insns[v].c));
}

/* shuffle `in` is made over its first operand */
bool x64_vir_shuffle_in_place(const vir::Function *f, const vir::Insn &in)
{
    const vir::ByteShuffleForm form = shuffle_form(f, in);

    if (form.kind == vir::ByteShuffleKind::UnpackLow ||
        form.kind == vir::ByteShuffleKind::UnpackHigh)
        return !form.first && form.second;
    return form.kind != vir::ByteShuffleKind::Words &&
           form.kind != vir::ByteShuffleKind::Halves;
}

void x64_vir_shuffle_lower(X64VirContext *context, const vir::Insn *i, int d,
                           int a, int b)
{
    /* (xmm14 and xmm15 are the lowering's own: neither holds a value) */
    constexpr int LEFT = 14, RIGHT = 15;
    const vir::ByteShuffleForm form = shuffle_form(context->function, *i);
    std::array<int, 3> places = {x64_vector_index(a), x64_vector_index(b),
                                 RIGHT};
    const int to = x64_vector_index(d);
    /* where a two-operand instruction works: not over its second operand */
    int work = to;

    switch (form.kind) {
    case vir::ByteShuffleKind::ShiftLeft:
    case vir::ByteShuffleKind::ShiftRight:
        vector_move(context, places[0], to);
        if (form.kind == vir::ByteShuffleKind::ShiftLeft)
            vector_immediate_text(context, "pslldq", form.amount, to);
        else
            vector_immediate_text(context, "psrldq", form.amount, to);
        return;
    case vir::ByteShuffleKind::Words:
        shuffle_text(context, "pshufd", form.amount, places[0], to);
        return;
    case vir::ByteShuffleKind::Halves:
        shuffle_text(context, "pshuflw", form.amount, places[0], to);
        shuffle_text(context, "pshufhw", form.high, to, to);
        return;
    case vir::ByteShuffleKind::Join:
        vector_move(context, places[1], RIGHT);
        vector_immediate_text(context, "pslldq", 16u - form.amount, RIGHT);
        vector_move(context, places[0], to);
        vector_immediate_text(context, "psrldq", form.amount, to);
        vector_text(context, "por", RIGHT, to);
        return;
    case vir::ByteShuffleKind::TwoWords:
        if (to == places[1] && to != places[0])
            work = LEFT;
        vector_move(context, places[0], work);
        shuffle_text(context, "shufps", form.amount, places[1], work);
        vector_move(context, work, to);
        return;
    case vir::ByteShuffleKind::UnpackLow:
    case vir::ByteShuffleKind::UnpackHigh: {
        static constexpr std::array<const char *, 9> low = {
            "", "punpcklbw", "punpcklwd", "",          "punpckldq",
            "", "",          "",          "punpcklqdq"};
        static constexpr std::array<const char *, 9> high = {
            "", "punpckhbw", "punpckhwd", "",          "punpckhdq",
            "", "",          "",          "punpckhqdq"};
        const char *name = low[form.amount];
        if (form.kind == vir::ByteShuffleKind::UnpackHigh)
            name = high[form.amount];
        if (form.amount == 8 && is_of_floats(context->function, i->a)) {
            name = "unpcklpd";
            if (form.kind == vir::ByteShuffleKind::UnpackHigh)
                name = "unpckhpd";
        }
        if (form.first == 2 || form.second == 2)
            vector_text(context, "pxor", RIGHT, RIGHT);
        const int first = places[form.first], second = places[form.second];
        if (first == second && to != first && form.amount == 8) {
            /* (a half twice, elsewhere: no copy first) */
            uint32_t halves = 0x44;
            if (form.kind == vir::ByteShuffleKind::UnpackHigh)
                halves = 0xee;
            shuffle_text(context, "pshufd", halves, first, to);
            return;
        }
        if (to == second && to != first)
            work = LEFT;
        vector_move(context, first, work);
        vector_text(context, name, second, work);
        vector_move(context, work, to);
        return;
    }
    case vir::ByteShuffleKind::None:
        VBUG("vshuffle: not a form of the lowering's");
    }
}

void x64_vir_constant_vector_lower(X64VirContext *context, uint32_t b,
                                   uint32_t v, const vir::Insn *i, int d)
{
    X64LoweringContext *x64 = context->context->x64_context;
    X64LoweringContext::VectorConstant constant = {
        .words = {}, .bytes = vir::type_size(i->type)};
    const uint32_t count = constant.bytes / 4;
    for (uint32_t w = 0; w < count; w++)
        constant.words[w] = context->function->extra[i->a + w];
    if (constant_vector_fold(context, b, v, constant))
        return;
    const uint32_t k = vector_pool_index(x64, constant);
    std::array<char, 480> text = {};
    size_t n = 0;
    std::array<char, 40> place = {};
    if (k == x64->vector_pool.size()) {
        /* (no pool in a Windows frame, or a full one: beside the code) */
        n = static_cast<size_t>(
            snprintf(text.data(), text.size(), "\tjmp\t2f\n1:\n"));
        for (uint32_t w = 0; w < count; w++)
            n += static_cast<size_t>(snprintf(text.data() + n, text.size() - n,
                                              "\t.long\t0x%x\n",
                                              constant.words[w]));
        n += static_cast<size_t>(
            snprintf(text.data() + n, text.size() - n, "2:\n"));
        snprintf(place.data(), place.size(), "1b");
    } else {
        snprintf(place.data(), place.size(), ".LCPV%u_%u",
                 context->context->walk_state->function_symbol, k);
    }
    const char *load = "movups", *bank = "xmm";
    if (constant.bytes == 32)
        load = "vmovups", bank = "ymm";
    else if (constant.bytes == 64)
        load = "vmovups", bank = "zmm";
    snprintf(text.data() + n, text.size() - n, "\t%s\t%s(%%rip), %%%s%d\n",
             load, place.data(), bank, x64_vector_index(d));
    x64_vir_text_append(context, text.data());
}

void x64_vir_float_materialize(X64VirContext *context, int d, int size,
                               int64_t bits)
{
    X64LoweringContext *x64 = context->context->x64_context;
    if (!bits) { /* (+0.0: xorps, as clang) */
        x64_record_emit_three_registers(context->context, X64OpFxor, 16, d, d,
                                        d);
        return;
    }
    if (!x64->winframe) {
        const uint32_t place = codegen::x64_float_pool_index(x64, bits);
        if (place < x64->float_pool.size()) {
            x64_record_emit_three_registers(context->context, X64OpFld, size, d,
                                            X64RegisterNone, X64RegisterNone)
                ->label = place;
            return;
        }
    }
    x64_record_emit_move_immediate(context->context, context->general_temporary,
                                   bits);
    x64_record_emit_three_registers(context->context, X64OpMov, size, d,
                                    context->general_temporary,
                                    X64RegisterNone);
}

void x64_vir_constant_materialize(X64VirContext *context, uint8_t dst,
                                  uint32_t v)
{
    const vir::Insn *i = &context->function->insns[v];
    int d = x64_vir_register_number(dst);
    if (i->op == vir::Op::Fconst && d >= Xmm0) {
        x64_vir_float_materialize(context, d, x64_vir_type_size(i->type),
                                  x64_vir_constant_bits(i));
    } else if (i->op == vir::Op::Fconst) {
        x64_record_emit_move_immediate(context->context,
                                       context->general_temporary,
                                       x64_vir_constant_bits(i));
        x64_record_emit_three_registers(
            context->context, X64OpMov, x64_vir_type_size(i->type), d,
            context->general_temporary, X64RegisterNone);
    } else if (i->op == vir::Op::Iconst) {
        auto bits = static_cast<uint64_t>(x64_vir_constant_bits(i));
        /* A 32-bit destination zero-extends, and MOV preserves flags across edits. */
        int selected = 0;
        if (bits <= UINT32_MAX) {
            selected = 4;
        } else {
            selected = 8;
        }
        x64_record_emit_three_registers(context->context, X64OpMovi, selected,
                                        d, X64RegisterNone, X64RegisterNone)
            ->immediate = static_cast<int64_t>(bits);
    } else if (i->op == vir::Op::Symaddr &&
               reference_kind(i->a) >= CodegenReferenceTlsLe) {
        Record *r = x64_record_emit(context->context, X64OpTls);
        r->registers[0] = static_cast<uint8_t>(d);
        if (reference_kind(i->a) == CodegenReferenceTlsIe)
            r->condition = 1;
        r->reference =
            reference_make(CodegenReferenceSymbol, reference_index(i->a));
        x64_vir_addend_add(context, d, x64_vir_constant_bits(i));
    } else if (i->op == vir::Op::Symaddr &&
               codegen_symbol_needs_got(context->context->compile_context,
                                        i->a)) {
        Record *r = x64_record_emit_three_registers(
            context->context, X64OpGot, 8, d, X64RegisterNone, X64RegisterNone);
        r->reference = i->a;
        x64_vir_addend_add(context, d, x64_vir_constant_bits(i));
    } else {
        CodegenLvalue a = {
            .kind = static_cast<uint8_t>(i->op == vir::Op::Slotaddr
                                             ? CodegenLvalueFrame
                                             : CodegenLvalueSymbol),
            .reference = i->a,
            .offset = x64_vir_constant_bits(i) +
                      (i->op == vir::Op::Slotaddr ? context->slot[i->a] : 0)};
        /* A local is below the frame base: the address past the end of the
		 * topmost one has offset 0 there, which a Windows frame with saved
		 * registers would not shift past them.  Take the local's address,
		 * then add. */
        int64_t past = 0;

        if (i->op == vir::Op::Slotaddr && context->slot[i->a] < 0 &&
            a.offset >= 0) {
            past = x64_vir_constant_bits(i);
            a.offset -= past;
        }
        /* (an addend past a 32-bit displacement: the symbol's address, then
           the addend added from a register) */
        int64_t far_offset = 0;
        if (i->op == vir::Op::Symaddr &&
            (a.offset < INT32_MIN / 2 || a.offset > INT32_MAX / 2)) {
            far_offset = a.offset;
            a.offset = 0;
        }
        x64_record_emit_memory(context->context, X64OpLea, 8, d, &a, false);
        x64_vir_addend_add(context, d, far_offset + past);
    }
}

void x64_vir_slot_access(X64VirContext *context, bool load, uint8_t reg,
                         uint32_t s)
{
    CodegenLvalue a = {.kind = CodegenLvalueFrame, .offset = context->spill[s]};
    x64_record_emit_memory(context->context, load ? X64OpLd : X64OpSt,
                           context->allocation->slot_sizes[s],
                           x64_vir_register_number(reg), &a, false);
    X64LoweringContext *x = context->context->x64_context;
    Record *r = &x->records[x->record_count - 1];
    if (load && r->opcode == X64OpLd)
        r->shift = codegen::X64LoadReloads;
}

/* the reload that was emitted last dies at its one reader */
static void reload_dies(X64VirContext *context)
{
    X64LoweringContext *x = context->context->x64_context;
    Record *reload = &x->records[x->record_count - 1];

    if (reload->opcode == X64OpLd)
        reload->shift = codegen::X64LoadReloadDies;
}

/* a register copy at the width of value v: x64_mov copies 16 bytes of an xmm
   register, and a wide value has 32 or 64 */
void x64_vir_value_move(X64VirContext *context, int d, int s, uint32_t v)
{
    int size =
        static_cast<int>(vir::type_size(context->function->insns[v].type));

    if (d == s)
        return;
    if (size > 16)
        x64_record_emit_three_registers(context->context, X64OpMov, size, d, s,
                                        X64RegisterNone);
    else
        x64_mov(context->context, d, s);
}

/* d and s trade places through tmp.  value is one of the two: the other may
   be a wider vector, so vector registers move at the function's widest */
static void x64_vir_exchange(X64VirContext *context, uint8_t tmp, uint8_t d,
                             uint8_t s, uint32_t value)
{
    int t = x64_vir_register_number(tmp), x = x64_vir_register_number(d),
        y = x64_vir_register_number(s);

    if (vir::register_class_of(d) && context->vector_size > 16) {
        x64_record_emit_three_registers(context->context, X64OpMov,
                                        context->vector_size, t, x,
                                        X64RegisterNone);
        x64_record_emit_three_registers(context->context, X64OpMov,
                                        context->vector_size, x, y,
                                        X64RegisterNone);
        x64_record_emit_three_registers(context->context, X64OpMov,
                                        context->vector_size, y, t,
                                        X64RegisterNone);
        return;
    }
    x64_vir_value_move(context, t, x, value);
    x64_vir_value_move(context, x, y, value);
    x64_vir_value_move(context, y, t, value);
}

void vx_edit(X64VirContext *context, const vir::Edit *x)
{
    if (x->kind == vir::VirEditSwap)
        return; /* the emitters see it by the result's register */
    unsigned bit = 0;
    if (x->kind == vir::VirEditReload) {
        bit = 0;
    } else if (x->kind == vir::VirEditRematerialize) {
        bit = 1;
    } else if (x->kind == vir::VirEditMove) {
        bit = 2;
    } else {
        bit = 3;
    }
    vx_mark(context, true, bit, context->map_block, x->pos, x->value, x->dst,
            x->src, vir::BLOCK_NONE);
    switch (x->kind) {
    case vir::VirEditRematerialize:
        x64_vir_constant_materialize(context, x->dst, x->value);
        break;
    case vir::VirEditReload:
        x64_vir_slot_access(context, true, x->dst,
                            context->allocation->slot[x->value]);
        if (x->dies)
            reload_dies(context);
        break;
    case vir::VirEditStore:
        x64_vir_slot_access(context, false, x->src,
                            context->allocation->slot[x->value]);
        break;
    case vir::VirEditMove:
        x64_vir_value_move(context, x64_vir_register_number(x->dst),
                           x64_vir_register_number(x->src), x->value);
        break;
    default:
        VBUG("swapped or tied operand in x64_vir_fixed_registers_get");
    }
    vx_probe(context, bit);
    vx_mark(context, false, bit, 0, 0, 0, 0, 0, 0);
}

void x64_vir_edge_emit(X64VirContext *context, uint32_t b, uint32_t k)
{
    uint32_t g = context->allocation
                     ->edge_indices[context->allocation->slot_offsets[b] + k];
    if (g == vir::BLOCK_NONE)
        return;
    vx_edge_moves(context, g);
}

/* edge g's moves */
void vx_edge_moves(X64VirContext *context, uint32_t g)
{
    const vir::AllocEdge *ed = &context->allocation->edge[g];
    for (uint32_t j = 0; j < ed->count; j++) {
        const vir::EdgeMove *m = &context->allocation->move[ed->first + j];
        bool ds = m->dst & vir::LOCATION_SLOT, ss = m->src & vir::LOCATION_SLOT;
        uint32_t d = m->dst & ~vir::LOCATION_SLOT,
                 s = m->src & ~vir::LOCATION_SLOT;
        auto tmp = static_cast<uint8_t>(
            vir::register_class(context->function->insns[m->value].type)
                ? vir::register_make(1, 14)
                : context->general_temporary);
        unsigned bit = 0;
        if (m->kind == vir::VirEditRematerialize) {
            bit = 4;
        } else if (m->kind == vir::VirEditExchange) {
            bit = 10;
        } else if (ds) {
            bit = 5;
        } else if (ss) {
            bit = 6;
        } else {
            bit = 7;
        }
        vx_mark(context, true, bit, ed->from, ed->first + j, m->value, m->dst,
                m->src, ed->to);
        if (m->kind == vir::VirEditRematerialize) {
            uint8_t selected = 0;
            if (ds) {
                selected = tmp;
            } else {
                selected = static_cast<uint8_t>(d);
            }
            x64_vir_constant_materialize(context, selected, m->value);
            if (ds)
                x64_vir_slot_access(context, false, tmp, d);
        } else if (m->kind == vir::VirEditExchange) {
            /* Exchanges are register-only; use the second reserved scratch. */
            x64_vir_exchange(context, tmp, static_cast<uint8_t>(d),
                             static_cast<uint8_t>(s), m->value);
        } else if (ds && ss) {
            x64_vir_slot_access(context, true, tmp, s);
            x64_vir_slot_access(context, false, tmp, d);
        } else if (ds)
            x64_vir_slot_access(context, false, static_cast<uint8_t>(s), d);
        else if (ss)
            x64_vir_slot_access(context, true, static_cast<uint8_t>(d), s);
        else
            x64_vir_value_move(
                context, x64_vir_register_number(static_cast<uint8_t>(d)),
                x64_vir_register_number(static_cast<uint8_t>(s)), m->value);
        vx_probe(context, bit);
        vx_mark(context, false, bit, 0, 0, 0, 0, 0, 0);
    }
}

/* t's label for the code being lowered: behind the save point a return in front of it is a copy,
   with the epilogue */
uint32_t x64_vir_block_label(X64VirContext *context, uint32_t t)
{
    if (context->save_point == vir::BLOCK_NONE ||
        context->is_before_save_point ||
        vir::block_dominates(context->function, context->save_point, t))
        return context->label[t];
    if (!context->copy_labels[t])
        context->copy_labels[t] = virbuild_walk_label_new(context->context);
    return context->copy_labels[t];
}

/* Put edge copies out of line. Branches without copies name their real block. */
uint32_t x64_vir_edge_target(X64VirContext *context, uint32_t b, uint32_t k,
                             uint32_t target)
{
    uint32_t g = context->allocation
                     ->edge_indices[context->allocation->slot_offsets[b] + k];
    if (g == vir::BLOCK_NONE || !context->allocation->edge[g].count)
        return x64_vir_block_label(context, context->chase[target]);
    if (!context->edge_labels[g])
        context->edge_labels[g] = virbuild_walk_label_new(context->context);
    return context->edge_labels[g];
}

uint32_t x64_vir_block_next(const X64VirContext *context)
{
    if (!context->may_fall_through)
        return vir::BLOCK_NONE;
    uint32_t p = context->position[context->block_current],
             nb = context->function->block_count;

    while (++p < nb && context->order[p] &&
           context->chase[context->order[p]] != context->order[p])
        ;
    /* (code with the frame does not run on into code without) */
    const uint32_t frameless = context->drv.frameless;
    if (p >= nb || (p >= frameless &&
                    context->position[context->block_current] < frameless))
        return vir::BLOCK_NONE;
    /* (at the save point what is asked for of edge blocks comes first) */
    if (context->order[p] == context->save_point)
        for (uint32_t g = 0; g < context->allocation->edge_count; g++)
            if (context->edge_labels[g])
                return vir::BLOCK_NONE;
    return context->order[p];
}

void x64_vir_goto_emit(X64VirContext *context, uint32_t b, uint32_t target)
{
    uint32_t t = context->chase[target], next = x64_vir_block_next(context);

    /* (the code behind the save point runs behind the prologue: no copy in front of it) */
    const bool into_frame =
        context->is_before_save_point &&
        vir::block_dominates(context->function, context->save_point, t);
    if (!into_frame &&
        vir::layout_duplicate(context->function, context->loops,
                              context->rotations, b, t, next, context->dup,
                              !context->context->unit->cleanups_disabled)) {
        context->dup++;
        virbuild_lower_block(&context->drv, t);
        context->dup--;
        return;
    }
    if (t != next)
        x64_jump(context->context, x64_vir_block_label(context, t));
}

/* the label of the block with the moves of b's way k, 0 where nothing asked for one */
uint32_t x64_vir_edge_label(const X64VirContext *context, uint32_t b,
                            uint32_t k)
{
    const vir::AllocOut *o = context->allocation;
    const uint32_t g = o->edge_indices[o->slot_offsets[b] + k];

    return g == vir::BLOCK_NONE ? 0 : context->edge_labels[g];
}

/* the end of block b, its way k (to `target`): the edge's moves, if any, then the jump, none where the target comes
   next.  `asked`: x64_vir_edge_label before this branch, which itself needs no block with the moves */
void x64_vir_edge_go(X64VirContext *context, uint32_t b, uint32_t k,
                     uint32_t target, uint32_t asked)
{
    const vir::AllocOut *o = context->allocation;
    const uint32_t g = o->edge_indices[o->slot_offsets[b] + k];

    if (g != vir::BLOCK_NONE && o->edge[g].count) {
        context->edge_labels[g] = asked;
        vx_edge_moves(context, g);
    }
    x64_vir_goto_emit(context, b, target);
}
} // namespace codegen

} // extern "C++"
