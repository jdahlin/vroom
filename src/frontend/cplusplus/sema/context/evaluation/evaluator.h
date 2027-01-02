/*
 * evaluator.h: the execution of constant evaluation (doc/PLAN-sema-constexpr.md).
 * It runs analysed nodes and says what happened; whether that satisfies a
 * language requirement, and every diagnostic, is its caller's
 * (rules/expression/constant-expression.h), and so is what to do with no
 * value (lowering emits the code instead).
 */
#pragma once

#include "../context.h"
#include "../restore.h"
#include "memory.h"
#include "subobject.h"

namespace cplusplus::sema
{

/* what the caller asks of an evaluation */
enum class EvaluationPurpose : uint8_t {
    /* [expr.const]: a core constant expression's value; what is found of a
       variable is published on it */
    Language,
    /* lowering's fold: the value the code would compute, so without the
       operations only [expr.const]/5 forbids; nothing is published, nothing
       called or modified, and a node with no value is marked so that a
       tree is walked once */
    Folding,
    /* the initial value of an object of static storage duration: as
       Language, and also what clang computes though /5 forbids it */
    StaticObject,
    /* [impl.clang]: what clang writes into an object of static storage
       duration that no constant expression initializes: as a condition of
       the code's, and numbers as pointers and addresses as integers */
    StaticData,
};

/* the bytes [impl.clang]'s fold made of an initializer, zeros where
   nothing was given, and the addresses among them */
struct StaticBytes {
    OwnedArray<uint8_t> bytes;
    struct Address {
        uint32_t offset = 0;
        ConstantAddress at;
        Location where;
        /* (what integer arithmetic on it added) */
        int64_t added = 0;
    };
    OwnedArray<Address> addresses;
};

enum class EvaluationStatus : uint8_t {
    Value,
    /* no core constant expression */
    NotConstant,
    /* sema does not evaluate it yet: no claim either way */
    Unsupported,
};

/* why there is no value, where a note can say it */
enum class Violation : uint8_t {
    None,
    /* `what` is the whole note */
    Stated,
    /* `what`, which no definition is checked for */
    StatedInCall,
    NonConstantVariable,    /* [expr.const]/5.8 */
    UnknownInitializer,     /* [expr.const]/4 */
    OutsideLifetime,        /* [basic.life]/1, by `access` */
    DeletedObject,          /* ... of storage deleted since */
    InitializerNotConstant, /* [expr.const]/4 */
    Modification,           /* [expr.const]/5.16 */
    ReinterpretCast,        /* [expr.const]/5.15 */
    CastFromVoid,           /* [expr.const]/5.14 */
    NonConstexprCall,       /* [expr.const]/5.2 */
    EnumerationRange,       /* [expr.static.cast]/10 */
    Operation,              /* [expr.const]/5.7, `operation.fault` */
    UndefinedFunction,      /* [expr.const]/5.3 */
    DepthExceeded,          /* [implimits] */
    StepsExceeded,          /* [implimits] */
    ElementRange,           /* [expr.add]/4: `operand` of `high` elements */
    PointerToVariable,      /* [expr.const]/11: no constant address */
    /* `what`, whose {} is the expression's type: of a const or volatile
       object */
    StatedOfType,
    Uninitialized, /* [dcl.init]/12, of `variable` when it is one's */
    MutableMember, /* [expr.const]/5.9: `member` */
    /* [basic.life]/9: `variable`, or a part of it, where its scope ends */
    DestroyedBefore,
    InactiveMember, /* [expr.const]/5.10: `member`; `active` is, or none */
    /* [impl.clang]: what clang's memcmp, memchr and memcpy, `at`, do not read
       or copy in a constant expression.  Of arrays of `type` and `other`,
       not both of narrow characters; of one of `type`; an object of `type`,
       which is incomplete */
    ComparedTypes,
    SearchedType,
    IncompleteType,
    /* ... the source (`low`: the destination) is no object's address: null,
       or the number `value` */
    CopyOfNoObject,
    /* ... from objects of `type` to ones of `other`; between ones of `type`,
       which is incomplete or not trivially copyable */
    CopyConversion,
    CopyIncomplete,
    CopyNontrivial,
    /* ... `value` bytes, no multiple of the `high` of `type`; `value`
       elements, more than the source (`low`: the destination) has */
    CopyRemainder,
    CopyRange,
    CopyOverlap,
    /* ... __builtin_assume_aligned: `at`, whose object is aligned to `low`
       bytes, less than the `high` asserted */
    AlignmentLess,
};

/* what is done with an object that does not allow it */
enum class ObjectAccess : uint8_t { Read, Assignment, MemberCall, Destruction };

/* what an evaluation came to */
struct EvaluationResult {
    EvaluationStatus status = EvaluationStatus::Value;
    Violation violation = Violation::None;
    /* a Value's, of the expression's type (a ConstantAddress of a
       pointer or a glvalue); else an Operation's right or only operand,
       or an EnumerationRange's */
    ConstantValue value;
    /* the violation's expression; where its note is when that is not the
       expression's own place */
    Optional<Expression> at;
    Optional<Location> place;
    Optional<DataMember> member, active;
    Optional<Variable> variable;
    Optional<Function> function;
    /* an Operation's fault, and an Overflow's mathematical value (not an
       OperationValue: every evaluation's rules hold two of these results,
       on the stack of each level of an instantiation) */
    OperationFault fault{};
    ConstantValue exact{};
    FundamentalType exact_type = FundamentalType::Int128;
    /* an EnumerationRange's values */
    uint64_t low = 0, high = 0;
    /* the types a memory function's violation is about */
    Optional<Type> type, other;
    /* an Unsupported's place and rule, a Stated violation's note */
    Optional<Location> unsupported_at;
    const char *subclause = "";
    const char *what = "";
    /* [expr.const]/11: the initialization is constant, and this is why the
       object's destruction is not */
    bool in_destruction = false;
    ObjectAccess access = ObjectAccess::Read;
};

/* [impl.clang]: an object larger than this is not evaluated */
inline constexpr uint64_t object_size_limit = ConstantAddress::size_limit;

inline Type innermost_element(Type type)
{
    type = type.element_type();
    return type;
}

/* a value, or none: why is the evaluator's `failure` (in two registers:
   every node evaluated returns one) */
/* `high`: the second word of a type of two (model/constant-value.h) */
struct [[nodiscard]] Evaluated {
    uint64_t value = 0;
    uint64_t high = 0;
    bool known = false;
    explicit operator bool() const
    {
        return known;
    }
    ConstantAddress address() const
    {
        return ConstantAddress::from_value(value);
    }
    ConstantValue constant() const
    {
        return {.low = value, .high = high};
    }
};

class Evaluator
{
  public:
    Evaluator(Context &context, EvaluationPurpose purpose)
        : context(context), memory(context.constants), purpose(purpose),
          depth_limit(context.constexpr_depth()),
          step_limit(context.constexpr_steps())
    {
        if (step_limit == 0)
            step_limit = UINT32_MAX;
    }
    /* a prvalue's value (one of class type: none, only whether it has
       one) */
    EvaluationResult evaluate(Expression prvalue);
    /* [impl.clang]: from now on a __builtin_constant_p whose operand has no
       value yet, and no effect, has none either: the code asks again where it
       is inlined */
    void leave_questions()
    {
        leaves_questions = true;
    }
    void mark_long_chain(Expression e);
    /* ... of a condition evaluated at run time: [meta.const.eval]: not
       manifestly constant-evaluated */
    EvaluationResult evaluate_condition(Expression prvalue);
    /* ... of a new-expression's bound or a value converted in a list, as
       constant as in a constant expression otherwise */
    EvaluationResult evaluate_operand(Expression prvalue);
    /* [impl.clang]: the integer clang folds what is no constant expression
       to, as static data's, and whatever it allocated */
    EvaluationResult fold_integer(Expression prvalue);
    /* ... that a read of the variable `name` names is */
    EvaluationResult evaluate_read(Expression name);
    /* [impl.clang]: does __builtin_constant_p's operand have a value, the
       const floating variables read too */
    EvaluationResult probe_operand(Expression prvalue);
    /* [impl.clang]: `init` as the object of `type`, when every part folds
       (StaticData); false: code is to initialize it */
    bool static_data(Expression init, Type type, StaticBytes &made);
    /* [dcl.constexpr]/6: the one evaluation of a function at its
       definition, its parameters and object without a value: a violation
       that every invocation has, or none */
    EvaluationResult definition(Function f, Statement body);
    /* [expr.const]/2, /11: `variable` initialized with `init`, and its
       value kept on it (Variable::constant_value, a kept block's number of
       a class or an array); by_default: default-initialized, `init` being
       where */
    EvaluationResult initialize_variable(Variable variable, Expression init,
                                         bool by_default = false);
    /* [expr.const]/13: the value of an immediate invocation, kept: of a
       prvalue of class type the block of its object */
    EvaluationResult evaluate_result(Expression call);
    /* [ext:clang_source_location]: a member of the object of
       __builtin_source_location(): a string-literal's address, or a
       number */
    struct MemberValue {
        DataMember member;
        Optional<Expression> string;
        uint32_t number = 0;
    };
    /* ... that object, of `type`, kept: its block */
    EvaluationResult static_object(Location at, Type type,
                                   CheckedSpan<const MemberValue> values);
    /* [ext:gnu_compound_literals]: the object of static storage duration
       `initializer`, a prvalue, initializes: its kept block */
    EvaluationResult static_object(Expression initializer);
    /* [ext:gnu_attributes]: the value of an enable_if's `condition`, a
       prvalue of type bool, with the variables of `scope` the parameters
       initialized with `arguments`, one each (none: not known), which are
       of the types `parameters`; `this` is `object`'s address (none: not
       known) */
    EvaluationResult
    condition(Expression condition, Optional<Scope> scope,
              ParameterList parameters,
              CheckedSpan<const Optional<Expression>> arguments,
              Optional<Expression> object = none_value);
    /* ... a diagnose_if's, not manifestly constant-evaluated ([impl.clang]) */
    EvaluationResult
    diagnosed(Expression condition, Optional<Scope> scope,
              ParameterList parameters,
              CheckedSpan<const Optional<Expression>> arguments,
              Optional<Expression> object = none_value);
    /* [ext:gnu_attributes]: __builtin_object_size(pointer, kind)
       where the expression tells the object */
    EvaluationResult object_bytes(Expression pointer, uint64_t kind);
    /* a call the last evaluation failed in: the arguments, of integral
       types, are `count` traced values from `first` on */
    struct TracedCall {
        Expression call;
        Function function;
        uint32_t first = 0;
        uint32_t count = 0;
        /* (an object, a class's or a pointer argument, a specialization:
           their spelling is not written yet) */
        bool spelled = false;
    };
    /* the calls that were active at the last failure, innermost first */
    CheckedSpan<const TracedCall> traced_calls() const
    {
        return {trace.data(), trace.size()};
    }
    ConstantValue traced_value(uint32_t i) const
    {
        return trace_values[i];
    }
    /* the nodes asked for, of -fcxx-analysis-statistics */
    uint64_t visits() const
    {
        return visit_count;
    }
    /* the temporary objects the evaluations so far materialized */
    uint32_t materialized() const
    {
        return temporary_count;
    }

