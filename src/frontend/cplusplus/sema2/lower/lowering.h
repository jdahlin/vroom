/*
 * lowering.h: sema2's model to the code generator (doc/PLAN-sema2.md,
 * "Lowering"): each entity a symbol of the back end, each function body
 * VIR built through codegen/gen.h.  Failed folds are cached on the model.
 */
#pragma once

#include "../context/context.h"
#include "../context/evaluation/evaluator.h"
#include "back-end.h"

namespace cplusplus::sema2
{

class BuiltinCode;
/* [class.default.ctor]/3: an object of `type` is default-initialized by
   nothing: a scalar, or (an array of) a class whose default constructor
   is trivial */
inline bool trivially_default_constructible(Type type)
{
    while (auto array = type.as_array())
        type = array->element();
    auto c = type.as_class();
    return !c || c->has_trivial_default_constructor();
}

class Lowering
{
  public:
    /* how a value of `type` is held: none for one not lowered yet */
    Optional<codegen::gen::Scalar> scalar_of(Type type) const;
    Lowering(Context &context, BackEnd &back_end)
        : context(context), back_end(back_end),
          folding(context, EvaluationPurpose::Folding),
          initialization(context, EvaluationPurpose::StaticObject)
    {
    }
    uint64_t constant_visits() const
    {
        return folding.visits();
    }
    /* every entity of the translation unit's namespaces, in declaration
       order */
    void translation_unit();

