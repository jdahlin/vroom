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

class Mangler;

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
                       bool variadic, bool member, AbiSignature &out) const;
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
    Symbol static_object(Variable v, const OwnedBuffer &name,
                         Optional<Expression> pointed, int64_t value,
                         ObjectLinkage linkage);
    codegen::gen::Value variable_address(Variable v, Location at,
                                         codegen::gen::FunctionBuilder &b);
    codegen::gen::Value initial_value(Type type, Expression initializer,
                                      codegen::gen::FunctionBuilder &b);
    Optional<int64_t> constant(Expression e);
    /* a static initializer's value: the fold, or a constant expression's */
    Optional<int64_t> static_value(Expression e);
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
    void discarded_conditional(Expression e, codegen::gen::FunctionBuilder &b);
    /* [class.temporary]/4: the temporaries made since `mark`, by an
       operand evaluated only when `condition` is `when`, are destroyed
       under it (called at the operand's end) */
    void conditional_since(uint32_t mark, codegen::gen::Value condition,
                           bool when, codegen::gen::FunctionBuilder &b);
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
    void discarded(Expression e, codegen::gen::FunctionBuilder &b);
    /* (a result of class type into `into`, or a temporary: its address) */
    codegen::gen::Value builtin_call(Expression e,
                                     codegen::gen::FunctionBuilder &b);
    codegen::gen::Value call(Expression e, codegen::gen::FunctionBuilder &b,
                             Optional<codegen::gen::Value> into = none_value);
    Symbol used_function(const OwnedBuffer &name, const Mangler &mangler);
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
        Symbol symbol;
    };
    OwnedArray<ImplicitMember> implicit_members;
    Symbol implicit_member(Class c, bool destructor);
    void implicit_member_body(const ImplicitMember &member);
    /* [stmt.jump]/2, [stmt.dcl]/2: the objects of automatic storage
       duration with a destructor to call, in the order made; a block
       destroys back to its mark as it ends, a return all of them */
    /* and the other cleanups of a scope's end: what an exception leaving it
       undoes too ([except.ctor]/1) */
    struct LiveObject {
        enum class Kind : uint8_t {
            Object, /* the object of class `of` at `at` */
            /* [except.ctor]/3: the elements of class `of` of an array, from
               `at` up to the one whose address is in the slot `extent` */
            Elements,
            /* [expr.new]/26, [expr.delete]/7: the storage deallocations[
               action] frees */
            Storage,
            /* [except.throw]/4: an exception object's storage at `at` */
            Exception,
            /* [except.handle]/7: the exception a handler has caught */
            Handled,
            /* the handlers try_regions[action] of the try block entered */
            Try,
            Done, /* nothing: it was undone, or has an owner now */
        };
        Optional<Class> of;
        codegen::gen::Value at;
        Kind kind = Kind::Object;
        /* undone only when an exception leaves the scope */
        bool unwinding_only = false;
        /* Handled: ending the handler may run a destructor that throws */
        bool throws = false;
        /* conditions[condition - 1]: made only when it held (0: always) */
        uint32_t condition = 0;
        uint32_t action = 0;
        /* its unwind_nodes[node - 1], once a call unwinds to it */
        uint32_t node = 0;
        Optional<codegen::gen::Value> extent;
    };
    OwnedArray<LiveObject> live;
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
                 codegen::gen::FunctionBuilder &b);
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
                          bool may_throw = true);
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
    /* [expr.new], [expr.delete], [expr.prim.id.dtor] (new-delete.cpp) */
    codegen::gen::Value new_expression(Expression e,
                                       codegen::gen::FunctionBuilder &b);
    void delete_expression(Expression e, codegen::gen::FunctionBuilder &b);
    void destructor_call(Expression e, codegen::gen::FunctionBuilder &b);
    /* [except] (exceptions.cpp) */
    void throw_expression(Expression e, codegen::gen::FunctionBuilder &b);
    /* (`whole`: s is the function-try-block of that constructor or
       destructor) */
    void try_statement(Statement s, codegen::gen::FunctionBuilder &b,
                       Optional<Function> whole = none_value);
    void handler(Statement s, bool rethrows, codegen::gen::Label done,
                 codegen::gen::FunctionBuilder &b);
    /* ... what a call unwinds to: a node for each cleanup an exception met,
       linked to the one around it, each function's own.  Its block undoes
       the entry and goes on to `outer`'s; its pad is where a call made
       inside it lands (written at the function's end) */
    struct UnwindNode {
        LiveObject entry;
        uint32_t outer = 0; /* unwind_nodes[outer - 1] */
        codegen::gen::Label block;
        Optional<codegen::gen::Label> pad;
    };
    struct TryHandler {
        Optional<Symbol> type; /* none: catch (...) */
        codegen::gen::Label at;
    };
    struct TryRegion {
        uint32_t first = 0, count = 0; /* of try_handlers */
    };
    struct Condition {
        codegen::gen::Value value; /* or the slot it is kept in */
        bool in_slot = false;
        bool when = false;
        uint32_t inner = 0; /* conditions[inner - 1], asked after it */
    };
    struct Deallocation {
        Function function;
        codegen::gen::Value storage;
        Optional<codegen::gen::Value> size;
        uint64_t alignment = 0;
        /* a placement one's arguments: deallocation_arguments */
        bool placement = false;
        uint32_t first = 0, count = 0;
    };
    OwnedArray<UnwindNode> unwind_nodes;
    OwnedArray<TryHandler> try_handlers;
    OwnedArray<TryRegion> try_regions;
    OwnedArray<Condition> conditions;
    OwnedArray<Deallocation> deallocations;
    OwnedArray<codegen::gen::Value> deallocation_arguments;
    /* the exception and the selector a landing pad received */
    Optional<codegen::gen::Value> exception_slot, selector_slot;
    Optional<codegen::gen::Label> resume_block, terminate_block, terminate_pad;
    /* [except.spec]/5: an exception leaving the function calls
       std::terminate */
    bool function_terminates = false;
    /* [except.terminate]/1.1, /1.5: what is lowered runs while an exception
       is handled: one it throws calls std::terminate */
    bool cleaning_up = false;
    /* the live entries around what is lowered, when not all of them */
    Optional<uint32_t> unwinding_depth;
    /* a destructor's subobjects: `live` entries from here on */
    uint32_t subobjects_from = 0;
    /* a destructor's handler: its subobjects are destroyed */
    bool subobjects_destroyed = false;
    Optional<BackEnd::ExceptionSymbols> exception_symbols;
    /* a function's state above and the objects', made empty for the next */
    void begin_function(bool terminates);
    /* its landing pads and cleanups written, its last code */
    void finish_unwinding(codegen::gen::FunctionBuilder &b);
    /* the next call may throw (or not): where it unwinds to */
    void before_call(bool may_throw, codegen::gen::FunctionBuilder &b);
    Optional<codegen::gen::Label> unwind_pad(codegen::gen::FunctionBuilder &b);
    uint32_t unwind_node(uint32_t depth, codegen::gen::FunctionBuilder &b);
    void landing_pad(uint32_t node, codegen::gen::FunctionBuilder &b);
    void unwind_block(uint32_t node, codegen::gen::FunctionBuilder &b);
    void go_on_unwinding(uint32_t outer, codegen::gen::FunctionBuilder &b);
    void clean_up(const LiveObject &entry, codegen::gen::FunctionBuilder &b);
    /* entry `index` of `live` needs no undoing from here on */
    void retire(uint32_t index);
    /* the subobject of class `c` at `at` is constructed: destroyed if the
       constructor throws ([except.ctor]/3) */
    void constructed(Class c, codegen::gen::Value at);
    /* [except.ctor]/3: a destructor's subobjects, destroyed if it throws */
    static uint32_t guarded_subobjects(Class c);
    void guard_subobjects(Class c, codegen::gen::Value at,
                          codegen::gen::FunctionBuilder &b);
    /* the elements of class `c` from `begin` up to the address in the slot
       `extent` destroyed, the last first */
    void destroy_elements(Class c, codegen::gen::Value begin,
                          codegen::gen::Value extent,
                          codegen::gen::FunctionBuilder &b);
    void deallocate(const Deallocation &d, codegen::gen::FunctionBuilder &b);
    /* freed when an exception leaves what follows: its place in `live` */
    uint32_t guard_storage(const Deallocation &d);
    /* the allocation function's call for a new-expression (`keep`: its
       placement arguments appended to deallocation_arguments) */
    codegen::gen::Value allocate(Expression e, codegen::gen::Value size,
                                 uint64_t alignment, bool keep,
                                 codegen::gen::FunctionBuilder &b);
    codegen::gen::Value array_bytes(codegen::gen::Value count, uint64_t element,
                                    uint64_t cookie,
                                    codegen::gen::FunctionBuilder &b);
    uint64_t cookie_bytes(Type element) const;
    /* where the count is, before the `elements` */
    codegen::gen::Value cookie_count(codegen::gen::Value elements,
                                     codegen::gen::FunctionBuilder &b);
    Optional<uint32_t> destructor_slot(Class c) const;
    void destroy_virtually(Class c, bool deleting, codegen::gen::Value at,
                           codegen::gen::FunctionBuilder &b);
    void call_destructor(codegen::gen::Value callee, codegen::gen::Value at,
                         bool may_throw, codegen::gen::FunctionBuilder &b);
    /* a call of `f`, no member function with an object, with the values
       given (an object of class type: its address) */
    codegen::gen::Value call_with(Function f,
                                  const OwnedArray<codegen::gen::Value> &given,
                                  codegen::gen::FunctionBuilder &b);
    /* a call of a function of the C++ run-time library, whose parameters
       are its arguments' types */
    codegen::gen::Value
    runtime_call(const char *name, CheckedSpan<const codegen::gen::Value> given,
                 Optional<codegen::gen::Scalar> result, bool may_throw,
                 codegen::gen::FunctionBuilder &b);
    struct RuntimeSymbol {
        const char *name = "";
        Symbol symbol;
    };
    OwnedArray<RuntimeSymbol> runtime_symbols;
    Symbol runtime_function(const char *name);
    /* [abi:rtti-layout]: the std::type_info object of `type` */
    Symbol type_info(Type type);
    /* ... of `size` bytes: the virtual table of its class `kind`, its name,
       and of a pointer's `flags` and the pointee's object */
    Symbol type_info_object(Type type, const char *kind, uint32_t size,
                            uint32_t flags, Optional<Symbol> pointee,
                            bool internal);
    struct TypeInfoSymbol {
        Type type;
        Symbol symbol;
    };
    OwnedArray<TypeInfoSymbol> type_infos;
    void initialize_new_array(Expression e, codegen::gen::Value first,
                              codegen::gen::Value count, Type element,
                              codegen::gen::FunctionBuilder &b);
    /* [expr.typeid], [expr.dynamic.cast] (type-information.cpp): the
       address of the std::type_info object `e` names; the pointer, or the
       object's address, a dynamic_cast finds */
    codegen::gen::Value type_information(Expression e,
                                         codegen::gen::FunctionBuilder &b);
    codegen::gen::Value dynamic_cast_value(Expression e,
                                           codegen::gen::FunctionBuilder &b);
    /* [except.handle]: the address of the exception object of the handler
       being entered */
    Optional<codegen::gen::Value> caught_object;
    Optional<Symbol> abi_class_type_info, abi_si_class_type_info;
    /* how the function being lowered returns its result, and of one
       returned in memory the caller's object (SPEC-vir.md 9.2) */
    Passed returned;
    Optional<codegen::gen::Value> result_object;
    OwnedArray<Name> static_locals;
    /* a refusal in the function being lowered */
    bool failed = false;
};

} // namespace cplusplus::sema2
