/*
 * lowering.h: a function of C's tree made as VIR through codegen::gen::FunctionBuilder, as C++'s is by
 * sema/lower/ (doc/PLAN-c-lowering.md).  What it has no code for is an error that
 * says so.
 *
 * A scalar is a Value as the builder has it: narrower than its register, it is extended as its type says.  A
 * record, and a number that VIR has no scalar of, is the address of an object that has it.
 */
#pragma once

#include <optional>
#include <stdint.h>
#include <string_view>

/* (read before gen.h imports vir, which has it too) */
#include "common/span.h"
#include "common/vector.h"

#include "codegen/assembly-code.h"
#include "codegen/atomic-code.h"
#include "codegen/big-integers.h"
#include "codegen/vector-code.h"
#include "codegen/wide-values.h"
#include "tree.h"

namespace cc::lower
{

using codegen::gen::FunctionBuilder;
using codegen::gen::Label;
using codegen::gen::Passing;
using codegen::gen::Place;
using codegen::gen::Scalar;
using codegen::gen::Value;
using codegen::gen::WideKind;

/* the library's operator that a token is (expressions.cpp) */
std::optional<codegen::gen::Compare> comparison(int token);
codegen::gen::Binary operation(int token);
bool is_shift(int token);
/* C11 6.3.1.8: the type that `x op= y` is computed in */
Scalar common_scalar(Scalar x, Scalar y);

class Lowering
{
  public:
    Lowering(Unit *tree_unit, SymbolId function_symbol, vir::Target vir_target);
    /* false: there is a problem, and `built` is nothing */
    bool run(vir::Function *built, codegen::gen::NamedBlocks &named);
    /* the first one */
    const FunctionProblem &problem() const
    {
        return found;
    }

  private:
    /* ---- types ---- */
    const Ctype &type_of(AstQualifiedType t) const;
    std::optional<Scalar> scalar_of(AstQualifiedType t) const;
    Scalar scalar(AstQualifiedType t);
    bool is_record(AstQualifiedType t) const;
    /* Arm's SVE: an object of the largest size there is */
    bool is_scalable(AstQualifiedType t) const
    {
        return type_of(t).kind == AstTypeKind::SveBuiltin &&
               !vir::target_is_wasm(target);
    }
    /* WebAssembly's reference to a value of its host's */
    bool is_host_reference(AstQualifiedType t) const
    {
        return type_of(t).kind == AstTypeKind::SveBuiltin &&
               vir::target_is_wasm(target);
    }
    bool is_atomic(AstQualifiedType t) const
    {
        return type_of(t).flags & AstTypeFlagAtomic;
    }
    /* of an _Atomic type, the type of the value; of another, itself */
    AstQualifiedType value_type(AstQualifiedType t) const;
    bool is_pointer(AstQualifiedType t) const;
    bool is_volatile(AstQualifiedType t) const;
    bool is_signed(AstQualifiedType t) const;
    codegen::gen::AliasTag alias_tag(AstQualifiedType t) const;
    /* what an index or an increment of a pointer to it counts in */
    /* the bytes from one element to the next: a number, or of a variable length array's a value */
    struct Stride {
        int64_t bytes = 0;
        Value counted;
    };
    Stride stride(AstQualifiedType pointer);
    Value counted(const Stride &s);
    uint32_t object_alignment(SymbolId s) const;
    const Sym &symbol(SymbolId s) const;
    SymbolId canonical(SymbolId s) const;
    bool is_local(SymbolId s) const;
    bool is_stack_pointer(SymbolId s) const;

