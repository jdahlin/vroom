/*
 * late-errors.cpp: what is an error only when its code is made, as it is for LLVM: a call of a function declared with
 * the attribute error (a warning: warning) that no pass removed, and an operand of inline assembly that must be a
 * constant and that nothing made one.  Both are asked of a function that stays, after all that is inlined into it.
 */
module;

#include <stdint.h>
#include <string.h>

#include "common/itanium-demangle.h"
#include "diag/diag.h"
#include "port/sync.h"
#include "vir/pass.h"

module codegen;

import :internal;
import :function;
import :builder;

extern "C++" {

namespace codegen
{

namespace
{

/* the function of this unit or another that a call names, 0: none */
uint32_t function_called(const vir::Function &f, const vir::Insn &call)
{
    const vir::Insn &callee = f.insns[call.a];
    if (callee.op != vir::Op::Symaddr ||
        reference_kind(callee.a) != CodegenReferenceSymbol)
        return 0;
    return reference_index(callee.a);
}

void call_report(CodegenContext *e, uint32_t symbol, const Attrs &asked,
                 uint32_t location)
{
    cc::Unit *c = e->compile_context;
    const SymbolInfo called = SymbolInfo::of(c, symbol);
    common::Buffer mangled = {}, name = {};
    common::vtext_append(&mangled, called.name, called.name_length);
    common::vtext_char_append(&mangled, '\0');
    common::ItaniumDemangler *demangler = common::itanium_demangler_new();
    if (!common::itanium_demangle(demangler, mangled.p, &name))
        common::vtext_append(&name, called.name, called.name_length);
    common::itanium_demangler_free(demangler);
    common::vtext_char_append(&name, '\0');

    const char *message = "";
    if (asked.errmsg)
        message = c->strs[asked.errmsg - 1].s;
    if (asked.error_fn == 1) {
        codegen_error_report(e, location,
                             "call to '%s' declared with 'error' attribute: %s",
                             name.p, message);
    } else {
        VLOCK(e->unit->diagnostic_mutex);
        diag::Engine *engine = pp::diagnostics(c->p);
        const diag::Info at = {.what = "warning", .loc = location};
        const diag::Nature nature = diag::warning_of("attribute-warning");
        if (diag::warning_level(engine, nature, location) == diag::LevelError)
            e->unit->errors++;
        diag::warning_report(
            engine, nature, &at,
            "call to '%s' declared with 'warning' attribute: %s", name.p,
            message);
    }
    common::buffer_release(&mangled);
    common::buffer_release(&name);
}

/* -fvcc-kernel: clang proves more of Linux's checks than the passes do, so a call that is left is none */
void call_drop(vir::Insn &call)
{
    if (call.type == vir::Type::Void)
        call = {.op = vir::Op::Nop, .type = vir::Type::Void};
    else if (call.type == vir::Type::F32 || call.type == vir::Type::F64)
        call = {.op = vir::Op::Fconst, .type = call.type};
    else
        call = {.op = vir::Op::Iconst, .type = call.type};
}

/* v, a constant distance from a symbol (the sum an address through the GOT is), made that constant in place: the
   template prints symbol and offset.  Whether it was one */
bool symbol_sum_fold(vir::Function &f, uint32_t v)
{
    uint64_t offset = 0;
    uint32_t at = v;
    for (; f.insns[at].op == vir::Op::Ptradd; at = f.insns[at].a) {
        const vir::Insn &step = f.insns[f.insns[at].b];
        if (step.op != vir::Op::Iconst)
            return false;
        offset += uint64_t{step.c} << 32 | step.b;
    }
    const vir::Insn symbol = f.insns[at];
    if (at == v || symbol.op != vir::Op::Symaddr)
        return false;
    offset += uint64_t{symbol.c} << 32 | symbol.b;
    f.insns[v] = {.op = vir::Op::Symaddr,
                  .type = vir::Type::Ptr,
                  .a = symbol.a,
                  .b = static_cast<uint32_t>(offset),
                  .c = static_cast<uint32_t>(offset >> 32)};
    return true;
}

/* v, whose every bit is known, made that number in place.  Whether they were */
bool proven_value_fold(vir::Function &f, uint32_t v)
{
    if (f.insns[v].op == vir::Op::Iconst || v < f.constant_count ||
        f.insns[v].op == vir::Op::Bparam)
        return false;
    const auto known = vir::value_proven(&f, v);
    if (!known)
        return false;
    f.insns[v] = {.op = vir::Op::Iconst,
                  .type = f.insns[v].type,
                  .b = static_cast<uint32_t>(*known),
                  .c = static_cast<uint32_t>(*known >> 32)};
    return true;
}

/* the operands of an asm or asmgoto that had no value when it was built (VIR_ASM_OPEN);
   false: an error.  `folded`: an instruction became a constant */
bool operands_check(CodegenContext *e, const vir::Insn &in, uint32_t location,
                    bool &folded)
{
    vir::Function &f = e->vir_builder->f;
    const cc::Unit *c = e->compile_context;
    const AstAsmStatement &statement = c->asms[in.a];
    const uint32_t outputs = f.extra[in.b], inputs = f.extra[in.b + 1];
    bool valid = true;

    for (uint32_t k = 0; k < inputs; k++) {
        const uint32_t *pair = &f.extra[in.b + 2 + outputs + 2 * k];
        if (vir_asm_descriptor_kind(pair[0]) != A64AsmOperandImmediate ||
            !(pair[0] & VIR_ASM_OPEN))
            continue;
        const AstAsmOperand &operand =
            statement.ops[vir_asm_descriptor_index(pair[0])];
        const char *constraint = c->strs[operand.constraint - 1].s;
        if (symbol_sum_fold(f, pair[1]) || proven_value_fold(f, pair[1]))
            folded = true;
        const vir::Insn &value = f.insns[pair[1]];
        int64_t printed = 0;
        if (value.op == vir::Op::Symaddr)
            continue;
        if (value.op != vir::Op::Iconst) {
            /* [impl.clang] */
            if (strpbrk(constraint, "insX"))
                codegen_error_report(
                    e, location,
                    "invalid operand for inline asm constraint '%s'",
                    constraint);
            else
                codegen_error_report(
                    e, location,
                    "constraint '%s' expects an integer constant expression",
                    constraint);
            valid = false;
        } else if (const auto number =
                       static_cast<int64_t>(uint64_t{value.c} << 32 | value.b);
                   !gen::asm_immediate(f.target, constraint, number,
                                       vir_asm_open_width(pair[0]), printed)) {
            codegen_error_report(e, location,
                                 "value out of range for constraint '%s'",
                                 constraint);
            valid = false;
        }
    }
    return valid;
}

} // namespace

bool virbuild_pass_late_errors(CodegenContext *e)
{
    vir::Function *f = &e->vir_builder->f;
    bool changed = false;
    bool failed = false;
    uint32_t run = 0, location = 0;

    for (uint32_t i = f->constant_count; i < f->insn_count; i++) {
        vir::Insn &in = f->insns[i];
        while (run < f->location_count && f->locations[run].first <= i)
            location = f->locations[run++].source_location;
        const bool is_assembly =
            in.op == vir::Op::Asm || in.op == vir::Op::Asmgoto;
        if (!is_assembly && !vir::op_is_call(in.op))
            continue;
        uint32_t place = location;
        debug_location_decode(e, &place);
        if (is_assembly) {
            failed |= !operands_check(e, in, place, changed);
            continue;
        }
        const uint32_t symbol = function_called(*f, in);
        if (!symbol)
            continue;
        const Attrs *asked =
            codegen_symbol_attributes(e->compile_context, symbol);
        if (!asked->error_fn)
            continue;
        if (in.op == vir::Op::Call && asked->error_fn == 1 &&
            e->unit->options->vcc_kernel) {
            call_drop(in);
            changed = true;
            continue;
        }
        call_report(e, symbol, *asked, place);
        failed |= asked->error_fn == 1;
    }
    /* (said: its code is not made, but that of the functions it calls is, whose errors are said too) */
    if (failed) {
        virbuild_references_note(e);
        virbuild_fail(e, virbuild_failure(VirbuildFailureEmitterError));
    }
    if (changed && !vir::canon(f))
        virbuild_fail(e, virbuild_failure(VirbuildFailureBuildFailed));
    return changed;
}

} // namespace codegen

} // extern "C++"