  private:
    using Base = ConstantAddress::Base;
    /* what an active call has of its own */
    struct Frame {
        /* its objects, from its parameters on */
        uint32_t base = 0;
        /* [class.this]/1: the object pointer (null: `this` has none) */
        ConstantAddress object;
        /* the object a class result initializes */
        ConstantAddress result;
        Optional<Expression> call;
        Optional<Function> function;
        /* the case label a switch is going to */
        Optional<Statement> seeking;
        bool returns_reference = false;
    };
    /* [expr.ass]: the assignment being evaluated: its right operand's
       value, evaluated first, and its object, which Assigned reads */
    struct Assignment {
        Expression operand;
        ConstantValue right;
        Expression object;
        ConstantAddress place;
        ConstantValue before;
    };
    /* the variable whose initializer is evaluated: the object that is to
       be it */
    struct Initializing {
        DeclarationIndex variable;
        ConstantAddress object;
    };
    /* how a statement ended: on to the next, by a jump, with the call's
       result, or without a value (`failure`) */
    enum class Jump : uint8_t { None, Break, Continue, Return, Failed };
    struct Flow {
        ConstantValue value;
        Jump jump = Jump::None;
    };

    /* ---- failures (evaluator.cpp) ---- */
    static Evaluated value(uint64_t bits)
    {
        return {.value = bits, .known = true};
    }
    static Evaluated value(ConstantAddress address)
    {
        return {.value = address.value(), .known = true};
    }
    [[gnu::cold]] Evaluated violated(Violation violation, Expression at);
    [[gnu::cold]] Evaluated violated(Violation violation, Expression at,
                                     Variable variable);
    [[gnu::cold]] Evaluated violated(Violation violation, Expression at,
                                     Function function);
    /* [expr.const]/5.9: `at` reads a mutable member of a constant object */
    [[gnu::cold]] Evaluated mutable_read(Expression at);
    /* a violation whose note is `note` */
    [[gnu::cold]] Evaluated stated(Expression at, const char *note);
    [[gnu::cold]] Evaluated null_read(Expression at);
    [[gnu::cold]] Evaluated stated_in_call(Expression at, const char *note);
    [[gnu::cold]] Evaluated unsupported(Location at, const char *subclause,
                                        const char *what);
    [[gnu::cold]] Evaluated unsupported(Expression at, const char *what)
    {
        return unsupported(at.where(), "expr.const", what);
    }
    /* an operation's value, or its fault at `at` */
    Evaluated operated(Expression at, const OperationValue &result,
                       ConstantValue operand);
    Evaluated out_of_steps();
    /* a read of an object without a value, by `at` */
    [[gnu::cold]] Evaluated uninitialized(Expression at, ConstantAddress from);
    [[gnu::cold]] Evaluated inactive(Expression at, const ConstantView &in,
                                     ConstantAddress place);
    /* [impl.clang]: in a definition's evaluation, what comes after a failed
       part is evaluated too, for the violations every invocation has;
       false: the failure ends the evaluation */
    [[gnu::cold]] bool overlooked();
    [[gnu::cold]] void keep_unconditional();
    [[gnu::cold]] Evaluated either_arm(Expression conditional);
    [[gnu::cold]] void failed_in(Expression call, Function f, uint32_t first,
                                 uint32_t given);
    /* the failure's note is at `place` */
    [[gnu::cold]] Evaluated noted_at(Location place)
    {
        failure.place = place;
        return {};
    }
    /* (`two_words`: the result is a value of a type of two words) */
    template <class Run> EvaluationResult outermost(bool two_words, Run run);