    /* ---- calls (calls.cpp) ---- */
    struct Passed {
        bool is_object = false;
        /* arm64 Windows, in a variadic function: a floating-point number in a general register */
        bool is_bits = false;
        Scalar scalar = Scalar::I32;
        Passing passing;
        /* of the register it is in */
        Scalar piece() const
        {
            if (!is_bits)
                return scalar;
            return scalar == Scalar::F32 ? Scalar::I32 : Scalar::I64;
        }
    };
    bool ends_in_flexible_array(AstQualifiedType t) const;
    bool sysv_in_memory(AstQualifiedType t) const;
    bool passed_as(AstQualifiedType t, bool result, Passed &out);
    /* ... by a function of Windows x64's convention, or not */
    bool passed_as(AstQualifiedType t, bool result, bool by_microsoft,
                   Passed &out);
    bool as_object(Passed &p, bool by_microsoft);
    /* ... as an argument of a variadic function, named or not */
    void pass_variadic(Passed &p) const;
    static void set_convention(codegen::gen::Signature &signature,
                               FunctionAbi convention);
    /* the vector of bool that is all a record has, if it is */
    AstQualifiedType only_bits(AstQualifiedType t) const;
    bool passed_alike(AstQualifiedType t, bool result, const Passed &p,
                      SymbolId callee);
    bool fields_of(AstQualifiedType t, uint64_t base,
                   common::vector<codegen::gen::Field> &out) const;
    /* how the function passes what is no scalar */
    codegen::gen::PassingRules rules() const;
    bool vector_passed_as(AstQualifiedType t, bool result, Passing &out) const;
    bool vector_fields(AstQualifiedType t, uint64_t base,
                       common::vector<codegen::gen::Field> &out) const;
    bool parameters(BodyTree body, const common::vector<Passed> &passed,
                    bool is_promoted);
    /* why the frame cannot go before this musttail call; null: it can */
    void refuse_musttail(uint32_t at, std::string_view why);
    std::string_view kept_frame(CallTree e, std::optional<SymbolId> named);
    std::string_view preserved_frame(CallTree e, std::optional<SymbolId> named);
    /* an assignment to the variable that `e` may be */
    void note_written(Tree e);
    /* into: where a result that is an object is made; none: in a new one */
    Value call(CallTree e, Value into = {});
    void argument(Tree e, const Passed &p, common::vector<Value> &out);
    Value variadic_argument(OperandTree e);
    Value list_address(Tree list);
    /* memcpy and the like of a small constant size, made here */
    bool memory_call(TreeList arguments, LibraryKind kind, Value &out);
    void return_statement(ValueTree statement);
    void return_zero();

    /* ---- expressions (expressions.cpp) ---- */
    Value value(Tree e);
    Value scalar_value(Tree e);
    /* of what is_object: the address of an object that has the value */
    Value object(Tree e);
    void discard(Tree e);
    Place lvalue(Tree e);
    Place variable(VariableTree e);
    Place member(MemberTree e);
    Place field(const Place &whole, bool is_union, const Tag &record,
                const Field &f);
    Place element(IndexTree e);
    Place pointed_to(Value address, AstQualifiedType t) const;
    Value load(const Place &p);
    Value cast(CastTree e);
    Value converted(Value v, AstQualifiedType from, AstQualifiedType to);
    Value unary(UnaryTree e);
    Value binary(BinaryTree e);
    Value arithmetic(int token, Scalar s, Value x, Value y);
    Value moved_pointer(Value pointer, Value count, AstQualifiedType of_count,
                        const Stride &by, bool back);
    Value assignment(AssignTree e, bool is_used);
    /* E1 op= E2's value: old op v, where `bits` is a bit-field's width */
    Value compound(AssignTree e, Scalar s, uint32_t bits, Value old, Value v);
    Value bit_cast(CastTree e);
    Value increment(OperandTree e, bool is_used);
    /* old and one, or less one */
    Value incremented(Value old, AstQualifiedType t, bool back);
    Value stored(const Place &p, Value v);
    Value conditional(ConditionalTree e);
    Value truth(Tree e);
    Value is_nonzero(Value v, Scalar s);
    bool keeps_truth(CastTree c) const;
    void branch(Tree condition, Label yes, Label no, Label follows,
                std::optional<bool> expected = {});
    Value statement_expression(OperandTree e);
    std::optional<I128> constant(Tree e) const;
    bool is_only_its_value(Tree e) const;
    std::optional<I128> evaluated(Tree e) const;
    std::optional<I128> literals_compared(CallTree e) const;
    std::optional<SymbolId> called(CallTree e) const;
    bool is_underscore_setjmp(SymbolId callee) const;
    LibraryKind memory_function(SymbolId callee) const;
    bool is_product(Tree e) const;
    Value sum_or_other(int token, Scalar s, Value x, bool x_is_product, Value y,
                       bool y_is_product);
    Value integer(I128 v, Scalar s);
    /* the object at `to` made, of type t, over what was there */
    void initialize(Tree from, AstQualifiedType t, const Place &to);
    /* an initializer's object: a whole one, a part of one that was filled with zeros, or one that is volatile, which is
       written once more by volatile stores when it is made */
    enum class InitializedAs : uint8_t { Whole, Part, Rewritten };
    void initialize_parts(Tree from, AstQualifiedType t, const Place &to,
                          InitializedAs how);

