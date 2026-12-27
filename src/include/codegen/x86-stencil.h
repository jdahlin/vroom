/*
 * What a front end that builds VIR asks of x86-64's stencil builtins
 * (arch/x64/codegen/simd.cpp, include/codegen/gen.h's stencil()).
 */
#ifndef VCC_CODEGEN_X86_STENCIL_H
#define VCC_CODEGEN_X86_STENCIL_H

#include <array>
#include <cstddef>
#include <cstdint>

namespace cc
{
struct Unit;
} // namespace cc

namespace codegen
{

/* whether C AST node n is an x86 builtin that is a stencil or one
   instruction: in_block, the operands its asm reads from the block (the
   others are its constants) */
bool x64_stencil_operands(cc::Unit *c, uint32_t n, uint32_t *in_block);

/* a builtin as one x86 operator (vir::Op::X86) on vectors */
struct X86Operator {
    enum class Kind : uint8_t {
        None,
        Whole,  /* the operands as wide as the result, in one instruction */
        Halved, /* each 128-bit part alone, or the whole in a wide register */
        Count,  /* ... the second operand a shift count */
        Scalar, /* one 16-byte vector to a general register */
        Dot,    /* vir::Op::X86Dot, its flag in code, of three operands */
        Mixed,  /* operands of their own widths, the result a vector of another
                   or the bits of a mask in an integer */
        Gather, /* argument 2 the indices, 1 the address they count from; 0 the source of the
                   lanes that the mask, 3, leaves out (masked) */
        Load,      /* argument 0 the address, of any alignment */
        MaskLoad,  /* argument 0 the address, 1 the lanes that the mask, 2,
                      leaves out; code: X86MaskLoad's flags */
        MaskStore, /* argument 0 the address, 1 the vector, 2 the mask */
        Zero,      /* no operand: a vector of any value, zero here */
    };
    uint32_t code = 0;
    Kind kind = Kind::None;
    uint8_t operands = 0;
    /* Whole, Mixed and Dot: the builtin's argument that is each operand */
    std::array<uint8_t, 3> order = {0, 1, 2};
    /* Dot: argument 0 is a mask's bits in an integer */
    bool mask_first = false;
    /* ... argument 2 is */
    bool mask_last = false;
    /* Mixed, a compare to a mask: only the lanes that this argument, a mask,
       names; 0: all */
    uint8_t among = 0;
    /* Gather: the mask is a vector, whatever its value */
    bool masked = false;

    /* the result does not depend on the builtin's argument i: a source whose
       lanes a mask of all ones replaces, that mask (a gather's is argument 3),
       a rounding mode.  What evaluating it does is still done, by every
       lowering */
    bool drops(std::size_t i) const
    {
        if (kind == Kind::Gather)
            return !masked && (i == 0 || i == 3);
        if (among && i == among)
            return false;
        return i >= operands;
    }
};

/* the operator of builtin call n (a C AST node) in function symbol fn; kind
   None: it is not one, or the function lacks the feature */
X86Operator x64_operator_of(cc::Unit *c, uint32_t n, uint32_t fn);

/* the code of the operator named mnemonic; with count >= 0, of the shift by
   that constant */
bool x64_operator_named(const char *mnemonic, int count, uint32_t *code);

/* ... of the operator with an immediate byte (cmpps's predicate), of the one
   that reads its first operand alone, and of one that is both */
bool x64_operator_with_immediate(const char *mnemonic, uint32_t immediate,
                                 uint32_t *code);
bool x64_unary_operator_named(const char *mnemonic, uint32_t *code);
/* a shift of each lane by a constant count (psrlw, pslldq, ...) */
bool x64_operator_by_count(const char *mnemonic, uint32_t count,
                           uint32_t *code);
bool x64_unary_operator_with_immediate(const char *mnemonic, uint32_t immediate,
                                       uint32_t *code);

/* ... of any instruction of the back end's tables, with an immediate byte if it
   is not negative; no shift by a count */
bool x64_instruction_named(const char *mnemonic, bool is_unary, int immediate,
                           uint32_t *code);

/* a 16-byte shuffle as instructions */
struct X86Shuffle {
    int first = 0, second = -1; /* the operands, 0 or 1; second < 0: one */
    int steps = 0;
    std::array<std::array<uint32_t, 2>, 2> before = {}; /* [operand][step] */
    uint32_t code = 0;
};

/* the instructions that pick byte bytes[i] of the two operands (-1: any)
   into byte i; false: no plan */
bool x64_shuffle_of(const int *bytes, X86Shuffle *out);

} // namespace codegen

#endif