    /* ---- values (expression.cpp) ---- */
    Evaluated prvalue(Expression e);
    bool rounding_kept(Expression e);
    Evaluated node(Expression e);
    static Optional<Expression> structured_binding(Expression glvalue)
    {
        if (glvalue.kind() != ExpressionKind::Name)
            return none_value;
        auto variable = glvalue.named().as_variable();
        if (!variable)
            return none_value;
        return variable->binding();
    }
    Evaluated read(Expression glvalue);
    Evaluated conversion(Expression e);
    Evaluated within_enumeration(Expression conversion, ConstantValue operand,
                                 ConstantValue converted);
    Evaluated binary(Expression e);
    Evaluated three_way(Expression e, ConstantValue left, ConstantValue right);
    bool asked_when_inlined(Expression operand) const;
    Evaluated probe(Expression e);
    Evaluated address_as_number(Expression e, Evaluated operand);
    /* ... whether it takes `probed`, of `type`, for a constant */
    bool probed_constant(Type type, ConstantValue probed) const;
    bool constant_pointer(ConstantAddress at) const;
    Evaluated discard(Expression e);
    /* ---- values of two words (model/constant-value.h) ---- */
    static Evaluated valued(ConstantValue v)
    {
        return {.value = v.low, .high = v.high, .known = true};
    }
    /* the value of `type`: no high word where the type has one alone */
    static ConstantValue held(Evaluated evaluated, Type type)
    {
        if (has_two_words(type.representation()))
            return evaluated.constant();
        return ConstantValue::of(evaluated.value);
    }
    /* ---- pointers (pointer.cpp) ---- */
    Evaluated pointer_binary(Expression e, uint64_t left, uint64_t right);
    Evaluated member_pointers_equal(Expression comparison, uint64_t left,
                                    uint64_t right);
    /* `bytes` further on in the storage of the object `from` is into */
    Evaluated displaced(Expression at, ConstantAddress from,
                        common::Int128 bytes);
    Evaluated pointer_sum(Expression at, Type pointer, ConstantAddress from,
                          common::Int128 elements);
    Evaluated pointer_difference(Expression at, Type pointer,
                                 ConstantAddress left, ConstantAddress right);
    Designated designated(ConstantAddress at, Type type) const;
    Checked ordered(Expression at, ConstantAddress left, ConstantAddress right);
    Evaluated pointer_comparison(Expression at, BinaryOperator op,
                                 ConstantAddress left, ConstantAddress right);
    /* the array an element of type `element` is in */
    bool array_of(ConstantAddress at, Type element, FoundSubobject &found);
    Optional<Type> root_type(ConstantAddress at) const;
    /* [ext:gnu_attributes]: it is of a weak function or variable, whose
       address may be null or another's */
    bool unknown_reference(ConstantAddress address) const;
    bool of_weak(ConstantAddress address) const;
    /* ... that is another name of one, alias("symbol") */
    bool of_alias(ConstantAddress address) const;
    /* ---- glvalues (object.cpp) ---- */
    /* the object or function a glvalue designates; `extend`: bound to a
       reference whose lifetime a temporary gets ([class.temporary]/6) */
    Evaluated locate(Expression glvalue, bool extend = false);
    Evaluated locate_name(Expression name);
    Evaluated locate_through_pointer(Expression access, bool extend);
    Evaluated locate_type_info(Expression e);
    Evaluated related_object(Expression access, ConstantAddress object,
                             uint64_t pointer, Class owner);
    Evaluated converted_member(Expression e, uint64_t pointer);
    Evaluated temporary(Expression materialize, bool extend);
    Evaluated base_to_derived(Expression at, ConstantAddress object, Type base,
                              Type derived);
    Evaluated derived_to_base(Expression at, ConstantAddress object,
                              Type derived, Type base);
    /* ... of an assignment, which makes the members of a union on the way
       to it active ([class.union]/6) */
    Evaluated locate_assigned(Expression glvalue);
    /* the bytes of an object that has them here */
    Optional<ConstantView> view(ConstantAddress at);
    bool is_unknown(ConstantAddress object) const;
    bool ready(ConstantAddress at, Expression why,
               ObjectAccess access = ObjectAccess::Read);
    [[gnu::cold]] Evaluated outside_lifetime(ConstantAddress at, Expression why,
                                             ObjectAccess access);
    bool fully_initialized(ConstantAddress place, Class c, Expression at);
    bool makes_active(ConstantAddress union_, Class c, DataMember member,
                      Expression at);
    Optional<uint16_t *> active_member(ConstantAddress union_, Class c);
    bool callable(Expression call, ConstantAddress object);
    Optional<Type> whole_type(ConstantAddress object);
    bool not_begun(Expression glvalue, ConstantAddress at) const;
    bool in_active_member(Expression glvalue, ConstantAddress at,
                          ObjectAccess access);
    Evaluated load(Expression glvalue, ConstantAddress from);
    /* the member subobject of the object at `object` */
    ConstantAddress member_place(ConstantAddress object,
                                 DataMember member) const;
    /* a union's member by its number, from 1 */
    static uint16_t union_position(Class c, Declaration member);
    bool active(const ConstantView &in, ConstantAddress place, Type type) const;
    /* the scalar of `type` at `from` */
    Evaluated local_value(Expression name);
    Evaluated load_scalar(Expression glvalue, ConstantAddress from, Type type,
                          Optional<DataMember> bit_field);
    Evaluated load_bytes(Expression at, const ConstantView &from,
                         ConstantAddress place, Type type,
                         Optional<DataMember> bit_field);
    bool store(Expression at, ConstantAddress to, Type type,
               ConstantValue stored,
               Optional<DataMember> bit_field = none_value);
    /* [class.ctor]/5: "const and volatile semantics ([dcl.type.cv]) are not
       applied on an object under construction", [class.dtor]/5: nor "under
       destruction" */
    bool under_construction(ConstantAddress at, Class c) const;
    bool in_const_part(ConstantAddress at, Type root, Type made) const;
    /* `to` may be modified (/5.16), by `at` */
    bool modifiable(Expression at, ConstantAddress to, uint32_t size = 1);
    /* [bit.cast]: the object at `place` given __builtin_bit_cast's value */
    bool bit_cast(ConstantAddress place, Expression e);
    bool no_source(Expression e);
    bool castable(Expression at, Type type, bool from);
    /* what an assignment, a vector's too, asks of its object, and the value
       it gives it */
    bool assignable(Expression e, ConstantAddress place);
    Evaluated assigned_value(Expression e, ConstantValue right,
                             ConstantAddress place, ConstantValue before);
    /* (`before`: the object's value until then) */
    Evaluated assign(Expression e, ConstantValue &before);
    /* ... of a target that may be one of two bit-fields: the object chosen,
       and `field` its bit-field, none when it is none */
    Evaluated locate_field(Expression glvalue, bool reads,
                           Optional<DataMember> &field);
    Evaluated assign_class(Expression e, Class c);
    /* a variable of constant value, its bits */
    Evaluated variable_value(Expression name, Variable variable);
    Evaluated kept_value(ConstantAddress place, Type type, Expression at,
                         Optional<DeclarationIndex> self);
    Evaluated constant_member(uint64_t bits, Expression at);
    Evaluated constant_address(uint64_t bits, Expression at,
                               Optional<DeclarationIndex> self,
                               ConstantAddress object, bool reference);

