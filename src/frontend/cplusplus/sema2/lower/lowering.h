/*
 * lowering.h: sema2's model to the code generator (doc/PLAN-sema2.md,
 * "Lowering"): each entity a symbol of the back end, each function body
 * VIR built through codegen/gen.h.  Failed folds are cached on the model.
 */
#pragma once

#include "../context/context.h"
#include "vtable-layout.h"
#include "../context/evaluation/evaluator.h"
#include "back-end.h"

namespace cplusplus::sema2
{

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
          initialization(context, EvaluationPurpose::Language)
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
    /* [abi:calls]: how an argument or a result of a type is passed: a
       scalar, or an object of class type as the target classifies it */
    struct Passed {
        bool aggregate = false;
        /* a parameter that is the address of the caller's object
           ([abi:non-trivial-parameters]) */
        bool by_address = false;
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
        /* every parameter is, and `signature` has them */
        bool parameters_passed = false;
        OwnedArray<Passed> parameters;
        codegen::gen::Signature signature;
    };
    void abi_signature(Type returns, const OwnedArray<Type> &parameters,
                       bool variadic, bool member, AbiSignature &out) const;
    bool fields_of(Type type, uint64_t base,
                   OwnedArray<codegen::gen::Field> &out) const;
    /* a frame object for an object of `type` (one with a layout) */
    codegen::gen::Value temporary(Type type, codegen::gen::FunctionBuilder &b);
    /* a base class subobject under construction or destruction
       ([abi:mangling-special-ctor-dtor]: the base object variants): the
       VTT its constructor or destructor is given, when its class has
       virtual bases */
    struct BaseSubobject {
        Optional<codegen::gen::Value> vtt;
    };
    /* [dcl.init]/17.6: the object of class type at `at` initialized by
       `initializer`, a prvalue of its class; `base`: at `at` is not a
       complete object but a base class subobject */
    void initialize_object(Expression initializer, codegen::gen::Value at,
                           codegen::gen::FunctionBuilder &b,
                           Optional<BaseSubobject> base = none_value);
    void scope(Scope region, bool functions);
    void function(Function f, Optional<Symbol> as = none_value);
    /* [class.base.init]/13: the bases, then the members, of the object of
       class `c` at `at`, initialized by `constructor`'s mem-initializers
       or as default-initialization does; `complete`: its virtual bases
       too ([class.base.init]/13.1: "only for the constructor of the most
       derived class") */
    void initialize_subobjects(Class c, codegen::gen::Value at,
                               Optional<Function> constructor, bool complete,
                               codegen::gen::FunctionBuilder &b);
    void initialize_base(Class base, codegen::gen::Value at,
                         const BaseSubobject &subobject,
                         Optional<Function> constructor,
                         codegen::gen::FunctionBuilder &b);
    /* what the constructor or destructor of `c` being lowered gives its
       base class subobject of class `base` at `offset` */
    BaseSubobject base_subobject(Class c, Class base, uint64_t offset,
                                 codegen::gen::FunctionBuilder &b);
    void variable(Variable v);
    void statement(Statement s, codegen::gen::FunctionBuilder &b);
    void substatement(Statement s, codegen::gen::FunctionBuilder &b);
    codegen::gen::Value expression(Expression e,
                                   codegen::gen::FunctionBuilder &b);
    void parameter_slots(Function f, const OwnedArray<Passed> &passed,
                         uint32_t implicit, codegen::gen::FunctionBuilder &b);
    /* [class.default.ctor]/4: the implicit default constructor of a class
       with default member initializers, run on the object at `at` */
    void default_initialize(Class c, codegen::gen::Value at,
                            codegen::gen::FunctionBuilder &b,
                            Optional<BaseSubobject> base = none_value);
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
    codegen::gen::Value pointer_binary(Expression e,
                                       codegen::gen::FunctionBuilder &b);
    codegen::gen::Value unary(Expression e, codegen::gen::FunctionBuilder &b);
    /* [expr.log.and], [expr.log.or]: the right operand evaluated only
       when the left does not decide */
    codegen::gen::Value logical(Expression e, codegen::gen::FunctionBuilder &b);
    /* [expr.cond]/1: the chosen operand's value, or of a glvalue its
       address; discarded: evaluated for its effects alone */
    codegen::gen::Value conditional(Expression e, bool glvalue,
                                    codegen::gen::FunctionBuilder &b);
    Optional<Expression> chosen_operand(Expression e);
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
    codegen::gen::Value
    derived_to_base_pointer(Expression e, codegen::gen::FunctionBuilder &b);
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
                                     codegen::gen::FunctionBuilder &b);
    codegen::gen::Value call(Expression e, codegen::gen::FunctionBuilder &b,
                             Optional<codegen::gen::Value> into = none_value,
                             Optional<BaseSubobject> base = none_value);
    Symbol function_symbol(Function f);
    /* another symbol `name` for a variant of `f` (or, none, of an
       implicitly-defined member), linked as `f` is; `emitted`: its body is
       this unit's to make */
    Symbol variant_symbol(Optional<Function> f, const OwnedBuffer &name,
                          bool &emitted);
    /* [abi:mangling-special-ctor-dtor]: the constructor `f` called for a
       complete object, or for a base class subobject: one function when
       its class has no virtual bases */
    Symbol constructor_symbol(Function f, bool complete);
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
    /* [ext:clang_vla] the stack as it was before the innermost block's
       first variable length array, given back where the block ends */
    Optional<codegen::gen::Value> block_stack;
    /* ... an enclosing block's arrays are in scope */
    bool enclosing_block_stack = false;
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
        /* its virtual bases are its to initialize */
        bool complete = false;
        Symbol symbol;
    };
    OwnedArray<ImplicitMember> implicit_members;
    Symbol implicit_member(Class c, bool destructor, bool complete);
    /* the complete object constructors of classes with virtual bases used
       and not lowered yet, by constructor */
    struct CompleteConstructor {
        Function function;
        Symbol symbol;
        bool emitted = false;
    };
    OwnedArray<CompleteConstructor> complete_constructors;
    void implicit_member_body(const ImplicitMember &member);
    /* [stmt.jump]/2, [stmt.dcl]/2: the objects of automatic storage
       duration with a destructor to call, in the order made; a block
       destroys back to its mark as it ends, a return all of them */
    struct LiveObject {
        Class of;
        codegen::gen::Value at;
    };
    OwnedArray<LiveObject> live;
    /* a variable every return statement seen so far in its scope returns */
    struct ReturnSlot {
        Variable variable;
        uint32_t depth = 0;
    };
    void choose_returned(Statement s, uint32_t depth,
                         OwnedArray<ReturnSlot> &open);
    /* [stmt.break], [stmt.cont]: the enclosing loops and switches, the
       innermost last: where each jumps, and the live objects' mark it
       destroys back to */
    struct JumpTarget {
        codegen::gen::Label break_to, continue_to;
        bool continues = false;
        uint32_t mark = 0;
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
    void loop(Statement s, codegen::gen::FunctionBuilder &b);
    void switch_statement(Statement s, codegen::gen::FunctionBuilder &b);
    void jump_out(bool is_break, codegen::gen::FunctionBuilder &b);
    void destroy(Class c, codegen::gen::Value at,
                 codegen::gen::FunctionBuilder &b,
                 Optional<BaseSubobject> base = none_value);
    void destroy_live(uint32_t mark, codegen::gen::FunctionBuilder &b);
    void end_full_expression(uint32_t mark, codegen::gen::FunctionBuilder &b);
    void initialize_aggregate(Expression aggregate, codegen::gen::Value at,
                              codegen::gen::FunctionBuilder &b);
    void destroy_subobjects(Class c, codegen::gen::Value at,
                            codegen::gen::FunctionBuilder &b);
    /* before a return: the live objects, then a destructor's subobjects */
    void leave(codegen::gen::FunctionBuilder &b);
    void call_constructor(Symbol constructor, codegen::gen::Value at,
                          codegen::gen::FunctionBuilder &b,
                          Optional<BaseSubobject> base = none_value);
    /* the parameters every variant of a constructor or destructor of class
       `c` begins with, but the object: its VTT, of a base object one */
    void vtt_parameter(Class c, bool complete, OwnedArray<Type> &out) const;
    /* [class.virtual] (virtual-tables.cpp): a polymorphic class's virtual
       table ([abi:vtable-components]) and type_info object
       ([abi:rtti-layout]), defined here or in the unit of its key
       function ([abi:vague-vtable]); its deleting destructor (D0) */
    struct ClassSymbols {
        Class of;
        Optional<Symbol> vtable, vtt, typeinfo, complete, deleting;
    };
    OwnedArray<ClassSymbols> class_symbols;
    ClassSymbols &symbols_of(Class c);
    Optional<Function> key_function(Class c);
    /* [abi:vague-vtable]: where a class's tables are defined */
    enum class TableHome : uint8_t { Elsewhere, Here, Vague };
    TableHome table_home(Class c);
    Symbol vtable_symbol(Class c);
    Symbol vtt_symbol(Class c);
    Symbol vtable_data(const VtableRequest &asked, const OwnedBuffer &name,
                       TableHome home);
    void define_tables(Class c);
    Symbol entry_symbol(const VtableComponent &entry);
    Symbol library_function(const char *name);
    Symbol typeinfo_symbol(Class c);
    /* the destructor of class `c`, its declared one's or the implicit
       one's: of a complete object, or of a base class subobject (one
       function when `c` has no virtual bases); the deleting one (D0) */
    Symbol destructor_symbol(Class c, bool complete);
    Symbol deleting_destructor(Class c);
    /* the virtual table pointers of the object of class `c` at `at`, set
       to its own tables, or (in a base object constructor or destructor of
       a class with virtual bases) those in `vtt` */
    void store_vtable_pointers(Class c, codegen::gen::Value at,
                               Optional<codegen::gen::Value> vtt,
                               codegen::gen::FunctionBuilder &b);
    struct PointerStores;
    void store_pointers(const PointerStores &stores,
                        const SubobjectPlace &place, bool shares,
                        OwnedArray<Class> &seen,
                        codegen::gen::FunctionBuilder &b);
    codegen::gen::Value virtual_base_address(codegen::gen::Value at, Class c,
                                             Class base,
                                             codegen::gen::FunctionBuilder &b);
    codegen::gen::Value base_address(codegen::gen::Value at, Class c,
                                     Class base,
                                     codegen::gen::FunctionBuilder &b);
    /* [class.virtual]/2: the address of the final overrider of virtual
       function `f` of the object `object` points to, read from its
       virtual table */
    codegen::gen::Value virtual_callee(Function f, codegen::gen::Value object,
                                       codegen::gen::FunctionBuilder &b);
    /* the bodies of the destructor variants that call another: a deleting
       one the complete object's, then operator delete(void*, size_t) of
       its storage ([class.dtor]/12); a complete object's one of a class
       with virtual bases the base object's, then those bases' */
    struct DestructorBody {
        Class of;
        bool deleting = false;
        Symbol symbol;
    };
    OwnedArray<DestructorBody> destructor_bodies;
    void destructor_body(const DestructorBody &body);
    void free_object(Class c, codegen::gen::Value object,
                     codegen::gen::FunctionBuilder &b);
    /* [abi:mangling-special-thunks]: the thunks made, and the bodies this
       unit gives them */
    struct ThunkBody {
        VtableComponent entry;
        Symbol symbol;
        bool emitted = false;
    };
    OwnedArray<ThunkBody> thunks;
    Symbol thunk_symbol(const VtableComponent &entry);
    void thunk_body(const ThunkBody &body);
    codegen::gen::Value adjusted(codegen::gen::Value pointer, int64_t constant,
                                 int64_t entry, bool result,
                                 codegen::gen::FunctionBuilder &b);
    /* the function's body built, or refused at `at` */
    void finish_body(Location at, Symbol symbol, vir::Function &built,
                     codegen::gen::FunctionBuilder &b);
    /* the type_info classes' virtual tables: __class_type_info's, __si_'s
       and __vmi_'s */
    std::array<Optional<Symbol>, 3> abi_type_infos;
    Optional<Symbol> sized_delete;
    /* the VTT the constructor or destructor being lowered was given */
    Optional<codegen::gen::Value> vtt_value;
    /* how the function being lowered returns its result, and of one
       returned in memory the caller's object (SPEC-vir.md 9.2) */
    Passed returned;
    Optional<codegen::gen::Value> result_object;
    OwnedArray<Name> static_locals;
    /* a refusal in the function being lowered */
    bool failed = false;
};

/* the virtual bases of `c` in the order its complete object constructor
   initializes them ([class.base.init]/13.1) */
void construction_order(Class c, OwnedArray<Class> &out);

} // namespace cplusplus::sema2