    /* ---- the types VIR has no scalar of (wide.cpp) ---- */
    /* a type of numbers: a scalar, or wide */
    struct Number {
        /* of a wide integer I64 or U64, which says if it has a sign */
        Scalar scalar = Scalar::I32;
        WideKind wide = WideKind::None;
        /* a _BitInt's, 0 of another type */
        uint32_t width = 0;
        bool is_wide() const
        {
            return wide != WideKind::None;
        }
        uint32_t bits() const;
        /* its operations leave bits above the width that are not the value's */
        bool has_padding() const;
    };
    WideKind wide_kind(AstQualifiedType t) const;
    /* a record, a vector, or wide */
    bool is_object(AstQualifiedType t) const
    {
        const AstTypeKind kind = type_of(t).kind;
        return kind > AstTypeKind::UnsignedLongLong &&
               kind != AstTypeKind::Float && kind != AstTypeKind::Double &&
               kind != AstTypeKind::Pointer &&
               (is_record(t) || is_vector(t) || is_scalable(t) ||
                wide_kind(t) != WideKind::None);
    }
    std::optional<Number> number_of(AstQualifiedType t) const;
    /* a _BitInt's of at most 64 bits; 0: another type */
    static uint32_t bit_precise_width(const Ctype &type)
    {
        if (type.kind >= AstTypeKind::Char &&
            type.kind <= AstTypeKind::UnsignedLongLong &&
            !(type.flags & AstTypeFlagAtomic))
            return static_cast<uint32_t>(type.n);
        return 0;
    }
    static Number common_number(Number x, Number y);
    static Number common_integer(Number x, Number y);
    static Number count_type(Number shifted);
    codegen::gen::WideValues wide();
    codegen::gen::BigIntegers big();
    static codegen::gen::Words words_of(Value at, Number n);
    Value wide_slot(Number n);
    Value extend_object(Value at, Number n);
    Value extended(Value v, Number n);
    Value is_nonzero(Value v, Number n);
    Value converted(Value v, Number from, Number to);
    Value integer_converted(Value v, Number from, Number to);
    bool wide_constant(Tree e, Number n, Value &out);
    Value wide_one(Number n);
    void wide_copy(const Place &to, const Place &from, Number n);
    Value wide_stored(const Place &p, Value made, Number n);
    Value wide_load(const Place &p, Number n);
    bool keeps_excess(Tree e, WideKind kind) const;
    Value half_operand(Tree e);
    Value half_arithmetic(BinaryTree e);
    Value wide_arithmetic(codegen::gen::Binary op, Number n, Value x, Value y);
    Value wide_binary(BinaryTree e, Number left, Number right);
    Value shifted(codegen::gen::Binary op, Number n, Value x, Value count);
    Value wide_compound(AssignTree e, Number left, Number right);
    /* old op v, as the left type: where `bits` is a bit-field's width */
    Value wide_compounded(AssignTree e, Number left, Number right,
                          uint32_t bits, Value old, Value v);
    Value wide_increment(OperandTree e, Number n);
    std::optional<Value> wide_value(Tree e, Number n);