    /* ---- objects (class-object.cpp) ---- */
    /* a new object of `type` on the stack; one of a class with a virtual
       base class is none of a constant expression */
    static bool has_virtual_base(Type type);
    [[gnu::cold]] Evaluated virtual_base_object(Expression init);
    Evaluated make(Location at, Type type,
                   Optional<DeclarationIndex> name = none_value);
    bool initialize(ConstantAddress place, Type type, Expression init,
                    bool extend = false,
                    Optional<DataMember> bit_field = none_value);
    bool initialize_member(ConstantAddress object, DataMember member,
                           Expression init, bool extend);
    void seal(ConstantAddress object, Type type);
    bool aggregate(ConstantAddress place, Class c, Expression init,
                   bool extend);
    bool array_elements(ConstantAddress place, ArrayType array, Expression init,
                        bool extend);
    bool string_elements(ConstantAddress place, ArrayType array,
                         Expression literal);
    bool default_initialize(ConstantAddress place, Type type, Expression at);
    bool end_kept_temporaries(uint32_t mark, Expression at);
    bool default_members(ConstantAddress place, Class c,
                         Optional<Function> constructor, Expression at);
    bool initialize_members(ConstantAddress place, Class c,
                            Optional<Function> constructor, Expression at);
    bool zero_initialize(ConstantAddress place, Type type, Expression at);
    bool copy(ConstantAddress to, ConstantAddress from, Type type,
              Expression at);
    void activate(ConstantAddress union_, Class c, Declaration member);
    void set_virtual_tables(ConstantAddress place, Class c, Class most_derived,
                            uint32_t offset);
    bool destroy(ConstantAddress place, Type type, Expression at);
    /* no part of the object at `place` of the stack that ends with it has
       ended before */
    bool still_there(uint32_t place);
    bool part_destroyed(uint32_t object, Type type, uint32_t offset) const;
    static Optional<DeclarationIndex> class_index(Type type)
    {
        if (auto c = type.as_class())
            return c->index();
        return none_value;
    }
    uint64_t listed_bytes(Expression list) const;
    void destroyed_later(ConstantAddress object, Type type);
    /* the temporaries made since `mark` end with their full-expression */
    bool end_full_expression(uint32_t mark, Expression at);
    struct TemporaryRange {
        uint32_t first, end;
    };
    /* ... those of `range` no reference extends */
    bool end_temporaries(TemporaryRange range, Expression at);
    /* the temporaries of the array the next variable copies */
    Optional<TemporaryRange> copied_array;
    Flow leave(uint32_t mark, Flow flow);

