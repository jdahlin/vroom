/*
 * lower-llvm.cpp: the functions of extern blocks that are LLVM's intrinsics
 * for x86-64 (#[link_name = "llvm.x86.sse2.psad.bw"]), over which the
 * library's core::arch is written.  Those on vectors are what clang's builtins
 * are, which the back end has (codegen/x86-stencil.h); the others are written
 * in Rust (arch.cpp, `__llvm`).
 */
module;

#include <algorithm>
#include <array>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <string_view>

module rust;

import :internal;
import :check;
import :lower;

extern "C++" {

namespace rust
{

namespace
{

struct Row {
    std::string_view name;    /* without "llvm.x86." */
    std::string_view builtin; /* without "__builtin_ia32_" */
};

constexpr auto builtins = std::to_array<Row>({
    {.name = "avx.cmp.pd.256", .builtin = "cmppd256"},
    {.name = "avx.cmp.ps.256", .builtin = "cmpps256"},
    {.name = "avx.cvt.pd2dq.256", .builtin = "cvtpd2dq256"},
    {.name = "avx.cvt.ps2dq.256", .builtin = "cvtps2dq256"},
    {.name = "avx.cvtt.pd2dq.256", .builtin = "cvttpd2dq256"},
    {.name = "avx.cvtt.ps2dq.256", .builtin = "cvttps2dq256"},
    {.name = "avx.dp.ps.256", .builtin = "dpps256"},
    {.name = "avx.ldu.dq.256", .builtin = "lddqu256"},
    {.name = "avx.max.pd.256", .builtin = "maxpd256"},
    {.name = "avx.max.ps.256", .builtin = "maxps256"},
    {.name = "avx.min.pd.256", .builtin = "minpd256"},
    {.name = "avx.min.ps.256", .builtin = "minps256"},
    {.name = "avx.ptestnzc.256", .builtin = "ptestnzc256"},
    {.name = "avx.rcp.ps.256", .builtin = "rcpps256"},
    {.name = "avx.round.pd.256", .builtin = "roundpd256"},
    {.name = "avx.round.ps.256", .builtin = "roundps256"},
    {.name = "avx.rsqrt.ps.256", .builtin = "rsqrtps256"},
    {.name = "avx.vpermilvar.pd", .builtin = "vpermilvarpd"},
    {.name = "avx.vpermilvar.pd.256", .builtin = "vpermilvarpd256"},
    {.name = "avx.vpermilvar.ps", .builtin = "vpermilvarps"},
    {.name = "avx.vpermilvar.ps.256", .builtin = "vpermilvarps256"},
    {.name = "avx.vtestc.pd.256", .builtin = "vtestcpd256"},
    {.name = "avx.vtestc.ps.256", .builtin = "vtestcps256"},
    {.name = "avx.vtestnzc.pd", .builtin = "vtestnzcpd"},
    {.name = "avx.vtestnzc.pd.256", .builtin = "vtestnzcpd256"},
    {.name = "avx.vtestnzc.ps", .builtin = "vtestnzcps"},
    {.name = "avx.vtestnzc.ps.256", .builtin = "vtestnzcps256"},
    {.name = "avx.vtestz.pd.256", .builtin = "vtestzpd256"},
    {.name = "avx.vtestz.ps.256", .builtin = "vtestzps256"},
    {.name = "avx.vzeroall", .builtin = "vzeroall"},
    {.name = "avx.vzeroupper", .builtin = "vzeroupper"},
    {.name = "avx2.gather.d.d", .builtin = "gatherd_d"},
    {.name = "avx2.gather.d.d.256", .builtin = "gatherd_d256"},
    {.name = "avx2.gather.d.pd", .builtin = "gatherd_pd"},
    {.name = "avx2.gather.d.pd.256", .builtin = "gatherd_pd256"},
    {.name = "avx2.gather.d.ps", .builtin = "gatherd_ps"},
    {.name = "avx2.gather.d.ps.256", .builtin = "gatherd_ps256"},
    {.name = "avx2.gather.d.q", .builtin = "gatherd_q"},
    {.name = "avx2.gather.d.q.256", .builtin = "gatherd_q256"},
    {.name = "avx2.gather.q.d", .builtin = "gatherq_d"},
    {.name = "avx2.gather.q.d.256", .builtin = "gatherq_d256"},
    {.name = "avx2.gather.q.pd", .builtin = "gatherq_pd"},
    {.name = "avx2.gather.q.pd.256", .builtin = "gatherq_pd256"},
    {.name = "avx2.gather.q.ps", .builtin = "gatherq_ps"},
    {.name = "avx2.gather.q.ps.256", .builtin = "gatherq_ps256"},
    {.name = "avx2.gather.q.q", .builtin = "gatherq_q"},
    {.name = "avx2.gather.q.q.256", .builtin = "gatherq_q256"},
    {.name = "avx2.mpsadbw", .builtin = "mpsadbw256"},
    {.name = "avx2.packssdw", .builtin = "packssdw256"},
    {.name = "avx2.packsswb", .builtin = "packsswb256"},
    {.name = "avx2.packusdw", .builtin = "packusdw256"},
    {.name = "avx2.packuswb", .builtin = "packuswb256"},
    {.name = "avx2.pavg.b", .builtin = "pavgb256"},
    {.name = "avx2.pavg.w", .builtin = "pavgw256"},
    {.name = "avx2.pmulh.w", .builtin = "pmulhw256"},
    {.name = "avx2.pmulhu.w", .builtin = "pmulhuw256"},
    {.name = "avx2.permd", .builtin = "permvarsi256"},
    {.name = "avx2.permps", .builtin = "permvarsf256"},
    {.name = "avx2.pmadd.ub.sw", .builtin = "pmaddubsw256"},
    {.name = "avx2.pmadd.wd", .builtin = "pmaddwd256"},
    {.name = "avx2.pmul.hr.sw", .builtin = "pmulhrsw256"},
    {.name = "avx2.psad.bw", .builtin = "psadbw256"},
    {.name = "avx2.pshuf.b", .builtin = "pshufb256"},
    {.name = "avx2.psign.b", .builtin = "psignb256"},
    {.name = "avx2.psign.d", .builtin = "psignd256"},
    {.name = "avx2.psign.w", .builtin = "psignw256"},
    {.name = "avx2.psll.d", .builtin = "pslld256"},
    {.name = "avx2.psll.q", .builtin = "psllq256"},
    {.name = "avx2.psll.w", .builtin = "psllw256"},
    {.name = "avx2.psra.d", .builtin = "psrad256"},
    {.name = "avx2.psra.w", .builtin = "psraw256"},
    {.name = "avx2.psrl.d", .builtin = "psrld256"},
    {.name = "avx2.psrl.q", .builtin = "psrlq256"},
    {.name = "avx2.psrl.w", .builtin = "psrlw256"},
    {.name = "avx2.vpdpbssd.128", .builtin = "vpdpbssd128"},
    {.name = "avx2.vpdpbssd.256", .builtin = "vpdpbssd256"},
    {.name = "avx2.vpdpbssds.128", .builtin = "vpdpbssds128"},
    {.name = "avx2.vpdpbssds.256", .builtin = "vpdpbssds256"},
    {.name = "avx2.vpdpbsud.128", .builtin = "vpdpbsud128"},
    {.name = "avx2.vpdpbsud.256", .builtin = "vpdpbsud256"},
    {.name = "avx2.vpdpbsuds.128", .builtin = "vpdpbsuds128"},
    {.name = "avx2.vpdpbsuds.256", .builtin = "vpdpbsuds256"},
    {.name = "avx2.vpdpbuud.128", .builtin = "vpdpbuud128"},
    {.name = "avx2.vpdpbuud.256", .builtin = "vpdpbuud256"},
    {.name = "avx2.vpdpbuuds.128", .builtin = "vpdpbuuds128"},
    {.name = "avx2.vpdpbuuds.256", .builtin = "vpdpbuuds256"},
    {.name = "avx2.vpdpwsud.128", .builtin = "vpdpwsud128"},
    {.name = "avx2.vpdpwsud.256", .builtin = "vpdpwsud256"},
    {.name = "avx2.vpdpwsuds.128", .builtin = "vpdpwsuds128"},
    {.name = "avx2.vpdpwsuds.256", .builtin = "vpdpwsuds256"},
    {.name = "avx2.vpdpwusd.128", .builtin = "vpdpwusd128"},
    {.name = "avx2.vpdpwusd.256", .builtin = "vpdpwusd256"},
    {.name = "avx2.vpdpwusds.128", .builtin = "vpdpwusds128"},
    {.name = "avx2.vpdpwusds.256", .builtin = "vpdpwusds256"},
    {.name = "avx2.vpdpwuud.128", .builtin = "vpdpwuud128"},
    {.name = "avx2.vpdpwuud.256", .builtin = "vpdpwuud256"},
    {.name = "avx2.vpdpwuuds.128", .builtin = "vpdpwuuds128"},
    {.name = "avx2.vpdpwuuds.256", .builtin = "vpdpwuuds256"},
    {.name = "sse2.maskmov.dqu", .builtin = "maskmovdqu"},
    {.name = "sse4a.extrq", .builtin = "extrq"},
    {.name = "sse4a.extrqi", .builtin = "extrqi"},
    {.name = "sse4a.insertq", .builtin = "insertq"},
    {.name = "sse4a.insertqi", .builtin = "insertqi"},
    {.name = "vcvtps2ph.128", .builtin = "vcvtps2ph"},
    {.name = "vcvtps2ph.256", .builtin = "vcvtps2ph256"},
    {.name = "vsha512msg1", .builtin = "vsha512msg1"},
    {.name = "vsha512msg2", .builtin = "vsha512msg2"},
    {.name = "vsha512rnds2", .builtin = "vsha512rnds2"},
    {.name = "vsm3msg1", .builtin = "vsm3msg1"},
    {.name = "vsm3msg2", .builtin = "vsm3msg2"},
    {.name = "vsm3rnds2", .builtin = "vsm3rnds2"},
    {.name = "vsm4key4128", .builtin = "vsm4key4128"},
    {.name = "vsm4key4256", .builtin = "vsm4key4256"},
    {.name = "vsm4rnds4128", .builtin = "vsm4rnds4128"},
    {.name = "vsm4rnds4256", .builtin = "vsm4rnds4256"},
});

/* an instruction on 16 bytes, the result in a register too */
struct Instruction {
    enum class Shape : uint8_t { Unary, Binary, Immediate, UnaryImmediate };
    std::string_view name; /* without "llvm.x86." */
    const char *mnemonic;
    Shape shape;
};
using Shape = Instruction::Shape;

/* (of 16 bytes the back end has the operators: C's headers are written with
   those) */
constexpr auto instructions = std::to_array<Instruction>({
    {.name = "sse2.cvttpd2dq", .mnemonic = "cvttpd2dq", .shape = Shape::Unary},
    {.name = "sse2.cvttps2dq", .mnemonic = "cvttps2dq", .shape = Shape::Unary},
    {.name = "sse2.cvtps2dq", .mnemonic = "cvtps2dq", .shape = Shape::Unary},
    {.name = "sse.rcp.ps", .mnemonic = "rcpps", .shape = Shape::Unary},
    {.name = "sse.rsqrt.ps", .mnemonic = "rsqrtps", .shape = Shape::Unary},
    {.name = "sse.max.ps", .mnemonic = "maxps", .shape = Shape::Binary},
    {.name = "sse.min.ps", .mnemonic = "minps", .shape = Shape::Binary},
    {.name = "sse.cmp.ps", .mnemonic = "cmpps", .shape = Shape::Immediate},
    {.name = "sse2.max.pd", .mnemonic = "maxpd", .shape = Shape::Binary},
    {.name = "sse2.min.pd", .mnemonic = "minpd", .shape = Shape::Binary},
    {.name = "sse2.cmp.pd", .mnemonic = "cmppd", .shape = Shape::Immediate},
    {.name = "sse2.pmadd.wd", .mnemonic = "pmaddwd", .shape = Shape::Binary},
    {.name = "sse2.packssdw.128",
     .mnemonic = "packssdw",
     .shape = Shape::Binary},
    {.name = "sse2.packsswb.128",
     .mnemonic = "packsswb",
     .shape = Shape::Binary},
    {.name = "sse2.packuswb.128",
     .mnemonic = "packuswb",
     .shape = Shape::Binary},
    {.name = "sse41.packusdw", .mnemonic = "packusdw", .shape = Shape::Binary},
    {.name = "sse2.pavg.b", .mnemonic = "pavgb", .shape = Shape::Binary},
    {.name = "sse2.pavg.w", .mnemonic = "pavgw", .shape = Shape::Binary},
    {.name = "sse2.pmulh.w", .mnemonic = "pmulhw", .shape = Shape::Binary},
    {.name = "sse2.pmulhu.w", .mnemonic = "pmulhuw", .shape = Shape::Binary},
    {.name = "sse2.psad.bw", .mnemonic = "psadbw", .shape = Shape::Binary},
    {.name = "ssse3.pmadd.ub.sw.128",
     .mnemonic = "pmaddubsw",
     .shape = Shape::Binary},
    {.name = "ssse3.pmul.hr.sw.128",
     .mnemonic = "pmulhrsw",
     .shape = Shape::Binary},
    {.name = "ssse3.pshuf.b.128", .mnemonic = "pshufb", .shape = Shape::Binary},
    {.name = "sse2.psll.w", .mnemonic = "psllw", .shape = Shape::Binary},
    {.name = "sse2.psll.d", .mnemonic = "pslld", .shape = Shape::Binary},
    {.name = "sse2.psll.q", .mnemonic = "psllq", .shape = Shape::Binary},
    {.name = "sse2.psra.w", .mnemonic = "psraw", .shape = Shape::Binary},
    {.name = "sse2.psra.d", .mnemonic = "psrad", .shape = Shape::Binary},
    {.name = "sse2.psrl.w", .mnemonic = "psrlw", .shape = Shape::Binary},
    {.name = "sse2.psrl.d", .mnemonic = "psrld", .shape = Shape::Binary},
    {.name = "sse2.psrl.q", .mnemonic = "psrlq", .shape = Shape::Binary},
    {.name = "sse41.round.ps",
     .mnemonic = "roundps",
     .shape = Shape::UnaryImmediate},
});

constexpr std::string_view llvm = "llvm.", x86 = "llvm.x86.";

} // namespace

static std::string_view link_name_of(const Unit &unit, const Function &f)
{
    if (!f.link_name || f.body)
        return {};
    return {unit.text_of(f.link_name),
            static_cast<size_t>(unit.length_of(f.link_name))};
}

bool is_llvm_function(const Unit &unit, const Function &f)
{
    return link_name_of(unit, f).starts_with(llvm);
}

/* the function of `__llvm` for f: its name with a _ for each point.  Null:
   there is none */
static Function *written_for(Unit &unit, const Function &f)
{
    const Definitions *written =
        unit.definitions(unit.core, unit.intern("__llvm"));
    if (!written || !written->submodule)
        return nullptr;
    OwnedArray<char> name;
    for (const char c : link_name_of(unit, f)) {
        if (c == '.')
            name.push_back('_');
        else
            name.push_back(c);
    }
    const Definitions *d = unit.definitions(
        written->submodule,
        unit.intern(name.data(), static_cast<uint32_t>(name.size())));
    if (!d)
        return nullptr;
    return d->function;
}

InstructionType FunctionLowering::instruction_type(Type *t)
{
    if (const Lanes lanes = lanes_of(t, {}); lanes.count)
        return {.lane = scalar_of(*lanes.element),
                .lanes = static_cast<uint32_t>(lanes.count)};
    if (form_of(t) == Form::Nothing)
        return {.is_void = true};
    return {.lane = scalar_of(*t)};
}

/* one instruction on whole registers; id 0: it is none that this does */
Value FunctionLowering::one_instruction(const codegen::X86Operator &op,
                                        const SignatureTypes &signature,
                                        const Value *arguments, Value into)
{
    using Kind = codegen::X86Operator::Kind;
    constexpr uint64_t one = 16, wide = 32;
    if (op.kind != Kind::Whole && op.kind != Kind::Halved &&
        op.kind != Kind::Count && op.kind != Kind::Scalar)
        return {};
    uint32_t count = op.operands;
    if (op.kind == Kind::Count)
        count = 1;
    const uint64_t size = program.layout_of(signature.parameters[0]).size;
    if (count > 2 || (size != one && size != wide) ||
        size > vector_registers().bytes)
        return {};
    vir::Type type = vir::Type::I64x2;
    if (size == wide)
        type = vir::Type::I64x4;
    std::array<Value, 2> x;
    for (uint32_t i = 0; i < count; i++) {
        uint32_t from = i;
        if (op.kind != Kind::Count && count > 1)
            from = op.order[i];
        x[i] =
            b.load_vector(arguments[from], type,
                          program.layout_of(signature.parameters[from]).align);
    }
    if (op.kind == Kind::Count)
        x[1] = b.load_vector(arguments[1], vir::Type::I64x2, one);
    else if (count == 1)
        x[1] = x[0];
    if (op.kind == Kind::Scalar)
        return b.convert(b.x86(vir::Type::I32, x[0], x[0], op.code),
                         Scalar::U32, scalar_of(*signature.result));
    const Layout &made = program.layout_of(signature.result);
    if (made.size != size)
        return {};
    if (!into.id)
        into = slot_of(signature.result);
    b.store_vector(into, b.x86(type, x[0], x[1], op.code), made.align);
    return into;
}

/* the builtin's code reads its operands and writes its result in one block:
   the result first, each in whole 16 bytes */
Value FunctionLowering::by_stencil(const X86Stencil &stencil,
                                   const SignatureTypes &signature,
                                   const Value *arguments, Value into)
{
    constexpr uint64_t each = 16;
    const uint64_t made = program.layout_of(signature.result).size;
    uint64_t size = common::align_up_power(made, each);
    for (uint32_t i = 0; i < signature.parameters.count; i++)
        if (stencil.in_block >> i & 1)
            size += common::align_up_power(
                program.layout_of(signature.parameters[i]).size, each);
    const Value block =
        make_slot(std::max(size, each), static_cast<uint32_t>(each));
    uint64_t at = common::align_up_power(made, each);
    for (uint32_t i = 0; i < signature.parameters.count; i++) {
        if (!(stencil.in_block >> i & 1))
            continue;
        store(signature.parameters[i],
              b.offset(block, static_cast<int64_t>(at)), arguments[i]);
        at += common::align_up_power(
            program.layout_of(signature.parameters[i]).size, each);
    }
    b.stencil(stencil.code.code, block, stencil.code.constants);
    if (!made)
        return {};
    if (form_of(signature.result) != Form::Memory)
        return load(signature.result, block);
    if (!into.id)
        into = slot_of(signature.result);
    store(signature.result, into, block);
    return into;
}

/* the call of one that is written in Rust: its const parameters are the last
   arguments.  Null: one of those is not known */
Type *FunctionLowering::written_llvm(Function &written,
                                     const SignatureTypes &signature,
                                     const Value *arguments)
{
    OwnedArray<Type *> constants;
    for (uint32_t i = written.parameters.count; i < signature.parameters.count;
         i++) {
        uint64_t bits = 0;
        if (!b.constant_bits(arguments[i], bits))
            return nullptr;
        Type *t = signature.parameters[i];
        constants.push_back(types.constant(t, integer_wrapped(Bits{bits}, *t)));
    }
    return types.definition(&written, unit.pool.list(constants));
}

/* one of `instructions`; id 0: it is none, or its immediate is not known */
Value FunctionLowering::known_instruction(std::string_view name,
                                          const SignatureTypes &signature,
                                          const Value *arguments, Value into)
{
    constexpr uint32_t one = 16;
    for (const Instruction &row : instructions) {
        if (row.name != name)
            continue;
        const bool is_unary =
            row.shape == Shape::Unary || row.shape == Shape::UnaryImmediate;
        const bool has_immediate =
            row.shape == Shape::Immediate || row.shape == Shape::UnaryImmediate;
        uint64_t immediate = 0;
        uint32_t code = 0;
        int byte = -1;
        if (has_immediate) {
            if (!b.constant_bits(arguments[signature.parameters.count - 1],
                                 immediate))
                return {};
            byte = static_cast<int>(immediate & 0xff);
        }
        if (!codegen::x64_instruction_named(row.mnemonic, is_unary, byte,
                                            &code))
            return {};
        const Value x = b.load_vector(arguments[0], vir::Type::I64x2, one);
        Value y = x;
        if (!is_unary)
            y = b.load_vector(arguments[1], vir::Type::I64x2, one);
        if (!into.id)
            into = slot_of(signature.result);
        b.store_vector(into, b.x86(vir::Type::I64x2, x, y, code), one);
        done_in_registers();
        return into;
    }
    return {};
}

/* a call of an intrinsic of LLVM's */
Value FunctionLowering::call_llvm(Type *definition, const Value *arguments,
                                  Value into)
{
    const std::string_view name = link_name_of(unit, *definition->function);
    const SignatureTypes signature = program.lowered_signature(definition);
    if (Function *text = written_for(unit, *definition->function))
        if (Type *own = written_llvm(*text, signature, arguments))
            return call_function(own, arguments, into);
    const Row *found = nullptr;
    if (name.starts_with(x86) && b.targets_x86_64()) {
        std::string_view instruction = name;
        instruction.remove_prefix(x86.size());
        if (const Value made =
                known_instruction(instruction, signature, arguments, into);
            made.id)
            return made;
        for (const Row &one : builtins)
            if (one.name == instruction)
                found = &one;
    }
    X86Stencil stencil;
    if (found) {
        OwnedArray<InstructionOperand> operands;
        for (uint32_t i = 0; i < signature.parameters.count; i++) {
            InstructionOperand operand{
                .type = instruction_type(signature.parameters[i])};
            uint64_t bits = 0;
            if (!operand.type.lanes && b.constant_bits(arguments[i], bits)) {
                operand.is_constant = true;
                operand.value = static_cast<int64_t>(bits);
            }
            operands.push_back(operand);
        }
        Symbol own = instance->symbol;
        if (!own)
            own = instance->tracked_symbol;
        stencil = crate.object.stencil(
            found->builtin, instruction_type(signature.result), operands, own);
    }
    if (!stencil.is_known) {
        unit.error(calling, nullptr, "LLVM's `%.*s` is not supported",
                   static_cast<int>(name.size()), name.data());
        return anything(signature.result, into);
    }
    done_in_registers();
    if (const Value made =
            one_instruction(stencil.op, signature, arguments, into);
        made.id)
        return made;
    if (stencil.code.problem != codegen::X86StencilCode::Problem::None) {
        unit.error(calling, nullptr,
                   "LLVM's `%.*s` needs constants or a target feature that "
                   "are not there",
                   static_cast<int>(name.size()), name.data());
        return anything(signature.result, into);
    }
    return by_stencil(stencil, signature, arguments, into);
}

} // namespace rust

} // extern "C++"
