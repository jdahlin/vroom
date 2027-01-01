/* The walker's lowering interface for builtins and control: atomics, varargs, labels, jumps; what the builder does not handle. */
module;

#include <algorithm>
#include <array>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <string_view>
#include <utility>
#include "common/attributes.h"
#include "common/literal.h"

module codegen;

import :internal;
import :walk;
import :builder;
import :x64;

extern "C++" {

namespace codegen
{

/* sequentially consistent; a result is zero-extended (an i32 for 4 bytes or less) */
int virbuild_atomic(CodegenContext *e, int op, int size, int rp, int rv,
                    int rexp)
{
    vir::Type ty = virbuild_integer_type(size);
    uint32_t fl = virbuild_memory_flags_make(size, static_cast<uint32_t>(size),
                                             false),
             p = 0, v = 0;
    int r = 0;

    if (op == WalkAtomicFence) {
        virbuild_insn_append(e, vir::Op::Afence, vir::Type::Void, 0, 0, 0, 0);
        return -1;
    }
    p = virbuild_register_read(e, rp, vir::Type::Ptr);
    if (op != WalkAtomicLoad)
        v = virbuild_register_read(e, rv, ty);
    switch (op) {
    case WalkAtomicLoad:
        v = virbuild_insn_append(e, vir::Op::Aload, ty, fl, p, 0, 0);
        break;
    case WalkAtomicStore:
        virbuild_insn_append(e, vir::Op::Astore, vir::Type::Void, fl, p, v, 0);
        return -1;
    case WalkAtomicExchange:
        v = virbuild_insn_append(e, vir::Op::Axchg, ty, fl, p, v, 0);
        break;
    case WalkAtomicAdd:
        v = virbuild_insn_append(e, vir::Op::Axadd, ty, fl, p, v, 0);
        break;
    default:
        v = virbuild_insn_append(e, vir::Op::Acas, ty, fl, p,
                                 virbuild_register_read(e, rexp, ty), v);
        break;
    }
    r = virbuild_treg(e);
    virbuild_register_write(e, r, v);
    if (size < 4) /* (the narrow value zero-extended, as the hardware's) */
        virbuild_ext(e, r, size, false);
    return r;
}

int virbuild_atomic_bits(CodegenContext *e, int operation, int size, int rp,
                         int rv)
{
    const cc::Unit *c = e->compile_context;
    if (!target_is_wasm(c) || !(c->o->wasm_features & ::wasm::FeatureAtomics))
        return -1;
    ::wasm::AtomicBits bits = ::wasm::AtomicBits::And;
    if (operation == lex::LexTokenPipe)
        bits = ::wasm::AtomicBits::Or;
    else if (operation == lex::LexTokenCaret)
        bits = ::wasm::AtomicBits::Xor;
    vir::Type type = vir::Type::I32;
    if (size == 8)
        type = vir::Type::I64;
    const uint32_t address = virbuild_register_read(e, rp, vir::Type::Ptr);
    const uint32_t value = virbuild_register_read(e, rv, type);
    const uint32_t row =
        ::wasm::atomic_bits_row(bits, static_cast<uint32_t>(size));
    const int result = virbuild_treg(e);
    virbuild_register_write(e, result,
                            virbuild_insn_append(e, vir::Op::Wasmeffect, type,
                                                 row, address, value, value));
    return result;
}

int virbuild_tlsaddr(CodegenContext *e, uint32_t ref, int model)
{
    if (!target_is_x64(e->compile_context) && model <= 2) {
        /* arm64: tlsaddr, lowered as the direct emitter's sequences (x0, x1); on Darwin
           model 3, the TLV thunk */
        int r = virbuild_treg(e);
        if (target_is_darwin(e->compile_context))
            model = 3;
        else if (target_is_winarm64(e->compile_context))
            model = 4;

        virbuild_register_write(
            e, r,
            virbuild_insn_append(e, vir::Op::Tlsaddr, vir::Type::Ptr, 0, ref,
                                 static_cast<uint32_t>(model), 0));
        return r;
    }
    /* Windows has one model (_tls_index and the TEB's array), as the direct
       emitter: an extern or exported variable is reached the same way. */
    if (target_is_windows(e->compile_context))
        model = 0;
    if (!target_is_x64(e->compile_context) || model > 2)
        virbuild_fail(e, virbuild_failure(VirbuildFailureThreadLocal));
    int r = virbuild_treg(e);
    uint32_t addr = 0;
    if (model == 2) {
        /* General dynamic (x86-64 ELF): a call without arguments that returns
           the address in rax.  Its callee is the variable as a
           CODEGEN_REFERENCE_TLS_GD reference, which the lowering prints as
           the linker-relaxable `data16 leaq x@TLSGD(%rip), %rdi; call
           __tls_get_addr` (the direct emitter's sequence); otherwise it is an
           ordinary call: caller-saved registers clobbered, rsp aligned.
           Signature: no groups, one integer word as the result. */
        std::array<const uint32_t, 3> signature = {
            0,
            static_cast<uint32_t>(vir::VirGroupReg) | (1u << 4) |
                (static_cast<uint32_t>(vir::VirClassInt) << 8),
            8u | (3u << 28)};
        uint32_t sig = virbuild_extra_append(e, signature.data(), 3);
        uint32_t none = 0;
        uint32_t operands = virbuild_extra_append(e, &none, 1);
        uint32_t fn = virbuild_constant_make(
            e, vir::Op::Symaddr, vir::Type::Ptr,
            reference_make(CodegenReferenceTlsGd, reference_index(ref)), 0, 0);
        uint32_t call = virbuild_insn_append(e, vir::Op::Call, vir::Type::I64,
                                             0, fn, sig, operands);
        addr = virbuild_value_convert(e, call, vir::Type::Ptr);
    } else {
        uint32_t kind = CodegenReferenceTlsLe;
        if (model == 1)
            kind = CodegenReferenceTlsIe;
        addr = virbuild_constant_make(
            e, vir::Op::Symaddr, vir::Type::Ptr,
            reference_make(kind, reference_index(ref)), 0, 0);
    }
    virbuild_register_write(e, r, addr);
    return r;
}
/* __builtin_frame_address, __builtin_return_address: frameaddr, retaddr */
CodegenValue virbuild_frame(CodegenContext *e, bool ret, uint32_t level)
{
    int r = virbuild_treg(e);
    vir::Op op{};
    if (ret) {
        op = vir::Op::Retaddr;
    } else {
        op = vir::Op::Frameaddr;
    }

    virbuild_register_write(
        e, r, virbuild_insn_append(e, op, vir::Type::Ptr, 0, level, 0, 0));
    return VCC_LITERAL(CodegenValue, .kind = CodegenValueRegister,
                       .register_number = (uint8_t)r);
}
/* the frame that Windows' _setjmp is told: the one the unwinder gives this
   function.  On arm64 that is the stack pointer at its entry ("Arm64 exception
   handling"), above the frame record and a variadic function's registers */
CodegenValue virbuild_jump_frame(CodegenContext *e)
{
    if (e->vir_builder->f.target == vir::Target::A64Windows)
        return virbuild_frame(e, false, vir::frame_level_entry);
    return virbuild_frame(e, false, 0);
}
/* alloca, VLAs and their scopes: the stack pointer as VIR's alloca, stacksave and stackrestore */
CodegenValue virbuild_stack_allocate(CodegenContext *e, CodegenValue n)
{
    /* (FunctionBuilder::stack_allocate) */
    if (!e->vir_builder->current_block && n.kind == CodegenValueConstant &&
        n.integer >= 0 && n.integer <= gen::STATIC_ALLOCATION_MAX) {
        const auto size = static_cast<uint64_t>(n.integer);
        const CodegenLvalue frame = {.kind = CodegenLvalueFrame,
                                     .align = 16,
                                     .offset = virbuild_walk_slot_permanent(
                                         e, std::max<uint64_t>(size, 1), 16)};
        return VCC_LITERAL(CodegenValue, .kind = CodegenValueRegister,
                           .register_number =
                               static_cast<uint8_t>(virbuild_laddr(e, &frame)));
    }
    uint32_t size = virbuild_walker_value_get(e, &n, vir::Type::I64);
    int r = 0;

    if (n.kind == CodegenValueRegister)
        virbuild_tfree(e, n.register_number);
    r = virbuild_treg(e);
    virbuild_register_write(e, r,
                            virbuild_insn_append(e, vir::Op::Alloca,
                                                 vir::Type::Ptr, 0, size, 0,
                                                 0));
    return VCC_LITERAL(CodegenValue, .kind = CodegenValueRegister,
                       .register_number = (uint8_t)r);
}
int virbuild_spget(CodegenContext *e)
{
    int r = virbuild_treg(e);

    virbuild_register_write(e, r,
                            virbuild_insn_append(e, vir::Op::Stacksave,
                                                 vir::Type::Ptr, 0, 0, 0, 0));
    return r;
}
void virbuild_spset(CodegenContext *e, int r)
{
    virbuild_insn_append(e, vir::Op::Stackrestore, vir::Type::Void, 0,
                         virbuild_register_read(e, r, vir::Type::Ptr), 0, 0);
    virbuild_tfree(e, r);
}
/* __builtin_setjmp, __builtin_longjmp: setjmp and longjmp */
CodegenValue virbuild_set_jump(CodegenContext *e, int rbuf)
{
    uint32_t p = virbuild_register_read(e, rbuf, vir::Type::Ptr);
    int r = 0;

    virbuild_tfree(e, rbuf);
    r = virbuild_treg(e);
    virbuild_register_write(
        e, r,
        virbuild_insn_append(e, vir::Op::Setjmp, vir::Type::I32, 0, p, 0, 0));
    return VCC_LITERAL(CodegenValue, .kind = CodegenValueRegister,
                       .register_number = (uint8_t)r);
}
void virbuild_long_jump(CodegenContext *e, int rbuf)
{
    uint32_t p = virbuild_register_read(e, rbuf, vir::Type::Ptr);

    virbuild_tfree(e, rbuf);
    virbuild_block_terminate(e, vir::Op::Longjmp, p, 0, 0, 0);
}
/* A nonvolatile register-only CRC32Q has one tied accumulator and one
 * input. Keep both as SSA values so the x86 allocator sees the tie. */
bool virbuild_asm_is_crc32q(cc::Unit *c, const AstAsmStatement *a)
{
    if (!target_is_x64(c) || !a->extended || a->go || a->vol || a->nout != 1 ||
        a->nin != 1 || a->nclob || a->nlabel ||
        strcmp(c->strs[a->tmpl - 1].s, "crc32q %1, %0") ||
        strcmp(c->strs[a->ops[0].constraint - 1].s, "+r") ||
        strcmp(c->strs[a->ops[1].constraint - 1].s, "r"))
        return false;

    for (unsigned k = 0; k < 2; k++) {
        const cc::Node *operand = ast_node(c, a->ops[k].expr);
        if (operand->op != cc::AstNodeKind::Variable ||
            !codegen_symbol_is_local_variable(c, operand->a) ||
            SymbolInfo::of(c, operand->a, false).storage ==
                cc::AstStorageClass::Register ||
            cc::ast_type_qualifiers(operand->ty) ||
            !codegen_type_is_integer(c, operand->ty) ||
            codegen_type_is_bitint(c, operand->ty) ||
            virbuild_walk_type_size(c, operand->ty) != 8)
            return false;
    }
    return true;
}

namespace
{

/* the operand-free x86-64 instructions an asm statement may hold as VIR
   barriers (Op::Barrier's flags: SPEC-vir.md's barrier kinds) */
struct AsmBarrierKind {
    const char *text;
    vir::BarrierKind kind;
};
static constexpr auto asm_barrier_kinds = std::to_array<AsmBarrierKind>({
    {.text = "int3", .kind = vir::BarrierKind::Int3},
    {.text = "ud2", .kind = vir::BarrierKind::Ud2},
    {.text = "pause", .kind = vir::BarrierKind::Pause},
    {.text = "nop", .kind = vir::BarrierKind::Nop},
});

/* t without leading and trailing blanks and one trailing ';' */
bool asm_template_equals(const char *t, const char *want)
{
    size_t n = strlen(want);

    while (*t == ' ' || *t == '\t' || *t == '\n')
        t++;
    if (strncmp(t, want, n))
        return false;
    t += n;
    while (*t == ' ' || *t == '\t' || *t == '\n' || *t == ';')
        t++;
    return !*t;
}

/* an asm without outputs, labels or clobbers but memory and cc: its
   template empty (inputs evaluated, PartitionAlloc's
   asm volatile("" : : "r"(p) : "memory")) or one of asm_barrier_kinds
   (PA_IMMEDIATE_CRASH's int3; ud2) */
bool virbuild_asm_barrier(CodegenContext *e, const AstAsmStatement *a)
{
    cc::Unit *c = e->compile_context;
    bool memory = false;
    vir::BarrierKind kind = vir::BarrierKind::Compiler;

    if (a->go || a->nout || a->nlabel || !a->tmpl)
        return false;
    for (uint32_t clobber : a->clobbers_range()) {
        const char *s = c->strs[clobber - 1].s;

        if (!strcmp(s, "memory"))
            memory = true;
        else if (strcmp(s, "cc"))
            return false;
    }
    const char *t = c->strs[a->tmpl - 1].s;
    if (!asm_template_equals(t, "")) {
        bool known = false;

        if (!target_is_x64(c) || a->nin)
            return false;
        for (const AsmBarrierKind &k : asm_barrier_kinds)
            if (asm_template_equals(t, k.text)) {
                kind = k.kind;
                known = true;
            }
        if (!known)
            return false;
    }
    for (uint32_t i = 0; i < a->nin; i++) {
        const char *constraint = c->strs[a->ops[i].constraint - 1].s;

        for (const char *q = constraint; *q; q++)
            if (*q == 'm' || *q == 'o' || *q == 'V' || *q == 'p' ||
                (*q >= '0' && *q <= '9'))
                return false; /* (memory or tied operands: not values) */
    }
    for (uint32_t i = 0; i < a->nin; i++) {
        CodegenValue v = virbuild_walk_value_emit(e, a->ops[i].expr);

        if (v.kind == CodegenValueRegister)
            virbuild_tfree(e, v.register_number);
    }
    if (kind == vir::BarrierKind::Compiler && !memory)
        return true;
    virbuild_insn_append(e, vir::Op::Barrier, vir::Type::Void,
                         std::to_underlying(kind), 0, 0, 0);
    return true;
}

} // namespace

void virbuild_asm(CodegenContext *e, uint32_t n)
{
    cc::Unit *c = e->compile_context;
    const AstAsmStatement *a = &c->asms[ast_node(c, n)->a];
    if (virbuild_asm_barrier(e, a))
        return;
    if (codegen::virbuild_asm_operands(e, ast_node(c, n)->a))
        return;
    if (!virbuild_asm_is_crc32q(c, a))
        virbuild_fail(e, virbuild_failure(VirbuildFailureInlineAssembly));
    uint32_t out = a->ops[0].expr;
    CodegenLvalue dest = virbuild_walk_lvalue_emit(e, out);
    CodegenValue acc =
        virbuild_walk_lvalue_reload(e, &dest, ast_node(c, out)->ty);
    CodegenValue word = virbuild_walk_value_emit(e, a->ops[1].expr);
    uint32_t seed = virbuild_walker_value_get(e, &acc, vir::Type::I64);
    uint32_t data = virbuild_walker_value_get(e, &word, vir::Type::I64);
    int r = virbuild_result_register_pick(e, &acc, &word);
    virbuild_register_write(e, r,
                            virbuild_insn_append(e, vir::Op::Crc32c64,
                                                 vir::Type::I64, 3, seed, data,
                                                 0));
    virbuild_walk_lvalue_store_register(e, &dest, ast_node(c, out)->ty, r);
    virbuild_tfree(e, r);
    if (dest.kind == CodegenLvalueRegister)
        virbuild_tfree(e, dest.register_number);
}
/* the va_list at rap points at the first unnamed argument (Apple's: on the stack; Windows x64's:
   its word in the caller's argument area, where the prologue stored the register words) */
void virbuild_variadic_start(CodegenContext *e, int rap)
{
    /* (the lowering starts the function's own kind of va_list) */
    const VirbuildContext *context = e->vir_builder;
    if (target_is_x64(e->compile_context) &&
        e->msabi !=
            vir::signature_is_ms(context->f.extra[context->function_signature]))
        virbuild_fail(e, virbuild_failure(VirbuildFailureVariadicStart));
    virbuild_insn_append(e, vir::Op::VaStart, vir::Type::Void, 0,
                         virbuild_register_read(e, rap, vir::Type::Ptr), 0, 0);
}
namespace
{
/* how a variadic argument of type t is passed (arguments are classified as
   calls pass them), for gen's va_arg */
gen::Passing virbuild_va_passing(CodegenContext *e, cc::AstQualifiedType t)
{
    cc::Unit *c = e->compile_context;
    uint64_t size = codegen_type_size(c, t);
    bool big = codegen_type_is_record_like(c, t) && size > 16;
    gen::Passing p;

    p.kind = gen::Passing::Kind::Registers;
    p.size = size;
    p.align = 8;
    if (target_is_x64(c)) {
        WalkArgument a{};

        /* (Windows x64: one word, the value or the address of a copy) */
        if (e->msabi) {
            x64w_classify(e, t, &a, true);
            if (a.is_in_memory || a.is_sse_up)
                p.kind = gen::Passing::Kind::Memory;
            p.pieces = 1;
            p.size = 8;
            return p;
        }
        virbuild_classify(e, t, &a, true);
        p.size = a.size;
        p.align = std::max(a.align, 1U);
        if (a.is_in_memory)
            p.kind = gen::Passing::Kind::Memory;
        else
            p.pieces = a.eightbyte_count;
        for (uint32_t i = 0; i < p.pieces; i++) {
            p.offsets[i] = static_cast<uint8_t>(a.padding_bytes + 8 * i);
            p.classes[i] = vir::VirClassInt;
            if (a.is_vector || a.piece_bytes == 16)
                p.classes[i] = vir::VirClassV128;
            else if (a.classes[i] == WalkArgumentSse)
                p.classes[i] = vir::VirClassF64;
        }
        return p;
    }
    if (target_is_wasm(c)) {
        WalkArgument a{};

        virbuild_classify(e, t, &a, true);
        p.size = a.size;
        p.align = std::max(a.align, 1U);
        if (a.is_in_memory) {
            p.kind = gen::Passing::Kind::Memory;
        } else if (a.size) {
            p.pieces = 1;
            p.classes[0] = vir::VirClassInt;
        }
        return p;
    }
    if (target_is_winarm64(c)) {
        WalkArgument a = {};

        virbuild_classify(e, t, &a, true);
        virbuild_variadic_argument(e, &a);
        p.size = a.size;
        if (a.align >= 16)
            p.align = 16;
        if (a.is_in_memory)
            p.kind = gen::Passing::Kind::Memory;
        else
            p.pieces = a.eightbyte_count;
        p.classes = {vir::VirClassInt, vir::VirClassInt};
        return p;
    }
    bool apple = target_is_darwin(c);

    if (!apple && codegen_type_is_bool_vector(c, t) &&
        (ast_type(c, t)->n == 64 || ast_type(c, t)->n == 128))
        virbuild_fail(e, virbuild_failure(VirbuildFailureVariadicArgument));
    int members = 0, bytes = 0;

    /* (Apple too: a homogeneous aggregate is on the stack itself, whatever
       its size) */
    if (!apple && codegen_type_is_float(c, t)) {
        members = 1;
        bytes = static_cast<int>(size);
    } else {
        bytes = a64_abi_hfa_classify(c, t, &members);
    }
    /* (a homogeneous aggregate is not large, whatever its size) */
    if (size && (members || !big) && a64_abi_type_alignment(c, t) >= 16)
        p.align = 16;
    if (members) { /* floating, or a homogeneous aggregate: v registers */
        p.pieces = static_cast<uint8_t>(members);
        for (int i = 0; i < members; i++) {
            p.offsets[static_cast<size_t>(i)] = static_cast<uint8_t>(i * bytes);
            p.classes[static_cast<size_t>(i)] = vir::VirClassF64;
            if (bytes > 8)
                p.classes[static_cast<size_t>(i)] = vir::VirClassV128;
            else if (bytes <= 4)
                p.classes[static_cast<size_t>(i)] = vir::VirClassF32;
        }
    } else if (big) {
        p.kind = gen::Passing::Kind::Memory;
    } else {
        p.pieces = static_cast<uint8_t>((size + 7) / 8);
        p.classes = {vir::VirClassInt, vir::VirClassInt};
    }
    return p;
}
} // namespace

/* the address of the next argument of va_list *rap, which moves past it:
   gen's va_arg (FunctionBuilder::next_argument) in a block of its own, the
   walk going on in the block that ends in */
/* (not inlined: its walk_argument, 3 KB, would be in the frame of every
   level of the walker's expression recursion) */
VNOINLINE int virbuild_variadic_next(CodegenContext *e, int rap,
                                     cc::AstQualifiedType t)
{
    VirbuildContext *context = e->vir_builder;
    vir::Function *f = &context->f;
    gen::Passing passing = virbuild_va_passing(e, t);
    vir::TypedValue list = {virbuild_register_read(e, rap, vir::Type::Ptr),
                            vir::Type::Ptr};
    uint32_t entry = virbuild_block_new(e);

    virbuild_insn_append(e, vir::Op::Br, vir::Type::Void, 0, entry, 0, 0);
    f->blocks[entry].first = f->insn_count;
    context->current_block = entry;
    gen::FunctionBuilder builder(f, e->msabi);
    uint32_t slots = f->slot_count;
    vir::TypedValue at = builder.next_argument(list, passing);

    if (!at || !builder.finish_fragment() || vir::is_failed())
        virbuild_fail(e, virbuild_failure(VirbuildFailureBuildFailed));
    context->current_block = f->block_count - 1;
    virbuild_slots_note(e, slots);
    int r = virbuild_treg(e);

    virbuild_register_write(e, r, at.id);
    return r;
}
void virbuild_retrec(CodegenContext *e, int raddr, const WalkArgument *r,
                     uint32_t lbl)
{
    CodegenLvalue at = {
        .kind = CodegenLvalueFrame, .align = 8, .offset = r->slot};
    int q = 0;
    uint32_t lanes = 0, es = 0, stride = 0;
    int bool_kind = codegen::virbuild_bool_vector_result(
        e, e->walk_state->return_type, &lanes);
    if (bool_kind == 1) {
        uint32_t v = codegen::virbuild_bool_vector_result_pack(e, raddr, lanes);
        virbuild_variable_write(e,
                                static_cast<uint32_t>(VIRBUILD_RESULT_VARIABLE),
                                e->vir_builder->current_block, v);
        e->vir_builder->result_type = vir::Type::F64;
        q = -1;
    } else if (bool_kind == 4) {
        uint32_t v = codegen::virbuild_bool_vector_result_pack16(e, raddr);
        virbuild_variable_write(e,
                                static_cast<uint32_t>(VIRBUILD_RESULT_VARIABLE),
                                e->vir_builder->current_block, v);
        e->vir_builder->result_type = vir::Type::I64x2;
        q = -1;
    } else if (bool_kind == 2) {
        for (uint32_t i = 0; i < lanes; i++)
            virbuild_variable_write(
                e, static_cast<uint32_t>(VIRBUILD_RESULT_VARIABLE) + i,
                e->vir_builder->current_block,
                codegen::virbuild_bool_lane_load(e, raddr, i));
        q = -1;
    } else if (codegen::virbuild_small_vector_result(
                   e, e->walk_state->return_type, &lanes, &es, &stride) &&
               codegen::virbuild_result_lane_registers(
                   e, e->walk_state->return_type)) {
        q = virbuild_treg(e);
        for (uint32_t i = 0; i < lanes; i++) {
            at = {.kind = CodegenLvalueRegister,
                  .register_number = static_cast<uint8_t>(raddr),
                  .align = 1,
                  .offset = static_cast<int64_t>(i * es)};
            virbuild_load(e, q, &at, static_cast<int>(es), false);
            virbuild_variable_write(
                e, static_cast<uint32_t>(VIRBUILD_RESULT_VARIABLE) + i,
                e->vir_builder->current_block,
                virbuild_register_read(e, q, vir::Type::I64));
        }
    } else if (codegen::virbuild_small_vector_result(
                   e, e->walk_state->return_type, &lanes, &es, &stride)) {
        uint32_t v = codegen::virbuild_small_vector_result_pack(
            e, raddr, e->walk_state->return_type);
        virbuild_variable_write(e,
                                static_cast<uint32_t>(VIRBUILD_RESULT_VARIABLE),
                                e->vir_builder->current_block, v);
        e->vir_builder->result_type = virbuild_value_type(e, v);
        q = -1;
    } else if (!r->is_in_memory && r->is_vector && !r->is_record) {
        vir::Type ty = vir::Type::I64x2;
        if (r->size == 32)
            ty = vir::Type::I64x4;
        else if (r->size == 64)
            ty = vir::Type::I64x8;
        uint32_t v = virbuild_vector_load(e, ty, 8, raddr, 0);
        /* (a copy inlined gives its caller's operation the operand in memory) */
        vir::Insn &load = e->vir_builder->f.insns[v];
        if (e->copied_vector && load.op == vir::Op::Load)
            load.flags = static_cast<uint16_t>(virbuild_memory_flags_make(
                8, std::max(8U, e->copied_from_align), false));
        virbuild_variable_write(e,
                                static_cast<uint32_t>(VIRBUILD_RESULT_VARIABLE),
                                e->vir_builder->current_block, v);
        e->vir_builder->result_type = ty;
        q = -1;
    } else if (r->is_in_memory) {
        q = virbuild_treg(e);
        virbuild_load(e, q, &at, 8, false);
        virbuild_copy(e, q, raddr, r->size);
    } else {
        for (int j = 0; j < r->eightbyte_count; j++) {
            vir::Type ty{};
            if (r->piece_bytes >= 16) {
                /* a q register's (binary128, a vector), or a ymm or zmm
                   register's (a split x86-64 vector) */
                vir::Type piece_type = vir::Type::I64x2;
                if (r->piece_bytes == 32)
                    piece_type = vir::Type::I64x4;
                else if (r->piece_bytes == 64)
                    piece_type = vir::Type::I64x8;
                uint32_t v = virbuild_vector_load(
                    e, piece_type, 8, raddr,
                    static_cast<int>(codegen::virbuild_piece_offset(r, j)));
                virbuild_variable_write(
                    e, static_cast<uint32_t>(VIRBUILD_RESULT_VARIABLE + j),
                    e->vir_builder->current_block, v);
                continue;
            }
            if (r->piece_bytes == 2) {
                at =
                    VCC_LITERAL(CodegenLvalue, .kind = CodegenLvalueRegister,
                                .register_number = (uint8_t)(raddr),
                                .offset = codegen::virbuild_piece_offset(r, j));
                virbuild_variable_write(
                    e, static_cast<uint32_t>(VIRBUILD_RESULT_VARIABLE + j),
                    e->vir_builder->current_block,
                    codegen::virbuild_half_piece_load(e, &at));
                continue;
            }
            if (r->classes[j] == WalkArgumentInteger) {
                ty = vir::Type::I64;
            } else if (r->size == 4 || r->piece_bytes == 4) {
                ty = vir::Type::F32;
            } else {
                ty = vir::Type::F64;
            }
            if (ty == vir::Type::I64) {
                q = virbuild_treg(e);
            } else {
                q = virbuild_ftreg(e);
            }
            at = VCC_LITERAL(CodegenLvalue, .kind = CodegenLvalueRegister,
                             .register_number = (uint8_t)(raddr),
                             .offset = codegen::virbuild_piece_offset(r, j));
            int bytes = 8;
            uint64_t left = r->size - static_cast<uint64_t>(
                                          codegen::virbuild_piece_offset(r, j));

            /* a piece of 1, 2 or 4 bytes: its own, as for an argument.  A word
             * would read past what was stored and stall */
            if (ty == vir::Type::F32)
                bytes = 4;
            else if (ty == vir::Type::I64 &&
                     (left == 1 || left == 2 || left == 4))
                bytes = static_cast<int>(left);
            virbuild_load(e, q, &at, bytes, false);
            uint32_t v = virbuild_register_read(e, q, ty);
            virbuild_variable_write(
                e, static_cast<uint32_t>(VIRBUILD_RESULT_VARIABLE + j),
                e->vir_builder->current_block, v);
            virbuild_tfree(e, q);
        }
        q = -1;
    }
    virbuild_tfree(e, q);
    virbuild_tfree(e, raddr);
    virbuild_branch_emit(e, virbuild_label_block(e, lbl));
}
bool virbuild_tail_return(CodegenContext *e, uint32_t expr)
{
    (void)e, (void)expr;
    return false;
}

void virbuild_trap(CodegenContext *e)
{
    virbuild_block_terminate(e, vir::Op::Trap, 0, 0, 0, 0);
}

static CodegenValue integer_result(CodegenContext *e, uint32_t value)
{
    int r = virbuild_treg(e);
    virbuild_register_write(e, r, value);
    return VCC_LITERAL(CodegenValue, .kind = CodegenValueRegister,
                       .register_number = (uint8_t)r);
}

/* FLT_ROUNDS from FPCR.RMode, as clang: (fpcr + (1 << 22)) >> 22 & 3 (arm64);
   to nearest on WebAssembly, which has no other */
CodegenValue virbuild_flt_rounds(CodegenContext *e, uint32_t n)
{
    if (target_is_wasm(e->compile_context))
        return codegen_value_constant(1);
    if (target_is_x64(e->compile_context)) {
        /* (as clang: -mgeneral-regs-only has no control word to read) */
        if (x64_target_has_no_x87(e))
            return codegen_value_constant(1);
        return integer_result(e, virbuild_x86_rounding_mode(e));
    }
    uint32_t x =
        virbuild_insn_append(e, vir::Op::Fpcontrol, vir::Type::I64, 0, 0, 0, 0);
    x = virbuild_insn_append(
        e, vir::Op::Add, vir::Type::I64, 0, x,
        virbuild_constant_integer(e, vir::Type::I64, 1 << 22), 0);
    x = virbuild_insn_append(e, vir::Op::Lshr, vir::Type::I64, 0, x,
                             virbuild_constant_integer(e, vir::Type::I64, 22),
                             0);
    x = virbuild_value_convert(e, x, vir::Type::I32);
    x = virbuild_insn_append(e, vir::Op::And, vir::Type::I32, 0, x,
                             virbuild_constant_integer(e, vir::Type::I32, 3),
                             0);
    return integer_result(e, x);
}

void virbuild_hint(CodegenContext *e, uint32_t word)
{
    virbuild_insn_append(e, vir::Op::Hint, vir::Type::Void, 0, word, 0, 0);
}

void virbuild_debugtrap(CodegenContext *e, uint32_t immediate)
{
    virbuild_insn_append(e, vir::Op::Debugtrap, vir::Type::Void, 0, immediate,
                         0, 0);
}

void virbuild_prefetch(CodegenContext *e, int r, int kind)
{
    uint32_t address = virbuild_register_read(e, r, vir::Type::Ptr);

    virbuild_insn_append(e, vir::Op::Prefetch, vir::Type::Void, 0, address,
                         static_cast<uint32_t>(kind), 0);
}

void virbuild_barrier(CodegenContext *e)
{
    virbuild_insn_append(e, vir::Op::Barrier, vir::Type::Void, 0, 0, 0, 0);
}

void virbuild_dbgrow(CodegenContext *e, uint32_t loc)
{
    e->current_location = loc;
}

void virbuild_label(CodegenContext *e, uint32_t l)
{
    VirbuildContext *context = e->vir_builder;
    uint32_t b = virbuild_label_block(e, l);

    e->is_reachable = true;
    virbuild_insn_append(e, vir::Op::Br, vir::Type::Void, 0, b, 0, 0);
    context->current_block = b;
    virbuild_walk_array_elements_clear(e, UINT32_MAX);
}

void virbuild_jump(CodegenContext *e, uint32_t l)
{
    virbuild_branch_emit(e, virbuild_label_block(e, l));
}
void virbuild_jumpr(CodegenContext *e, int r)
{
    VirbuildContext *context = e->vir_builder;
    if (e->walk_state->instance)
        virbuild_fail(e, virbuild_failure(VirbuildFailureComputedGoto));
    if (context->indirect_dispatch == VIRBUILD_BLOCK_NONE)
        context->indirect_dispatch = virbuild_block_new(e);
    uint32_t target = virbuild_register_read(e, r, vir::Type::Ptr);
    virbuild_tfree(e, r);
    virbuild_variable_write(e, VIRBUILD_JUMP_VARIABLE, context->current_block,
                            target);
    virbuild_branch_emit(e, context->indirect_dispatch);
}

void indirect_target_add(CodegenContext *e, uint32_t ref, uint32_t block)
{
    VirbuildContext *context = e->vir_builder;
    context->indirect_targets.push_back({.reference = ref, .block = block});
}

void virbuild_named(CodegenContext *e, uint32_t ref)
{
    if (e->walk_state->instance)
        virbuild_fail(e, virbuild_failure(VirbuildFailureLabelAddress));
    codegen::indirect_target_add(e, ref, e->vir_builder->current_block);
}
} // namespace codegen

} // extern "C++"