    /* ---- allocation (allocation.cpp) ---- */
    Evaluated allocate(Expression e);
    bool begins_allocation(Function f) const;
    Optional<Evaluated> replaced_allocation(Expression e, Function f);
    Evaluated allocation_call(Expression e, Function f);
    Evaluated allocator_deallocate(Expression e, ConstantAddress at);
    Evaluated cast_storage(Expression e);
    bool alive(ConstantAddress at);
    Evaluated deallocate(Expression e);
    Optional<ConstantAddress> construction_place(Expression e,
                                                 ConstantAddress at, Type type);
    Evaluated end_lifetime(Expression e);
    Evaluated within_lifetime(Expression call);
    enum class LifetimeQuestion : uint8_t { Null, PastEnd, NotBegun };
    Evaluated no_lifetime(Expression call, LifetimeQuestion why);

    /* ---- complex values (complex.cpp) ---- */
    /* an operand's parts: `imag` none of a real one, whose type is `type` */
    struct ComplexOperand {
        Type type = Type::fundamental(FundamentalType::None);
        ConstantValue real;
        Optional<ConstantValue> imag;
    };
    ConstantAddress part_at(ConstantAddress complex, Type part,
                            uint32_t i) const;
    bool operand_parts(Expression at, Expression operand, ComplexOperand &out);
    bool store_parts(Expression at, ConstantAddress place, Type part,
                     ConstantValue real, ConstantValue imag);
    bool part_operation(Expression at, BinaryOperator op, Type part,
                        ConstantValue x, ConstantValue y, ConstantValue &out);
    bool complex_product(Expression e, Type part, const ComplexOperand &x,
                         const ComplexOperand &y, ConstantValue &real,
                         ConstantValue &imag);
    bool complex_binary(ConstantAddress place, Type part, Expression e);
    Evaluated complex_compare(Expression e);
    bool complex_parts(ConstantAddress place, Type type, Expression e,
                       bool &made);