    /* ---- vectors (vectors.cpp) ---- */
    bool is_vector(AstQualifiedType t) const
    {
        return type_of(t).kind == AstTypeKind::Vector;
    }
    /* a lane of a vector of bool */
    struct BitLane {
        Value vector;
        Value index;
    };
    codegen::gen::VectorRegisters registers_of(SymbolId of) const;
    codegen::gen::VectorCode vectors();
    uint32_t lanes_of(AstQualifiedType t) const;
    codegen::gen::Vector vector_at(AstQualifiedType t, Value at);
    void copy_object(const Place &to, const Place &from, AstQualifiedType t);
    Value aligned_object(const Place &p, AstQualifiedType t);
    Value object_before(Tree e, Tree before);
    Value lane_of(Tree e, AstQualifiedType element,
                  const codegen::gen::Vector &of);
    codegen::gen::Vector vector_operand(Tree e, AstQualifiedType t,
                                        Tree before);
    Value vector_operation(int token, AstQualifiedType t,
                           codegen::gen::Vector x, codegen::gen::Vector y);
    Value vector_floats(Tree e, AstQualifiedType t, Tree before);
    std::optional<Value> vector_choice(BinaryTree e);
    Value vector_binary(BinaryTree e);
    Value vector_unary(UnaryTree e);
    Value vector_cast(CastTree e);
    Value vector_shuffle(BuiltinTree e);
    Value vector_converted(BuiltinTree e);
    void vector_list(InitializerTree list, AstQualifiedType t, const Place &to,
                     bool is_filled);
    void bit_list(InitializerTree list, const codegen::gen::Vector &out);
    BitLane bit_lane(IndexTree e);
    Value load_bit(const BitLane &lane);
    void store_bit(const BitLane &lane, Value v);
    Value vector_compound(AssignTree e);

    /* ---- atomic objects (atomics.cpp) ---- */
    codegen::gen::AtomicCode atomics();
    codegen::gen::AtomicValue atomic_type(AstQualifiedType t) const;
    codegen::gen::AtomicAccess atomic_object(const Place &p,
                                             AstQualifiedType t) const;
    codegen::gen::AtomicOrder atomic_order(Tree order);
    uint32_t known_alignment(Tree pointer) const;
    uint32_t known_object_alignment(Tree object) const;
    /* an object of an _Atomic type read, written, and computed with */
    Value atomic_read(const Place &p, AstQualifiedType t);
    Value atomic_assignment(AssignTree e);
    Value atomic_increment(OperandTree e);
    std::optional<Value> atomic_builtin(BuiltinTree e);

    /* ---- builtins (builtins.cpp, processor-builtins.cpp) ---- */
    class CalledBuiltin;
    std::optional<Value> processor_builtin(BuiltinTree e);
    std::optional<Value> table_builtin(BuiltinTree e);
    std::optional<Value> wasm_builtin(BuiltinTree e);
    struct NumberValue {
        Number type;
        Value value;
    };
    Value builtin(BuiltinTree e);
    Value bits_builtin(BuiltinTree e);
    Value rotation(BuiltinTree e);
    Value carry(BuiltinTree e);
    Value overflow(BuiltinTree e);
    Value overflow_of_words(codegen::gen::Binary op, const NumberValue &x,
                            const NumberValue &y, Number to, Value at);
    Value overflow_of_any(codegen::gen::Binary op, const NumberValue &x,
                          const NumberValue &y, Number to, Value at);
    Value classification(BuiltinTree e);
    Value quiet_comparison(BuiltinTree e);
    Value square_root(BuiltinTree e);
    void prefetch(BuiltinTree e);
    void clear_cache(BuiltinTree e);
    bool arm_instruction(BuiltinTree e);
    std::optional<Value> builtin_constant(BuiltinTree e);

    /* ---- inline assembly (assembly.cpp) ---- */
    Place assembly_place(Tree e);
    void assembly_statement(AssemblyTree s);
    codegen::gen::AssemblyOperand assembly_operand(AssemblyTree s, uint32_t i);
    Tree designated_operand(AssemblyTree s, uint32_t i) const;

    /* ---- statements (statements.cpp) ---- */
    void statement(Tree s);
    void declaration(DeclarationTree d);
    void if_statement(IfTree s);
    void while_statement(ConditionBodyTree s);
    void do_statement(ConditionBodyTree s);
    void for_statement(ForTree s);
    void switch_statement(ConditionBodyTree s);
    /* what a switch is on, if it is wide: each case is a comparison */
    struct Selector {
        Number type;
        Value value;
    };
    void collect_cases(Tree s, const Selector &selector);
    void wide_case(CaseTree c, Label at, const Selector &selector);
    void place_case(Tree s);
    bool ends(Tree condition) const;
    void loop_back(Label to, Tree condition);
    void loop_body(Tree body, Label leave, Label next);
    bool is_entered(Tree s) const;
    Label label(LabelId l);

