/*
 * inline-assembly.h: [ext:gnu_asm_statements] an asm statement to VIR (SPEC-vir.md
 * 8.6): its operands' places by their constraints, their registers and the
 * instruction's operand descriptors.
 */
#pragma once

#include "lowering.h"

namespace cplusplus::sema2
{

class AssemblyLowering
{
  public:
    AssemblyLowering(Lowering &lowering, codegen::gen::FunctionBuilder &b,
                     Statement written);
    void statement();

  private:
    /* a descriptor's operand kinds (SPEC-vir.md 8.6) */
    enum class Kind : uint8_t {
        Register = 0,
        Immediate = 1,
        Memory = 2,
        Zero = 3,
        VectorRegister = 4,
        OutputSlot = 5,
    };
    static constexpr uint32_t no_register = 0xff;
    static constexpr uint32_t in_out_bit = 1U << 24;
    struct Operand {
        Expression expression;
        Kind kind = Kind::Register;
        bool output = false, in_out = false;
        /* "&": written before the inputs are read */
        bool early = false;
        /* arm64's "x" and "y": v0-v7 */
        bool low = false;
        uint32_t reg = no_register;
        /* more descriptor bits (gen.h's asm_stand_in_bits) */
        uint32_t bits = 0;
        /* a matching constraint's output */
        Optional<uint32_t> tied = none_value;
        /* an output's register, where a wider input matches it */
        Optional<codegen::gen::Scalar> in_register = none_value;
        codegen::gen::Value value;
        /* an immediate, as the text has it */
        int64_t printed = 0;
        codegen::gen::Place place{};
        /* [class.bit]: an output that is one, place its unit */
        Optional<DataMember> field = none_value;
        codegen::gen::Scalar scalar = codegen::gen::Scalar::I64;
        vir::Type type = vir::Type::Void;
        /* asm goto: the slot the register goes through, and its register */
        codegen::gen::Value slot;
        /* a vector of 16 bytes, of `type` */
        bool whole = false;
        uint32_t slot_reg = no_register;
        bool is_result() const
        {
            return output &&
                   (kind == Kind::Register || kind == Kind::VectorRegister);
        }
    };
    /* the classes a constraint's letters name */
    struct Classes {
        bool in_register = false, in_memory = false, in_vector = false;
        bool immediate = false;
        bool alternatives = false;
        /* a letter of one register */
        Optional<uint32_t> fixed;
    };

    bool refuse(const char *what);
    uint32_t record();
    bool clobber(const AssemblyPart &part);
    bool in_one_register(const Operand &operand);
    bool constraint_classes(const char *constraint, Operand &made,
                            Classes &classes);
    bool constrain(const AssemblyPart &part);
    bool matching_kind(Operand &made);
    bool input_kind(const char *constraint, const Classes &classes,
                    Operand &made);
    bool fix_register(uint32_t reg, Operand &made);
    bool variable_register(const Operand &made, Classes &classes);
    uint32_t take();
    uint32_t take_vector(bool low);
    bool evaluate(Operand &made);
    bool immediate_operand(Operand &made);
    bool register_operand(Operand &made);
    bool bytes_operand(Operand &made);
    bool vector_operand(Operand &made);
    codegen::gen::Value read_place(const Operand &o);
    codegen::gen::Value slot_value(const Operand &o);
    bool is_printed(uint32_t operand) const;
    bool matching_value(Operand &made);
    bool output_slots();
    void add_word(uint32_t operand, uint32_t reg, Kind kind, uint32_t bits);
    bool describe();
    void write(const Operand &o, codegen::gen::Value value);
    void write_results(codegen::gen::Value made);
    void jump(uint32_t statement);
    void write_slots();

    Lowering &lowering;
    codegen::gen::FunctionBuilder &b;
    vir::Target target;
    bool x64;
    Location at;
    Assembly assembly;
    uint32_t label_count = 0;
    OwnedArray<Operand> operands;
    OwnedArray<uint32_t> words;
    /* the instruction's */
    vir::Type result_type = vir::Type::Void;
    uint32_t clobbered = 0, clobbered_vector = 0;
    /* the registers taken, and those taken by an output and by an input: an
       input may be in the register of an output written at the end */
    uint32_t used = 0, used_vector = 0, written = 0, read = 0;
    bool with_alternatives = false;
};

} // namespace cplusplus::sema2