  private:
    /* [ext:gnu_asm_statements] (inline-assembly.cpp) */
    friend class AssemblyLowering;
    /* [abi:calls]: how an argument or a result of a type is passed: a
       scalar, or an object of class type as the target classifies it */
    struct Passed {
        bool aggregate = false;
        codegen::gen::Scalar scalar = codegen::gen::Scalar::I32;
        codegen::gen::Passing passing;
    };
    bool passed_as(Type type, bool result, Passed &out) const;
    /* [abi:calls]: how a function is called, the same for its definition
       and each call of it: its result, the object pointer of a member
       function ([class.this]/1), each parameter, and the signature VIR
       is given in that order */
    struct AbiSignature {
        bool has_result = false;
        /* the result is passed as the target classifies it */
        bool result_passed = false;
        Passed result;
        /* every parameter is (none of a variadic function yet), and
           `signature` has them */
        bool parameters_passed = false;
        OwnedArray<Passed> parameters;
        codegen::gen::Signature signature;
    };
    void abi_signature(Type returns, const OwnedArray<Type> &parameters,
                       bool variadic, bool member, AbiSignature &out,
                       uint32_t named = UINT32_MAX) const;
    bool fields_of(Type type, uint64_t base,
                   OwnedArray<codegen::gen::Field> &out) const;
    /* a frame object for an object of `type` (one with a layout) */
    codegen::gen::Value temporary(Type type, codegen::gen::FunctionBuilder &b);
    /* [dcl.init]/17.6: the object of class type at `at` initialized by
       `initializer`, a prvalue of its class */
    void initialize_object(Expression initializer, codegen::gen::Value at,
                           codegen::gen::FunctionBuilder &b);
    void scope(Scope region, bool functions);
    void function(Function f, Optional<Symbol> as = none_value);
    /* [class.base.init]/13: the bases, then the members, of the object of
       class `c` at `at`, initialized by `constructor`'s mem-initializers
       or as default-initialization does */
    void initialize_subobjects(Class c, codegen::gen::Value at,
                               Optional<Function> constructor,
                               codegen::gen::FunctionBuilder &b);
    void call_default_constructor(Class c, codegen::gen::Value at,
                                  codegen::gen::FunctionBuilder &b);
    bool constant_object(Variable v);
    Optional<uint64_t> numbered_address(Expression e);
    void variable(Variable v);
    void statement(Statement s, codegen::gen::FunctionBuilder &b);
    void substatement(Statement s, codegen::gen::FunctionBuilder &b);
    codegen::gen::Value expression(Expression e,
                                   codegen::gen::FunctionBuilder &b);
    void parameter_slots(Function f, const OwnedArray<Passed> &passed,
                         codegen::gen::FunctionBuilder &b);
    /* [class.default.ctor]/4: the implicit default constructor of a class
       with default member initializers, run on the object at `at` */
    void default_initialize(Class c, codegen::gen::Value at,
                            codegen::gen::FunctionBuilder &b);
    void local_variable(Variable v, codegen::gen::FunctionBuilder &b);
    void local_array(Variable v, ArrayType array,
                     codegen::gen::FunctionBuilder &b);
    codegen::gen::Value local_slot(Variable v, codegen::gen::Scalar scalar,
                                   codegen::gen::FunctionBuilder &b);
    codegen::gen::Value address(Expression e, codegen::gen::FunctionBuilder &b);
    Symbol string_symbol(Expression literal);
    /* constant initialization (constants.cpp) */
    /* by a kept constant's number: the static objects of temporaries, and
       the read-only copies of the constants functions copy */
    OwnedArray<Optional<Symbol>> kept_objects, copied_objects;
    /* the variable whose object is being made, which names the
       temporaries it extends, and how many it has named */
    Optional<Variable> naming;
    uint32_t naming_count = 0;
    bool static_object(Variable v, const OwnedBuffer &name,
                       ObjectLinkage linkage);
    bool has_mutable_member(Type type) const;
    void contents(Symbol symbol, ConstantView kept, Location at);
    Optional<Symbol> designated_symbol(ConstantAddress address, Location at);
    Optional<Symbol> temporary_symbol(uint32_t block, Location at);
    void constant_local(Variable v, codegen::gen::FunctionBuilder &b);
    codegen::gen::Value address_value(uint64_t bits, Location at,
                                      codegen::gen::FunctionBuilder &b);
    void copy_constant(uint32_t block, codegen::gen::Value to, Location at,
                       codegen::gen::FunctionBuilder &b);
    codegen::gen::Value variable_address(Variable v, Location at,
                                         codegen::gen::FunctionBuilder &b);
    codegen::gen::Value initial_value(Type type, Expression initializer,
                                      codegen::gen::FunctionBuilder &b);
    Optional<int64_t> constant(Expression e);
    codegen::gen::Value binary(Expression e, codegen::gen::FunctionBuilder &b);
    codegen::gen::Value three_way(Expression e,
                                  codegen::gen::FunctionBuilder &b);
    codegen::gen::Value pointer_binary(Expression e,
                                       codegen::gen::FunctionBuilder &b);
    codegen::gen::Value unary(Expression e, codegen::gen::FunctionBuilder &b);
    /* [expr.log.and], [expr.log.or]: the right operand evaluated only
       when the left does not decide */
    codegen::gen::Value logical(Expression e, codegen::gen::FunctionBuilder &b);
    /* [expr.cond]/1: the chosen operand's value, or of a glvalue its
       address; discarded: evaluated for its effects alone */
    /* [conv.lval]/3.4: the object `glvalue` designates, read */
    codegen::gen::Value read(Expression glvalue, codegen::gen::Scalar scalar,
                             codegen::gen::FunctionBuilder &b);
    /* what is computed of a conditional's chosen operand */
    enum class Chosen : uint8_t { Value, Address, Read };
    codegen::gen::Value conditional(Expression e, Chosen what,
                                    codegen::gen::FunctionBuilder &b);
    void discarded_conditional(Expression e, codegen::gen::FunctionBuilder &b);
    /* (an operand evaluated on one path only: a temporary it makes would
       be destroyed on every path) */
    void evaluated_on_one_path(uint32_t mark, Location at);
    codegen::gen::Value assign(Expression e, codegen::gen::FunctionBuilder &b);
    /* [class.bit]: the value of `field`, whose unit is at `unit`, and its
       assignment */
    codegen::gen::Value bit_field_value(DataMember field,
                                        codegen::gen::Value unit,
                                        bool is_volatile,
                                        codegen::gen::FunctionBuilder &b);
    codegen::gen::Value class_pointer(Expression e,
                                      codegen::gen::FunctionBuilder &b);
    static int64_t class_offset(Class from, Class to,
                                ConversionKind conversion);
    codegen::gen::Value pointer_integer(Expression e,
                                        codegen::gen::FunctionBuilder &b);
    void store_bit_field(DataMember field, codegen::gen::Value unit,
                         codegen::gen::Value value, bool is_volatile,
                         codegen::gen::FunctionBuilder &b);
    codegen::gen::Value arithmetic_conversion(Expression e,
                                              codegen::gen::FunctionBuilder &b);
    /* [ext:clang_bit_cast]: a scalar result, and a class's at `at` */
    codegen::gen::Value bit_cast(Expression e,
                                 codegen::gen::FunctionBuilder &b);
    void bit_cast_object(Expression e, codegen::gen::Value at,
                         codegen::gen::FunctionBuilder &b);
    void discarded(Expression e, codegen::gen::FunctionBuilder &b);
    /* (a result of class type into `into`, or a temporary: its address) */
    codegen::gen::Value builtin_call(Expression e,
                                     codegen::gen::FunctionBuilder &b,
                                     Optional<codegen::gen::Value> into);
    codegen::gen::Value variadic_argument(Expression e,
                                          codegen::gen::FunctionBuilder &b,
                                          Optional<codegen::gen::Value> into);
    codegen::gen::Value
    atomic_call(Expression e,
                const ScratchFrame<codegen::gen::Value> &arguments,
                BuiltinCode &code, codegen::gen::FunctionBuilder &b);
    codegen::gen::Value nan(Expression e, codegen::gen::Value text,
                            codegen::gen::FunctionBuilder &b);
    bool clear_padding(Type type, codegen::gen::Value at,
                       codegen::gen::FunctionBuilder &b);
    codegen::gen::Value call(Expression e, codegen::gen::FunctionBuilder &b,
                             Optional<codegen::gen::Value> into = none_value);
    Symbol function_symbol(Function f);
    /* [temp.explicit]/2: an explicit instantiation definition's
       specialization, emitted */
    void explicit_instantiation(Function f);
    Optional<Symbol> variable_symbol(Variable v);
    void static_local(Variable v);
    void refuse(Location at, const char *subclause, const char *what);