    /* ---- scopes (scopes.cpp) ---- */
    struct Length {
        uint32_t size = 0; /* the expression */
        Value slot;
    };
    /* of a cleanup variable, or of an array: the slot of the stack's address before it */
    struct Scope {
        SymbolId variable{};
        Value stack;
        uint32_t parent = 0;
        Label pad, run;
    };
    struct Jump {
        Label at;
        LabelId to{};
        uint32_t from = 0;
        uint32_t location = 0;
    };
    bool is_variable_array(AstQualifiedType t) const;
    void capture_lengths(AstQualifiedType t);
    Value length(Tree size);
    Value extent(AstQualifiedType t);
    Value size_of(SizeofTree e);
    void variable_array(SymbolId s, bool is_zero);
    void keep_allocation();
    void open_scope(Scope s);
    void clean_up(const Scope &s, Label pad);
    void leave_scopes(uint32_t from, uint32_t to, bool returns);
    void close_scopes(uint32_t outer);
    Label jump_target(LabelId l);
    void jump(Label to, uint32_t scope);
    Label landing_pad(uint32_t scope);
    void finish_scopes();

    Value slot(uint64_t size, uint32_t align, uint32_t holds = 0);
    /* -fstack-protector: what an object of type t is guarded for */
    uint32_t slot_holds(AstQualifiedType t) const
    {
        return unit->o->sprot ? arrays_held(t, false) : 0;
    }
    uint32_t arrays_held(AstQualifiedType t, bool is_member) const;
    void place_local(SymbolId s, Value at);
    Value local(SymbolId s);
    Value record_slot(AstQualifiedType t);
    /* what is not made yet; the function is given up */
    /* vcc has no code for it */
    void decline(std::string_view what);
    /* the program asks for what cannot be done */
    VFORMAT(3, 4)
    void refuse(uint32_t at, const char *format, ...);
    bool is_declined() const
    {
        return found.text[0];
    }

    struct Case {
        uint32_t tree = 0;
        Label at;
    };

    Unit *unit;
    SymbolId function;
    vir::Target target;
    bool is_windows;
    bool is_main() const;
    codegen::gen::VectorRegisters registers;
    AstQualifiedType result_type = 0;
    Passed returned;
    /* in a preserve_most or preserve_all function: the variables assigned to, and the parameters that a musttail call
       passes on */
    common::Owned<common::vector<SymbolId>> written, passed_on;
    bool preserves_registers = false;
    /* what passed_as classifies for */
    bool microsoft;
    Value result_object;
    /* a * b + c may be one operation (-ffp-contract, #pragma STDC FP_CONTRACT), which the target has */
    bool contracts = false;
    FunctionProblem found;
    /* of the variables declared, whether they share storage or not */
    uint64_t locals_bytes = 0;
    std::optional<FunctionBuilder> b;
    /* -g above -O0: the variables of the open blocks, whose values end with those */
    common::Owned<common::vector<SymbolId>> in_scope;
    /* slots, by symbol less the first one of the function */
    common::Owned<common::vector<Value>> slots;
    uint32_t first_symbol = 0;
    /* the first label's number; of the cases, the first not placed yet */
    uint32_t first_label = 0, first_case = 0;
    struct UserLabel {
        Label at;
        uint32_t scope = 0;
    };
    common::Owned<common::vector<UserLabel>> labels;
    common::Owned<common::vector<Length>> lengths;
    /* numbered from 1; the innermost open one, and those that a break and a continue go to */
    common::Owned<common::vector<Scope>> scopes;
    uint32_t innermost = 0, leave_scope = 0, next_scope = 0;
    common::Owned<common::vector<Jump>> jumps;
    /* the statement's */
    uint32_t location = 0;
    common::Owned<common::vector<Case>> cases;
    common::Owned<common::vector<codegen::gen::SwitchArm>> arms;
    Label fallback;
    Label leave, next;
    /* the proposed places of the slots of the open blocks */
    uint64_t block_bytes = 0;
};

} // namespace cc::lower
