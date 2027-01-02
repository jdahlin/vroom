/*
 * assembly-code.h: [ext:gnu_asm_statements] (GCC manual 6.47) inline assembly for every front end
 * (gen/assembly-code.cpp): where each operand of a statement is, which its constraint says, and the instruction with
 * the values that go in and come out.  The registers are fixed here, but for arm64's vector registers that any other
 * would do for (SPEC-vir.md 8.6).
 *
 * A front end describes the statement (plan), makes what each operand needs, in their order (needs, give), and has the
 * instruction made (finish); behind an asm goto it takes each way out (enter).
 */
#ifndef VCC_CODEGEN_ASSEMBLY_CODE_H
#define VCC_CODEGEN_ASSEMBLY_CODE_H

#include <array>
#include <cstdint>
#include <optional>
#include <string_view>

/* (read before gen.h imports vir, which has it too) */
#include "common/span.h"
#include "common/vector.h"

#include "codegen/wide-values.h"

namespace codegen::gen
{

struct AssemblyOperand {
    /* as written, a character 0 behind it */
    const char *constraint = "";
    std::string_view name;
    bool is_output = false;
    /* Object: of bytes, a class or a struct's.  (a vector of bits is one) */
    enum class Type : uint8_t {
        Scalar,
        Vector,
        Wide,
        Object,
        ScalableVector,
        ScalablePredicate
    };
    Type type = Type::Scalar;
    /* of a scalar; a vector's lane */
    Scalar scalar = Scalar::I32;
    WideKind wide = WideKind::None;
    uint64_t size = 4;
    uint32_t align = 4;
    /* it designates an object that has an address (a bit-field has none) */
    bool has_address = false;
    bool names_function = false;
    /* [ext:gnu_asm_labels]: the register that the local variable it names is in, as the target spells it */
    const char *register_name = nullptr;
    /* of an integer, which may be wide */
    std::optional<int64_t> constant;
};

struct AssemblyStatement {
    /* the code generator's number for it */
    uint32_t number = 0;
    const char *text = "";
    common::VspanRange<const AssemblyOperand> operands;
    common::VspanRange<const char *const> clobbers;
    uint32_t label_count = 0;
};

/* whether nothing but a constant will do for an input of this constraint */
bool assembly_needs_constant(vir::Target target, const char *constraint);

class AssemblyCode
{
  public:
    /* what a front end makes of an operand.  Place: that of an output's scalar, which may be a bit-field; Object: the
       address of the operand's object, or of one that has its value */
    enum class Needs : uint8_t { Nothing, Value, Place, Object };

    AssemblyCode(FunctionBuilder &builder, cc::Unit *its_unit,
                 vir::Target its_target, bool has_vector_registers);

    /* each: what there is no code for, null when there is */
    const char *plan(const AssemblyStatement &written);
    Needs needs(uint32_t operand) const;
    void give(uint32_t operand, Value value);
    void give(uint32_t operand, const Place &place);
    const char *finish();
    /* behind an asm goto: 0 past it, else to its label less one */
    void enter(uint32_t way_out);

  private:
    enum class Kind : uint8_t {
        Register,
        Immediate,
        Memory,
        Zero,
        VectorRegister,
        OutputSlot,
        Scalable,
        X87,
        Pair
    };
    static constexpr uint32_t no_register = 0xff;
    /* what the letters of a constraint allow, in one of its alternatives */
    struct Classes {
        bool in_register = false, in_memory = false, in_vector = false;
        bool immediate = false, early = false;
        /* "A" of x86-64; arm64's "x" and "y", v0-v7; x86-64's "y" */
        bool pair = false, low = false, mmx = false;
        /* arm64's "Z": a zero */
        bool zero = false;
        /* x86-64's "t", "u" and "f" */
        bool top = false, below_top = false, any_x87 = false;
        bool predicate = false;
        /* arm64's "Uci" and "Ucj": the first of four registers */
        uint32_t first = 0;
        std::optional<uint32_t> fixed, fixed_vector, tied;
        /* those of immediates */
        std::array<char, 24> letters{};
        void letter(char c);
    };
    struct Operand {
        AssemblyOperand of;
        Classes classes;
        Kind kind = Kind::Register;
        bool in_out = false;
        uint32_t reg = no_register;
        /* more descriptor bits */
        uint32_t bits = 0;
        /* an immediate's number, as the text has it */
        std::optional<int64_t> printed;
        /* the scalar whose bits the register has, and the register's type; whole: no scalar, all of an object */
        Scalar scalar = Scalar::I64;
        vir::Type type = vir::Type::Void;
        bool is_whole = false;
        /* an output's register, where a wider input matches it */
        std::optional<Scalar> in_register;
        Value value;
        Place place{};
        /* an output that goes through a slot, whose address asm goto has in a register */
        Value slot;
        uint32_t slot_register = no_register;
        bool is_result() const
        {
            return of.is_output &&
                   (kind == Kind::Register || kind == Kind::VectorRegister);
        }
    };
    /* a file's registers: clobbered, taken, and those fixed for an output and for an input (an input may be in the
       register of an output that is written at the end) */
    struct RegisterFile {
        uint32_t clobbered = 0, used = 0, written = 0, read = 0;
    };

    bool is_arm64() const;
    const char *classes_of(const AssemblyOperand &o, uint32_t alternative,
                           Classes &out) const;
    void any_class(const AssemblyOperand &o, Classes &out) const;
    std::optional<uint32_t> output_named(std::string_view name) const;
    bool fits_register(const AssemblyOperand &o) const;
    bool fits_immediate(const AssemblyOperand &o, const Classes &c,
                        int64_t &printed) const;
    bool takes(const AssemblyOperand &o, const Classes &c) const;
    const char *choose_alternative();
    const char *bind_variable(Operand &o) const;
    const char *constrain(Operand &o);
    const char *constrain_tied(Operand &o);
    void constrain_input(Operand &o);
    bool constrain_vector(Operand &o) const;
    const char *constrain_x87(Operand &o, uint32_t at);
    const char *fix_registers(Operand &o);
    const char *fix(uint32_t registers, const Operand &o, RegisterFile &file);
    void relieve_pressure();
    void immediate_value(Operand &o, Value v);
    Value in_memory(const Operand &o, Value v, uint32_t size);
    Value to_register(const Operand &o, Value v, vir::Type type);
    Value from_register(const Operand &o, Value v);
    Value load_whole(const Operand &o, vir::Type type);
    void store_whole(const Operand &o, Value v);
    const char *match(Operand &o);
    bool is_printed(uint32_t operand) const;
    void leave_registers();
    uint32_t take(uint32_t first = 0);
    uint32_t take_vector(bool low);
    uint32_t take_pair();
    const char *assign_registers();
    const char *assign_vector(Operand &o);
    const char *output_slots();
    void add_word(uint32_t operand, uint32_t reg, Kind kind, uint32_t bits);
    const char *describe();
    bool barrier();
    Value slot_value(const Operand &o);
    void write(const Operand &o, Value v);
    void write_results(Value made);

    FunctionBuilder &b;
    cc::Unit *unit;
    vir::Target target;
    bool x64;
    bool has_vectors;
    AssemblyStatement statement;
    common::Owned<common::vector<Operand>> operands;
    common::Owned<common::vector<Label>> ways_out;
    common::Owned<common::vector<uint32_t>> words;
    RegisterFile general, vector;
    vir::Type result_type = vir::Type::Void;
};

} // namespace codegen::gen

#endif