    /* ---- vectors (vector.cpp) ---- */
    Evaluated lane(Expression at, ConstantAddress vector, VectorType type,
                   uint32_t i);
    bool store_lane(Expression at, ConstantAddress vector, VectorType type,
                    uint32_t i, ConstantValue stored);
    Evaluated object_value(Expression e);
    bool vector_lanes(ConstantAddress place, VectorType type, Expression e,
                      bool &made);
    bool vector_conversion(ConstantAddress place, VectorType type,
                           Expression e);
    bool vector_unary(ConstantAddress place, VectorType type, Expression e);
    bool vector_binary(ConstantAddress place, VectorType type, Expression e);
    bool vector_operation(ConstantAddress place, VectorType type, Expression e);
    Evaluated vector_scalar(Expression e);
    Optional<uint64_t> elementwise(VectorOperator op, Type element, uint64_t x,
                                   uint64_t y, uint64_t z) const;
    Evaluated elementwise_wide(Expression at, Type type, ConstantValue left,
                               ConstantValue right);
    Evaluated elementwise_floating(Expression at, Type element, uint64_t x,
                                   uint64_t y, uint64_t z);
    Evaluated elementwise(Expression at, Type element, uint64_t x, uint64_t y,
                          uint64_t z);
    Evaluated assign_vector(Expression e);
    Evaluated locate_lane(Expression e, bool extend);
    Optional<uint32_t> lane_index(Expression e, VectorType type);
    Evaluated packed_lane(Expression e);

