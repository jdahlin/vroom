/* x86 records -> structured assembler operands. Encoding, relocations and
 * branch relaxation belong to the existing assembler, shared with -S input. */
module;

#include <array>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "common/fail.h"
#include "common/literal.h"
#include "../as/operand.h" /* layering: as's own */

module codegen;

import :internal;
import :x64;

extern "C++" {

namespace codegen
{

bool x64_record_object_prepare(CodegenContext *e, const Record *i, Record *out)
{
    /* a ymm or zmm load, store or copy: through the assembler's text */
    if ((i->opcode == X64OpLd || i->opcode == X64OpSt ||
         i->opcode == X64OpMov || i->opcode == X64OpLdx ||
         i->opcode == X64OpStx) &&
        i->size > 16)
        return false;
    switch (i->opcode) {
    case X64OpLabel:
    case X64OpMov:
    case X64OpMovi:
    case X64OpLd:
    case X64OpLdx:
    case X64OpSt:
    case X64OpSti:
    case X64OpStx:
    case X64OpStxi:
    case X64OpLea:
    case X64OpLeascale:
    case X64OpAdd:
    case X64OpSub:
    case X64OpAnd:
    case X64OpOr:
    case X64OpXor:
    case X64OpImul:
    case X64OpAdc:
    case X64OpSbb:
    case X64OpAddi:
    case X64OpSubi:
    case X64OpAndi:
    case X64OpOri:
    case X64OpXori:
    case X64OpShli:
    case X64OpShri:
    case X64OpSari:
    case X64OpRoli:
    case X64OpShl:
    case X64OpShr:
    case X64OpSar:
    case X64OpImuli:
    case X64OpNeg:
    case X64OpNot:
    case X64OpCmp:
    case X64OpCmpi:
    case X64OpTest:
    case X64OpTestr:
    case X64OpTesti:
    case X64OpCmov:
    case X64OpSetcc:
    case X64OpJmp:
    case X64OpJcc:
    case X64OpPush:
    case X64OpPop:
    case X64OpCqo:
    case X64OpLeal:
    case X64OpMfence:
    case X64OpUd2:
    case X64OpBsf:
    case X64OpBsr:
    case X64OpPopcnt:
    case X64OpTzcnt:
    case X64OpLzcnt:
    case X64OpBlsr:
    case X64OpBlsi:
    case X64OpBlsmsk:
    case X64OpAndn:
    case X64OpMulw:
    case X64OpSmulw:
    case X64OpDiv:
    case X64OpIdiv:
    case X64OpExt:
    case X64OpFadd:
    case X64OpFsub:
    case X64OpFmul:
    case X64OpFdiv:
    case X64OpFxor:
    case X64OpCallm:
    case X64OpJmpm:
        break;
    case X64OpCallr:
    case X64OpJmpr:
        if (e->unit->options->xcf & 4)
            return false;
        break;
    case X64OpCall:
        if (target_is_win64(e->compile_context) &&
            codegen_symbol_needs_got(e->compile_context, i->reference))
            return false; /* (callq *__imp_f(%rip): text) */
        break;
    default:
        return false;
    }
    *out = *i;
    if (i->opcode == X64OpLd || i->opcode == X64OpLdx || i->opcode == X64OpSt ||
        i->opcode == X64OpSti || i->opcode == X64OpStx ||
        i->opcode == X64OpStxi || i->opcode == X64OpLea ||
        i->opcode == X64OpCallm || i->opcode == X64OpJmpm) {
        if (i->registers[1] == X64RegisterFrame) {
            int64_t off = i->offset + e->x64_context->frame_size - 8 -
                          e->x64_context->stack_pointer_delta;
            /* Preserve the textual path for a displacement wider than rec.off. */
            if (off < INT32_MIN || off > INT32_MAX)
                return false;
            out->registers[1] = Rsp;
            out->offset = static_cast<int32_t>(off);
        } else if (i->registers[1] == Rbp && i->offset < 0 &&
                   e->walk_state->frame_alignment > 16)
            out->registers[1] = R12;
        else if (i->registers[1] == Rbp && i->offset < 0)
            out->offset = static_cast<int32_t>(
                i->offset -
                e->x64_context
                    ->wsave); /* (the Windows frame's save area, print.c) */
    }
    return true;
}

static void x64_encode_register(as::XOp *operand, int r, int size)
{
    memset(operand, 0, sizeof *operand);
    operand->kind = as::XkReg;
    if (x64_register_is_xmm(r)) {
        operand->cls = as::XrXmm;
        operand->reg = static_cast<uint8_t>(r - Xmm0);
        operand->size = 16;
    } else {
        operand->cls = as::XrGpr;
        operand->reg = static_cast<uint8_t>(r);
        operand->size = static_cast<uint8_t>(size);
        operand->needrex = size == 1 && r >= 4;
    }
}

static void x64_encode_immediate(as::XOp *operand, int64_t v)
{
    memset(operand, 0, sizeof *operand);
    operand->kind = as::XkImm;
    operand->v.c = v;
    operand->hasv = 1;
}

static uint32_t x64_encode_label(CodegenCommitContext *context, uint32_t fid,
                                 uint32_t label)
{
    size_t index = label % (std::size(context->x64_labels));
    if (context->x64_labels[index].symbol &&
        context->x64_labels[index].function == fid &&
        context->x64_labels[index].label == label)
        return context->x64_labels[index].symbol;
    context->name_buffer.n = 0;
    x64_label_name_append(&context->name_buffer, fid, label);
    uint32_t symbol = as::symbol_by_name(
        context->assembler, context->name_buffer.p, context->name_buffer.n);
    context->x64_labels[index].function = fid;
    context->x64_labels[index].label = label;
    context->x64_labels[index].symbol = symbol;
    return symbol;
}

static void x64_encode_memory(as::XOp *operand, CodegenCommitContext *context,
                              const Record *i)
{
    memset(operand, 0, sizeof *operand);
    operand->kind = as::XkMem;
    operand->base = static_cast<int8_t>(i->registers[1]);
    operand->index = -1;
    operand->scale = 1;
    operand->hasv = 1;
    if (i->registers[1] == Rip) {
        operand->base = 16;
        uint32_t reference = i->reference;
        if (reference_kind(reference) == CodegenReferenceTlsLe) {
            reference = reference_make(CodegenReferenceSymbol,
                                       reference_index(reference));
            operand->base = -1;
            operand->seg = 0x64;
            operand->mod = as::XmTpoff;
        }
        operand->v = as::symbol_value(
            context->assembler,
            codegen_commit_code_symbol_find(context, reference), i->offset);
    } else {
        if (x64_record_is_thread_load(*i))
            operand->seg = 0x64;
        operand->v.c = i->offset;
    }
    if (i->opcode == X64OpLdx || i->opcode == X64OpStx ||
        i->opcode == X64OpStxi ||
        ((i->opcode == X64OpCallm || i->opcode == X64OpJmpm) &&
         i->registers[3] != X64RegisterNone)) {
        operand->index = static_cast<int8_t>(i->registers[3]);
        operand->scale = static_cast<uint8_t>(1u << i->shift);
    }
}

static int x64_encode_instruction(CodegenCommitContext *context,
                                  const char *name, int sz, as::XOp *o, int n)
{
    char mn[32];
    size_t k = strlen(name);
    memcpy(mn, name, k);
    if (sz) {
        if (sz == 8) {
            mn[k++] = 'q';
        } else if (sz == 4) {
            mn[k++] = 'l';
        } else if (sz == 2) {
            mn[k++] = 'w';
        } else {
            mn[k++] = 'b';
        }
    }
    mn[k] = 0;
    return as::x64_insn(context->assembler, mn, o, n);
}

int x64_function_commit(CodegenCommitContext *context, const char *p, size_t n)
{
    uint32_t fid = *reinterpret_cast<const uint32_t *>(p);
    const auto *in = reinterpret_cast<const Record *>(p + 8);
    const Record *end = in + (n - 8) / sizeof *in;
    // NOLINTNEXTLINE(modernize-avoid-c-arrays): a table indexed by its designators
    static constexpr auto integer_op =
        common::indexed_table<as::X64Op, X64OpCount>({{X64OpAdd, as::X64oAdd},
                                                      {X64OpAddi, as::X64oAdd},
                                                      {X64OpSub, as::X64oSub},
                                                      {X64OpSubi, as::X64oSub},
                                                      {X64OpAnd, as::X64oAnd},
                                                      {X64OpAndi, as::X64oAnd},
                                                      {X64OpOr, as::X64oOr},
                                                      {X64OpOri, as::X64oOr},
                                                      {X64OpXor, as::X64oXor},
                                                      {X64OpXori, as::X64oXor},
                                                      {X64OpAdc, as::X64oAdc},
                                                      {X64OpSbb, as::X64oSbb}});
    // NOLINTNEXTLINE(modernize-avoid-c-arrays): a table indexed by its designators
    static constexpr auto shift =
        common::indexed_table<const char *, (X64OpSar) + 1>(
            {{X64OpShli, "shl"},
             {X64OpShri, "shr"},
             {X64OpSari, "sar"},
             {X64OpRoli, "rol"},
             {X64OpShl, "shl"},
             {X64OpShr, "shr"},
             {X64OpSar, "sar"}});
    for (const Record *i = in; i != end; i++) {
        int sz = i->size, count = 2, op = -1;
        const char *mn = nullptr;
        char name[24];
        as::XOp o[3];
        if (i->opcode == X64OpLabel) {
            if (as::label_define_symbol(
                    context->assembler,
                    x64_encode_label(context, fid, i->label)))
                return -1;
            continue;
        }
        if (i->opcode == X64OpJmp || i->opcode == X64OpJcc) {
            uint32_t target = x64_encode_label(context, fid, i->label);
            int condition_2 = 0;
            if (i->opcode == X64OpJmp) {
                condition_2 = 16;
            } else {
                condition_2 = static_cast<int>(i->condition);
            }
            if (as::x64_direct_branch(context->assembler, condition_2, target,
                                      as::XmNone))
                return -1;
            continue;
        }
        if (i->opcode == X64OpCall) {
            uint32_t target =
                codegen_commit_code_symbol_find(context, i->reference);
            bool plt = context->compile_context->o->pic &&
                       (reference_kind(i->reference) == CodegenReferenceName ||
                        codegen_symbol_needs_got(context->compile_context,
                                                 i->reference));
            int selected = 0;
            if (plt) {
                selected = as::XmPlt;
            } else {
                selected = as::XmNone;
            }
            if (as::x64_direct_branch(context->assembler, -1, target, selected))
                return -1;
            continue;
        }
        /* Most binary instructions write operand 1. Select its register and
		 * width here, then build it once after decoding the record. */
        int dst = i->registers[0], dst_size = sz;
        switch (i->opcode) {
        case X64OpMov:
            x64_encode_register(&o[0], i->registers[1], sz);
            mn = "mov";
            if (!x64_register_is_xmm(i->registers[0]) &&
                !x64_register_is_xmm(i->registers[1]))
                op = as::X64oMov;
            if (x64_register_is_xmm(i->registers[0]) &&
                x64_register_is_xmm(i->registers[1])) {
                mn = "movaps";
                sz = 0;
            } else if (x64_register_is_xmm(i->registers[0]) ||
                       x64_register_is_xmm(i->registers[1])) {
                if (sz == 4) {
                    mn = "movd";
                } else {
                    mn = "movq";
                }
                sz = 0;
            }
            break;
        case X64OpMovi:
            if (as::x64_mov_immediate(context->assembler, dst, sz,
                                      i->immediate))
                return -1;
            continue;
        case X64OpLd:
        case X64OpLdx:
        case X64OpExt:
            if (i->opcode == X64OpExt && i->shift) {
                /* bits 8-15: %ah..%bh, numbers 4-7 with no REX prefix */
                /* (only %ah, %ch, %dh and %bh exist) */
                VCHECK(i->registers[1] <= Rbx);
                x64_encode_register(&o[0], i->registers[1] + 4, 1);
                o[0].needrex = 0;
                o[0].hi8 = 1;
            } else if (i->opcode == X64OpExt)
                x64_encode_register(&o[0], i->registers[1], sz);
            else
                x64_encode_memory(&o[0], context, i);
            if (x64_register_is_xmm(i->registers[0])) {
                if (sz == 4) {
                    mn = "movss";
                } else if (sz == 8) {
                    mn = "movsd";
                } else {
                    mn = "movups";
                }
                sz = 0;
            } else {
                if (i->condition || sz == 8) {
                    dst_size = 8;
                } else {
                    dst_size = 4;
                }
                if (sz == dst_size) {
                    op = as::X64oMov;
                } else if (i->condition) {
                    op = as::X64oMovsx;
                } else {
                    op = as::X64oMovzx;
                }
            }
            break;
        case X64OpSti:
            dst = -1; /* memory destination */
            mn = "mov";
            op = as::X64oMov;
            x64_encode_immediate(&o[0], codegen::x64_store_immediate(i));
            x64_encode_memory(&o[1], context, i);
            break;
        case X64OpStxi:
            dst = -1; /* memory destination */
            mn = "mov";
            op = as::X64oMov;
            x64_encode_immediate(&o[0],
                                 codegen::x64_indexed_store_immediate(i));
            x64_encode_memory(&o[1], context, i);
            break;
        case X64OpSt:
        case X64OpStx:
            dst = -1; /* memory destination */
            mn = "mov";
            x64_encode_register(&o[0], i->registers[2], sz);
            x64_encode_memory(&o[1], context, i);
            if (!x64_register_is_xmm(i->registers[2]))
                op = as::X64oMov;
            if (x64_register_is_xmm(i->registers[2])) {
                if (sz == 4) {
                    mn = "movss";
                } else if (sz == 8) {
                    mn = "movsd";
                } else {
                    mn = "movups";
                }
                sz = 0;
            }
            break;
        case X64OpLea:
            op = as::X64oLea;
            x64_encode_memory(&o[0], context, i);
            break;
        case X64OpLeascale:
            op = as::X64oLea;
            o[0] = VCC_LITERAL(as::XOp, .kind = as::XkMem,
                               .base = (int8_t)i->registers[1],
                               .index = (int8_t)i->registers[2],
                               .scale = (uint8_t)(1u << i->shift));
            break;
        case X64OpAdd:
        case X64OpSub:
        case X64OpAnd:
        case X64OpOr:
        case X64OpXor:
        case X64OpAdc:
        case X64OpSbb:
            op = integer_op[i->opcode];
            if (i->registers[2] == X64RegisterNone)
                x64_encode_immediate(&o[0], i->immediate);
            else
                x64_encode_register(&o[0], i->registers[2], sz);
            break;
        case X64OpAddi:
        case X64OpSubi:
        case X64OpAndi:
        case X64OpOri:
        case X64OpXori:
            op = integer_op[i->opcode];
            x64_encode_immediate(&o[0], i->immediate);
            break;
        case X64OpImul:
            mn = "imul";
            x64_encode_register(&o[0], i->registers[2], sz);
            break;
        case X64OpShli:
        case X64OpShri:
        case X64OpSari:
        case X64OpRoli:
            mn = shift[i->opcode];
            x64_encode_immediate(&o[0], i->immediate);
            break;
        case X64OpShl:
        case X64OpShr:
        case X64OpSar:
            mn = shift[i->opcode];
            x64_encode_register(&o[0], Rcx, 1);
            break;
        case X64OpImuli:
            mn = "imul";
            count = 3;
            x64_encode_register(&o[2], dst, sz);
            dst = i->registers[1];
            x64_encode_immediate(&o[0], i->immediate);
            break;
        case X64OpNeg:
        case X64OpNot: {
            if (i->opcode == X64OpNeg) {
                mn = "neg";
            } else {
                mn = "not";
            }
        }
            x64_encode_register(&o[0], dst, sz);
            count = 1;
            break;
        case X64OpCmp:
        case X64OpCmpi:
            op = as::X64oCmp;
            dst = i->registers[1];
            if (i->opcode == X64OpCmpi)
                x64_encode_immediate(&o[0], i->immediate);
            else
                x64_encode_register(&o[0], i->registers[2], sz);
            break;
        case X64OpTest:
            op = as::X64oTest;
            dst = i->registers[1];
            x64_encode_register(&o[0], dst, sz);
            break;
        case X64OpTestr:
        case X64OpTesti:
            op = as::X64oTest;
            dst = i->registers[1];
            if (i->opcode == X64OpTesti)
                x64_encode_immediate(&o[0], i->immediate);
            else
                x64_encode_register(&o[0], i->registers[2], sz);
            break;
        case X64OpCmov:
            x64_encode_register(&o[0], i->registers[2], sz);
            x64_encode_register(&o[1], dst, sz);
            if (as::x64_condition(context->assembler, as::X64oCmov,
                                  i->condition, sz, o))
                return -1;
            continue;
        case X64OpSetcc:
            x64_encode_register(&o[0], i->registers[0], 1);
            if (as::x64_condition(context->assembler, as::X64oSetcc,
                                  i->condition, 1, o))
                return -1;
            if (i->shift == X64SetccZeroed)
                continue;
            dst_size = 4;
            op = as::X64oMovzx;
            sz = 1;
            break;
        case X64OpLeal:
            op = as::X64oLea;
            sz = 8;
            o[0] = VCC_LITERAL(
                as::XOp, .kind = as::XkMem, .base = 16, .index = -1, .scale = 1,
                .v = as::symbol_value(context->assembler,
                                      x64_encode_label(context, fid, i->label),
                                      0),
                .hasv = 1);
            break;
        case X64OpCallr:
        case X64OpJmpr: {
            if (i->opcode == X64OpCallr) {
                mn = "callq";
            } else {
                mn = "jmpq";
            }
        }
            sz = 0;
            count = 1;
            x64_encode_register(&o[0], i->registers[1], 8);
            o[0].star = 1;
            break;
        case X64OpCallm:
        case X64OpJmpm:
            mn = i->opcode == X64OpCallm ? "callq" : "jmpq";
            sz = 0;
            count = 1;
            x64_encode_memory(&o[0], context, i);
            o[0].star = 1;
            break;
        case X64OpPush:
        case X64OpPop: {
            if (i->opcode == X64OpPush) {
                mn = "pushq";
            } else {
                mn = "popq";
            }
        }
            sz = 0;
            count = 1;
            {
                int selected_2 = 0;
                if (i->opcode == X64OpPush) {
                    selected_2 = static_cast<int>(i->registers[1]);
                } else {
                    selected_2 = static_cast<int>(i->registers[0]);
                }
                x64_encode_register(&o[0], selected_2, 8);
                break;
            }
        case X64OpCqo: {
            if (sz == 8) {
                mn = "cqto";
            } else {
                mn = "cltd";
            }
        }
            sz = 0;
            count = 0;
            break;
        case X64OpMfence:
        case X64OpUd2: {
            if (i->opcode == X64OpMfence) {
                mn = "mfence";
            } else {
                mn = "ud2";
            }
        }
            sz = 0;
            count = 0;
            break;
        case X64OpBsf:
        case X64OpBsr:
        case X64OpPopcnt:
        case X64OpTzcnt:
        case X64OpLzcnt:
        case X64OpBlsr:
        case X64OpBlsi:
        case X64OpBlsmsk:
            x64_encode_register(&o[0], i->registers[1], sz);
            mn = x64_bits_mnemonic(i->opcode);
            break;
        case X64OpAndn:
            mn = "andn";
            count = 3;
            x64_encode_register(&o[0], i->registers[2], sz);
            x64_encode_register(&o[2], dst, sz);
            dst = i->registers[1];
            break;
        case X64OpMulw:
        case X64OpSmulw:
        case X64OpDiv:
        case X64OpIdiv:
            x64_encode_register(&o[0], i->registers[1], sz);
            if (i->opcode == X64OpMulw) {
                mn = "mul";
            } else if (i->opcode == X64OpSmulw) {
                mn = "imul";
            } else if (i->opcode == X64OpDiv) {
                mn = "div";
            } else {
                mn = "idiv";
            }
            count = 1;
            break;
        case X64OpFadd:
        case X64OpFsub:
        case X64OpFmul:
        case X64OpFdiv: {
            static const auto op2 =
                std::to_array<const char *const>({"add", "sub", "mul", "div"});
            const char *selected_3 = nullptr;
            if (sz == 4) {
                selected_3 = "ss";
            } else {
                selected_3 = "sd";
            }
            snprintf(name, sizeof name, "%s%s", op2[i->opcode - X64OpFadd],
                     selected_3);
            mn = name;
            sz = 0;
            x64_encode_register(&o[0], i->registers[2], 8);
            break;
        }
        case X64OpFxor:
            mn = "xorps";
            sz = 0;
            x64_encode_register(&o[0], i->registers[2], 8);
            break;
        default:
            return -1;
        }
        if (count >= 2 && dst >= 0)
            x64_encode_register(&o[1], dst, dst_size);
        if (op >= 0) {
            int size_2 = 0;
            if (sz) {
                size_2 = sz;
            } else {
                size_2 = static_cast<int>(o[1].size);
            }
            if (as::x64_op(context->assembler, static_cast<as::X64Op>(op),
                           size_2, o))
                return -1;
        } else if (x64_encode_instruction(context, mn, sz, o, count))
            return -1;
    }
    return 0;
}
} // namespace codegen

} // extern "C++"