    Context &context;
    BackEnd &back_end;
    Evaluator folding;
    Evaluator initialization;
    /* by declaration index: a function's or global variable's symbol, a
       local variable's slot in the function being lowered */
    Table<DeclarationIndex, Optional<Symbol>> symbols;
    Table<DeclarationIndex, Optional<codegen::gen::Value>> locals;
    /* [expr.ass]/1, /6: the RHS and its already emitted value always
       travel together. Only a compound assignment reads the old LHS. */
    struct AssignmentState {
        Expression operand;
        codegen::gen::Value right;
        Optional<codegen::gen::Value> old_left;
    };
    Optional<AssignmentState> assignment;
    /* the value the last compound assignment lowered read (E++'s) */
    Optional<codegen::gen::Value> last_old_left;
    /* the function being lowered may use popcnt */
    bool popcount_instruction = false;
    /* the function being lowered, and the names of its static locals so
       far ([abi:mangling-scope]'s discriminators) */
    Optional<Function> lowered;
    /* [class.this]/1: of a member function, its object pointer */
    Optional<codegen::gen::Value> this_value;
    /* [dcl.inline]/6: inline functions used and not lowered yet (each is
       emitted where it is used, after the unit's own functions) */
    OwnedArray<Function> inline_used;
    /* [class.default.ctor]/4: the classes whose implicitly-defined default
       constructor a function calls, each defined once, inline */
    struct ImplicitMember {
        Class of;
        bool destructor = false;
        Symbol symbol;
    };
    OwnedArray<ImplicitMember> implicit_members;
    Symbol implicit_member(Class c, bool destructor);
    void implicit_member_body(const ImplicitMember &member);
    /* [stmt.jump]/2, [stmt.dcl]/2: the objects of automatic storage
       duration with a destructor to call, in the order made; a block
       destroys back to its mark as it ends, a return all of them.
       [ext:clang_vla]: a variable length array's is `at` the stack as it
       was before it, `of` none */
    struct LiveObject {
        Optional<Class> of;
        codegen::gen::Value at;
    };
    OwnedArray<LiveObject> live;
    /* [stmt.break], [stmt.cont]: the enclosing loops and switches, the
       innermost last: where each jumps, and the live objects' marks a
       break and a continue destroy back to (the condition's variable is
       between them) */
    struct JumpTarget {
        codegen::gen::Label break_to, continue_to;
        bool continues = false;
        uint32_t break_mark = 0, mark = 0;
    };
    OwnedArray<JumpTarget> jump_targets;
    /* [stmt.switch]: the case labels of the switches being lowered, the
       innermost's from case_base on */
    struct CaseLabel {
        Statement label;
        codegen::gen::Label at;
    };
    OwnedArray<CaseLabel> case_labels;
    uint32_t case_base = 0;
    /* the next of them to be placed */
    uint32_t case_next = 0;
    /* the live objects where the innermost switch jumps */
    uint32_t switch_mark = 0;
    /* [stmt.label]: the block of a label of the function being lowered,
       the one of that serial number, and the live objects there */
    struct LoweredLabel {
        uint32_t function = 0;
        uint32_t mark = 0;
        bool placed = false;
        codegen::gen::Label at;
        /* the code generator's, of one whose address is taken or an asm
           goto names */
        Optional<uint32_t> number;
    };
    Table<LabelIndex, LoweredLabel> labels;
    uint32_t function_serial = 0;
    /* [stmt.goto]: the jumps to labels not placed yet, each at the block
       `at` with the live objects up to `mark` still to destroy */
    struct PendingGoto {
        Label to;
        codegen::gen::Label at;
        uint32_t mark = 0;
    };
    OwnedArray<PendingGoto> pending_gotos;
    LoweredLabel &lowered_label(Label label);
    Symbol label_symbol(Label label, Location at);
    uint32_t label_number(Label label);
    codegen::gen::Value
    statement_expression(Expression e, codegen::gen::FunctionBuilder &b,
                         Optional<codegen::gen::Value> into = none_value);
    void place_label(Label label, codegen::gen::FunctionBuilder &b);
    void goto_label(Label label, codegen::gen::FunctionBuilder &b);
    codegen::gen::Value condition_value(Expression condition,
                                        codegen::gen::FunctionBuilder &b);
    void unreached_variables(Statement s, codegen::gen::FunctionBuilder &b);
    void case_label(Statement s, codegen::gen::FunctionBuilder &b);
    void loop(Statement s, codegen::gen::FunctionBuilder &b);
    void switch_statement(Statement s, codegen::gen::FunctionBuilder &b);
    void jump_out(bool is_break, codegen::gen::FunctionBuilder &b);
    void destroy(Class c, codegen::gen::Value at,
                 codegen::gen::FunctionBuilder &b);
    void destroy_live(uint32_t first, uint32_t last,
                      codegen::gen::FunctionBuilder &b);
    void end_scope(uint32_t mark, codegen::gen::FunctionBuilder &b);
    void end_full_expression(uint32_t mark, codegen::gen::FunctionBuilder &b);
    void initialize_aggregate(Expression aggregate, codegen::gen::Value at,
                              codegen::gen::FunctionBuilder &b);
    void destroy_subobjects(Class c, codegen::gen::Value at,
                            codegen::gen::FunctionBuilder &b);
    /* before a return: the live objects, then a destructor's subobjects */
    void leave(codegen::gen::FunctionBuilder &b);
    void call_constructor(Symbol constructor, codegen::gen::Value at,
                          codegen::gen::FunctionBuilder &b);
    /* [class.virtual] (virtual-tables.cpp): a polymorphic class's virtual
       table ([abi:vtable-components]) and type_info object
       ([abi:rtti-layout]), defined here or in the unit of its key
       function ([abi:vague-vtable]); its deleting destructor (D0) */
    struct ClassSymbols {
        Class of;
        Optional<Symbol> vtable, typeinfo, deleting;
    };
    OwnedArray<ClassSymbols> class_symbols;
    ClassSymbols &symbols_of(Class c);
    Optional<Function> key_function(Class c);
    Symbol vtable_symbol(Class c);
    Symbol typeinfo_symbol(Class c);
    Symbol deleting_destructor(Class c);
    /* the base object destructor (D2) of class `c`: its declared one's or
       the implicit one's */
    Symbol base_destructor(Class c);
    /* the virtual table pointer of the object at `at` set to class `c`'s
       table ([abi:class-types]: at offset zero) */
    void store_vtable_pointer(Class c, codegen::gen::Value at,
                              codegen::gen::FunctionBuilder &b);
    /* [class.virtual]/2: the address of the final overrider of virtual
       function `f` of the object `object` points to, read from its
       virtual table */
    codegen::gen::Value virtual_callee(Function f, codegen::gen::Value object,
                                       codegen::gen::FunctionBuilder &b);
    /* [class.dtor]/12: a deleting destructor: the complete object's
       destructor, then operator delete(void*, size_t) of its storage */
    struct DeletingBody {
        Class of;
        Symbol symbol;
    };
    OwnedArray<DeletingBody> deleting_bodies;
    void deleting_body(const DeletingBody &body);
    Optional<Symbol> abi_class_type_info, abi_si_class_type_info, sized_delete;
    /* how the function being lowered returns its result, and of one
       returned in memory the caller's object (SPEC-vir.md 9.2) */
    Passed returned;
    Optional<codegen::gen::Value> result_object;
    OwnedArray<Name> static_locals;
    /* a refusal in the function being lowered */
    bool failed = false;
};

} // namespace cplusplus::sema2