    /* ---- calls (call.cpp, builtin.cpp) ---- */
    /* (a class result initializes the object `into`) */
    Evaluated call(Expression e, ConstantAddress into = {});
    Evaluated builtin_call(Expression call, BuiltinId builtin);
    struct ReadArray;
    ReadArray read_array(ConstantAddress from, Type type, bool bytes);
    Evaluated element_at(Expression at, const ReadArray &array, uint64_t i);
    Evaluated compared_elements(Expression call, bool strings, bool bounded,
                                bool bytes);
    /* strlen and wcslen; strchr and wcschr (through the terminating NUL);
       memchr and wmemchr, of a count */
    enum class Search : uint8_t { Length, String, Bytes, Elements };
    Evaluated searched(Expression call, Search search);
    [[gnu::cold]] Evaluated not_copied(Violation violation, Expression call,
                                       Type type);
    /* a pointer to `type` was converted to one to void */
    void note_void_pointer(ConstantAddress at, Type type);
    /* a pointer to void may be to an object of `type`: one to it was
       converted, or none is known to have been */
    bool may_be_to(ConstantAddress at, Type type) const;
    bool copies_whole(ConstantAddress at, Type type, uint64_t bytes);
    struct CopiedTypes {
        Type to, from;
    };
    CopiedTypes copied_types(ConstantAddress to, ConstantAddress from,
                             CopiedTypes pointed, Optional<uint64_t> bytes);
    Evaluated copied_bytes(Expression call, bool overlapping, bool counted);
    Optional<Evaluated> library_builtin(Expression call);
    Evaluated extremum(Expression call, VfoldOp op);
    Evaluated nan_of(Expression call);
    /* (builtin-pointers.cpp) */
    Optional<uint64_t> base_alignment(ConstantAddress at);
    Optional<uint64_t> asked_alignment(Expression argument);
    Evaluated aligned_pointer(Expression call, BuiltinId id);
    Evaluated assumed_aligned(Expression call);
    Evaluated overflowing(Expression call, BuiltinId id);
    Evaluated carried(Expression call, bool subtract);
    Evaluated arithmetic(Expression call, BuiltinId id);
    /* (object-size.cpp) */
    struct Extent;
    static Optional<Extent> base_extent(Optional<Extent> derived, Type from,
                                        Type to);
    Optional<Extent> extent_of(Expression glvalue);
    Optional<Extent> value_extent(ConstantAddress at, Type root, Type pointee);
    Optional<Extent> pointer_extent(Expression pointer);
    Evaluated object_size(Expression call);
    bool may_have_more(uint64_t bound) const;
    Evaluated bytes_left(Expression call, Expression pointer, uint64_t kind);
    /* __atomic_always_lock_free, __atomic_is_lock_free,
       __c11_atomic_is_lock_free */
    Evaluated lock_free_query(Expression call, BuiltinId id);
    Evaluated unknown_size(Expression call, Expression pointer, uint64_t kind);
    /* (builtin-arithmetic.cpp) */
    Optional<common::UInt128>
    arithmetic_builtin(Expression call, BuiltinId id,
                       CheckedSpan<const common::UInt128> operands,
                       CheckedSpan<const common::UInt128> floats) const;
    /* ... of a _BitInt wider than 128 bits */
    Evaluated big_arithmetic(Expression call, BuiltinId id);
    Evaluated signed_magnitude(Expression call, BuiltinId id);
    /* a call of `f` for the object `object`, with the arguments of
       `call` when it has them; `bound`: the parameters made already */
    Evaluated invoke(Expression call, Function f, ConstantAddress object,
                     ConstantAddress into, bool arguments,
                     Optional<uint32_t> bound = {});
    bool bind_parameters(Expression call, Function f);
    bool bind_parameter(Expression call, const Parameter &parameter,
                        Expression argument);
    Optional<Function> member_pointer_callee(Expression call,
                                             ConstantAddress &object);
    /* [class.virtual]/2: the final overrider of `f` for the object, which
       becomes that function's */
    Optional<Function> dynamic_overrider(Expression call, Function f,
                                         ConstantAddress &object);
    struct DynamicType {
        Class of;
        /* where in an object of it the one asked about is, and that
           object ([intro.object]/6: the most derived object) */
        uint64_t offset = 0;
        ConstantAddress whole;
    };
    Optional<DynamicType> dynamic_type(Expression at, ConstantAddress object);
    /* ---- run-time types (dynamic-cast.cpp) ---- */
    Evaluated cast_dynamically(Expression e);

    /* ---- statements (statement.cpp) ---- */
    Flow execute(Statement s);
    Flow block(Statement s);
    /* [ext:gnu_statement_expressions]: the value (of class type: the
       object `into`) */
    Evaluated statement_expression(Expression e, ConstantAddress into = {});
    Flow selection(Statement s);
    Flow iteration(Statement s);
    Flow switched(Statement s);
    Flow declare(Variable variable, Location at, bool initialize);
    Flow returned(Statement s);
    /* a condition's or another prvalue's value, a full-expression */
    Evaluated full(Expression prvalue);
    static Flow failed()
    {
        return {.jump = Jump::Failed};
    }

    bool fold_part(Expression e, Type type, uint64_t offset, StaticBytes &made);
    bool fold_value(Expression e, Type type, uint64_t offset,
                    StaticBytes &made);
    EvaluationResult fold_leaf(Expression e);
    /* the pointer whose address the word `e` holds, and what is added */
    struct HeldAddress {
        Expression pointer;
        int64_t added = 0;
    };
    Optional<HeldAddress> held_address(Expression e);
    /* [impl.clang]: a pointer may be a number (StaticData) */
    bool numbers() const
    {
        return purpose == EvaluationPurpose::StaticData;
    }
    ConstantAddress number_address(uint64_t number)
    {
        if (!number)
            return {};
        return ConstantAddress::of_number(memory.number_index(number));
    }
    /* the number a pointer to no object is */
    Optional<uint64_t> number_of(ConstantAddress at) const
    {
        if (at.is_null())
            return uint64_t{0};
        if (at.base() != Base::Null)
            return none_value;
        return memory.number_at(at.number() - 1);
    }
    bool folding() const
    {
        return purpose == EvaluationPurpose::Folding;
    }
    /* the casts [expr.const]/5.14 and /5.15 forbid are evaluated all the
       same */
    bool casts_addresses() const
    {
        return purpose != EvaluationPurpose::Language || reads_floating;
    }
    Context &context;
    ConstantMemory &memory;
    EvaluationPurpose purpose;
    bool leaves_questions = false;
    /* inside a variable's initializer, where a failed read may depend on
       which variable is being evaluated ([expr.const]/5.8): no marks */
    bool in_initializer = false;
    /* [expr.const]/5.18: what a new-expression allocated need not be
       deallocated (fold_integer) */
    bool may_leak = false;
    uint64_t visit_count = 0;
    uint32_t temporary_count = 0;
    EvaluationResult failure;
    OwnedArray<TracedCall> trace;
    OwnedArray<ConstantValue> trace_values;
    Frame frame;
    /* the active calls, and the calls and statements since the outermost */
    uint32_t depth = 0;
    uint32_t steps = 0;
    /* the types of the pointers converted to pointers to void, by their value,
       which is the same for an object and its first subobject */
    struct PointedType {
        Type type;
        Optional<uint32_t> before;
    };
    OwnedArray<PointedType> void_pointed;
    unordered_map<uint64_t, uint32_t> last_void_pointed;
    /* inside a __builtin_constant_p probe: the first object it may write */
    uint32_t probe_floor = 0;
    /* [expr.const]/11: the constexpr object whose constant destruction is
       evaluated, and the objects there were before that */
    struct Destroyed {
        uint64_t object = 0;
        uint32_t before = 0;
    };
    Optional<Destroyed> destroyed;
    /* whether `from`, an object as a constexpr variable's destruction finds
       it, has a value there: not a mutable subobject, nor a temporary of the
       initialization */
    Evaluated kept_until_destruction(Expression at, ConstantAddress from,
                                     Type type);
    /* [impl.clang]: a const variable of floating type is read (in what
       __builtin_constant_p probes and chooses) */
    bool reads_floating = false;
    /* [ext:gnu_attributes] [impl.clang]: ... of any type, in an enable_if's
       condition */
    bool reads_const = false;
    /* a condition whose parameters are bound to a call's arguments: a
       __builtin_constant_p in it asks of those */
    bool of_call = false;
    /* a definition's evaluation, and the first violation in it that does
       not depend on what is not known */
    bool defining = false;
    Optional<EvaluationResult> unconditional;
    /* ... and how many failures it went on after */
    uint32_t overlooked_count = 0;
    static constexpr uint32_t overlooked_limit = 1000;
    /* the objects whose constructor or destructor is active, the outermost
       first */
    struct UnderConstruction {
        ConstantAddress object;
        Class of;
    };
    OwnedArray<UnderConstruction> constructing;
    /* the member whose initializer is evaluated, of the object made
       innermost */
    struct Beginning {
        ConstantAddress object;
        Class of;
        DeclarationIndex member;
    };
    Optional<Beginning> beginning;
    /* where the variable is initialized whose initializer is asked for only
       now: what is initialized after it was not known there */
    Optional<Location> as_of;
    /* [impl.clang]: an address is folded to an integer, and back */
    bool folds_addresses = false;
    /* the unions a member of which is being initialized */
    OwnedArray<ConstantAddress> filling;
    /* [impl.clang]: what __builtin_constant_p speculates on is evaluated */
    bool probing = false;
    /* ... and the addresses folding has converted to integers: a number that
       is one of them is that address, not known as a number */
    OwnedArray<uint64_t> address_numbers;
    bool is_address_number(ConstantValue v, FundamentalType type) const;
    /* [allocator.members]: the value type of the std::allocator<T>::allocate
       or deallocate being evaluated, in its callees too */
    Optional<Type> allocating;
    /* [meta.const.eval]: in the initializer of an automatic variable that
       is not usable in constant expressions: evaluated when it runs */
    bool dynamic_initializer = false;
    Optional<Assignment> assigning;
    /* [class.copy.ctor]/14.1: the indexes of the elementwise loops around,
       the outermost first: what an ArrayElement reads */
    OwnedArray<uint32_t> element_indexes;
    Evaluated elementwise(Expression e);
    /* the bit-field the last assignment to a conditional chose */
    Optional<DataMember> chosen_field;
    /* [ext:gnu_conditional_omitted] the operand of the a ?: b being
       evaluated: its value, or the address of the object it designates */
    struct Common {
        Expression operand;
        Evaluated made;
    };
    Optional<Common> common;
    /* the array, of the subscript being evaluated, whose temporary a
       reference extends */
    Optional<Expression> extending;
    /* the common operand of `conditional`, if it has one, evaluated for
       the condition and the second operand to use; the caller restores
       `common` */
    Evaluated share_common(Expression conditional);
    Optional<Initializing> initializing;
    /* [impl.clang]: what a temporary that a reference extends is made in: a
       variable's initializer; an object in it written T{...}; a temporary
       extended itself, whatever is written in it */
    enum class ExtendedIn : uint8_t { Initializer, WrittenObject, Temporary };
    ExtendedIn extended_in = ExtendedIn::Initializer;
    /* as Lowering::constructing_from */
    Optional<Expression> constructing_from;
    /* the object an evaluated class prvalue is (evaluate_result) */
    Optional<uint32_t> result_object;
    /* -fconstexpr-depth, and -fconstexpr-steps: UINT32_MAX for no limit,
       which no count is above */
    uint32_t depth_limit;
    uint32_t step_limit;
};

} // namespace cplusplus::sema
