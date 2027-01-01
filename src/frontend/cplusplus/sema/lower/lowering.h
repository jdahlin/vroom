/*
 * lowering.h: sema's model to the code generator (doc/PLAN-sema.md,
 * "Lowering"): each entity a symbol of the back end, each function body
 * VIR built through codegen/gen.h.  Failed folds are cached on the model.
 */
#pragma once

#include "bit-field-units.h"
#include "microsoft-tables.h"
#include "vtable-layout.h"
#include "back-end.h"
#include "debug-information.h"
#include "visibility.h"

namespace cplusplus::sema
{

struct AtomicOperation;

/* (atomic-values.cpp) the unsigned integer of `size` bytes an instruction
   operates on */
codegen::gen::Scalar atomic_bits(uint32_t size);

class BuiltinCode;
/* the constant `value` of `scalar` */
codegen::gen::Value constant_value(codegen::gen::Scalar scalar, int64_t value,
                                   codegen::gen::FunctionBuilder &b);
/* a pointer to member function's type: an object of two words, or one */
bool points_to_member_function(Type type);
class SymbolName;
class TypeInfoName;
/* a type's value VIR has no scalar of, held as an object of 16 bytes, or
   (_Float16 and __bf16) of 2 */
enum class WideKind : uint8_t {
    None,
    Signed128,
    Unsigned128,
    X87,
    Binary128,
    Half,
    Bfloat,
    /* [ext:clang_bit_int]: a _BitInt of 65 to 128 bits */
    SignedBits,
    UnsignedBits,
    /* ... of more, as many words as its type has (big-integers.h) */
    Big,
};
inline bool is_int128(WideKind kind)
{
    return kind == WideKind::Signed128 || kind == WideKind::Unsigned128 ||
           kind == WideKind::SignedBits || kind == WideKind::UnsignedBits;
}
inline bool is_signed_wide(WideKind kind)
{
    return kind == WideKind::Signed128 || kind == WideKind::SignedBits;
}
inline bool is_big(WideKind kind)
{
    return kind == WideKind::Big;
}
/* ... a floating-point one (extended-floating.cpp) */
inline bool is_extended(WideKind kind)
{
    return kind == WideKind::X87 || kind == WideKind::Binary128;
}
/* ... _Float16 or __bf16 (half-values.cpp) */
inline bool is_half(WideKind kind)
{
    return kind == WideKind::Half || kind == WideKind::Bfloat;
}
/* the size, and the alignment, of the object */
/* whether `e` is an operator whose operands' excess precision it keeps */
bool excess_operation(Expression e);

/* the bits of what the destructor in a Microsoft table takes */
enum class DeletingFlag : uint8_t {
    Free = 1,
    Array = 2,
    /* freed by the global function, whatever the class declares */
    Global = 4,
};

inline uint32_t wide_bytes(WideKind kind)
{
    VCHECK(!is_big(kind));
    if (is_half(kind))
        return 2;
    return 16;
}
/* the alignment of what is `offset` past an address aligned to `align` */
inline uint32_t alignment_past(uint32_t align, uint64_t offset)
{
    if (!offset)
        return align;
    return static_cast<uint32_t>(
        std::min<uint64_t>(align, offset & (~offset + 1)));
}
/* the bytes of an object held in `s` */
inline uint32_t scalar_bytes(codegen::gen::Scalar s)
{
    return codegen::gen::scalar_size(s);
}
/* [class.default.ctor]/3: an object of `type` is default-initialized by
   nothing: a scalar, or (an array of) a class whose default constructor
   is trivial */
inline bool trivially_default_constructible(Type type)
{
    type = type.element_type();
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
          initialization(context, EvaluationPurpose::StaticObject),
          conditions(context, EvaluationPurpose::Language),
          visibilities(context, back_end.default_visibility(),
                       back_end.hides_inlines()),
          debug(context, back_end),
          types_alias_apart(back_end.strict_aliasing() &&
                            !context.has_may_alias())
    {
        if (!back_end.is_unoptimized()) {
            folding.leave_questions();
            conditions.leave_questions();
        }
    }
    uint64_t constant_visits() const
    {
        return folding.visits();
    }
    /* every entity of the translation unit's namespaces, in declaration
       order */
    void translation_unit(const char *main_path);

    /* an object of `type` is handled by its address: of class type, a
       vector, or a pointer to member function (two words) */
    bool held_in_memory(Type type) const;

  private:
    /* the target's word: the bytes of a pointer, and of size_t and
       ptrdiff_t (8, or wasm32's 4), and the scalar a ptrdiff_t is */
    uint32_t word_bytes() const;
    codegen::gen::Scalar word_scalar() const;
    /* the ptrdiff_t or size_t at `address`, as the 64 bits code computes
       with */
    codegen::gen::Value load_word(codegen::gen::Value address,
                                  codegen::gen::FunctionBuilder &b,
                                  bool is_volatile = false);
    /* ... given the low bits of `word` */
    void store_word(codegen::gen::Value address, codegen::gen::Value word,
                    codegen::gen::FunctionBuilder &b);
    /* `value` of size_t or ptrdiff_t as 64 bits; 64 bits as a size_t or
       ptrdiff_t (each itself where those are 64 bits) */
    static codegen::gen::Value from_word(codegen::gen::Value value,
                                         bool is_signed,
                                         codegen::gen::FunctionBuilder &b);
    codegen::gen::Value to_word(codegen::gen::Value value,
                                codegen::gen::FunctionBuilder &b) const;
    /* where a pointer is, at `address` */
    codegen::gen::Place pointer_place(codegen::gen::Value address) const;
    /* [basic.lval]/11: the alias tag of an access of an object of a scalar
       type, or of the one `glvalue` designates (aliasing.cpp) */
    codegen::gen::AliasTag alias_tag(Type type) const;
    codegen::gen::AliasTag alias_tag(Expression glvalue) const;
    /* [abi:member-pointers] (member-pointers.cpp) */
    struct MemberFunctionWords {
        /* ptr: a function's address, or this value */
        Optional<Symbol> function;
        int64_t pointer = 0;
        int64_t adjustment = 0;
    };
    bool marks_adjustment() const;
    /* the scalar a pointer to data member is, and its null value */
    codegen::gen::Scalar data_member_scalar() const;
    int64_t null_data_member(Type pointer) const;
    /* [dcl.init]/6.1: a scalar's zero-initialized value */
    int64_t zero_value(Type type) const;
    /* a pointer to member function of `type` has the adjustment's word */
    bool has_adjustment(Type type) const;
    codegen::gen::Value load_adjustment(Type type, codegen::gen::Value at,
                                        bool is_volatile,
                                        codegen::gen::FunctionBuilder &b);
    void store_adjustment(Type type, codegen::gen::Value at,
                          codegen::gen::Value adjustment,
                          codegen::gen::FunctionBuilder &b);
    int64_t data_member_offset(Type pointer, uint64_t value);
    MemberFunctionWords member_function_words(Type pointer, uint64_t value);
    Optional<uint64_t> member_value(Expression e);
    void member_function_pointer(Expression e, codegen::gen::Value at,
                                 codegen::gen::FunctionBuilder &b);
    void store_member_function(Type type, const MemberFunctionWords &words,
                               codegen::gen::Value at,
                               codegen::gen::FunctionBuilder &b);
    int64_t conversion_adjustment(Expression e);
    codegen::gen::Value converted_data_member(Expression e,
                                              codegen::gen::FunctionBuilder &b);
    codegen::gen::Value member_pointer_test(Expression pointer,
                                            codegen::gen::FunctionBuilder &b);
    codegen::gen::Value
    member_pointers_compared(Expression e, codegen::gen::FunctionBuilder &b);
    codegen::gen::Value
    member_through_pointer(Expression e, codegen::gen::FunctionBuilder &b);
    codegen::gen::Value
    member_function_callee(Expression access, codegen::gen::Value &object,
                           codegen::gen::FunctionBuilder &b);
    void null_data_members(Type type, uint64_t base,
                           OwnedArray<uint64_t> &out) const;
    void zero_initialize(Type type, uint64_t size, codegen::gen::Value at,
                         codegen::gen::FunctionBuilder &b);
    void zero_initialize_base(Class c, codegen::gen::Value at,
                              codegen::gen::FunctionBuilder &b);
    /* the null pointers to data members among the first `size` bytes of an
       object of `type`, which are not zeros */
    void null_members_store(Type type, uint64_t size, codegen::gen::Value at,
                            codegen::gen::FunctionBuilder &b);
    void zero_contents(Symbol symbol, Type type);
    void member_pointer_bytes(Type type, uint64_t value, ObjectData &data,
                              uint32_t offset);
    uint64_t kept_member_pointer(Type type, const uint8_t *bytes) const;
    /* [ext:gnu_asm_statements] (inline-assembly.cpp) */
    friend class AssemblyLowering;
    /* [ext:gnu_vector_size] (vectors.cpp) */
    friend class VectorLowering;
    friend class TwoWordBuiltin;
    friend class BigIntegerLowering;
    friend class ComplexLowering;
    friend class X86Builtins;
    friend class WasmBuiltins;
    /* the function whose code is made */
    Optional<Symbol> building;
    /* ... whose parameters' types are those its declaration writes, not
       made of a template's */
    bool parameters_as_written = false;
    bool vector_passed_as(VectorType vector, bool atomic, bool result,
                          codegen::gen::Passing &out) const;
    codegen::gen::Value assign_vector(Expression e,
                                      codegen::gen::FunctionBuilder &b);
    /* [abi:calls]: how an argument or a result of a type is passed: a
       scalar, or an object of class type as the target classifies it */
    struct Passed {
        bool aggregate = false;
        codegen::gen::Scalar scalar = codegen::gen::Scalar::I32;
        codegen::gen::Passing passing;
        /* [abi:non-trivial-parameters]: the address of an object the caller
           makes and destroys, a pointer to the signature */
        bool by_address = false;
        /* a floating-point scalar of a variadic function's on arm64 Windows:
           in a general register */
        bool as_integer = false;
    };
    /* arm64 Windows: p, passed to a variadic function (Microsoft, "ARM64 ABI
       conventions", addendum: variadic functions) */
    Passed passed_as_variadic(Passed p) const;
    static codegen::gen::Scalar piece_scalar(const Passed &p);
    codegen::gen::Value rounding_mode(codegen::gen::FunctionBuilder &b);
    codegen::gen::Value thread_pointer(Expression e,
                                       codegen::gen::FunctionBuilder &b);
    codegen::gen::Value cycle_counter(codegen::gen::FunctionBuilder &b);
    codegen::gen::Value register_read(const char *text, bool is_volatile,
                                      vir::Type type,
                                      codegen::gen::FunctionBuilder &b);
    bool register_name(StringUnits units, std::array<char, 80> &written,
                       size_t &size) const;
    codegen::gen::Value arm_crc32(Expression e,
                                  codegen::gen::FunctionBuilder &b);
    /* scalable-vectors.cpp: the objects of Arm's SVE types */
    void copy_scalable(Type type, codegen::gen::Value to,
                       codegen::gen::Value from,
                       codegen::gen::FunctionBuilder &b);
    static bool names_variable(Expression e);
    codegen::gen::Value scalable_operand(Expression e, bool unchanged,
                                         codegen::gen::FunctionBuilder &b);
    codegen::gen::Value sve_builtin(Expression e,
                                    codegen::gen::FunctionBuilder &b,
                                    Optional<codegen::gen::Value> into);
    codegen::gen::Value arm_builtin(Expression e,
                                    codegen::gen::FunctionBuilder &b);
    codegen::gen::Value cpu_builtin(Expression e,
                                    codegen::gen::FunctionBuilder &b);
    /* [impl.clang]: `e` calls a function of the x86 headers that is one
       instruction, emitted here */
    Optional<codegen::gen::Value>
    header_instruction(Expression e, codegen::gen::FunctionBuilder &b);
    /* an integer builtin with an operand or result of __int128, and its
       lowering (wide-builtins.cpp) */
    bool computes_in_two_words(Expression e);
    codegen::gen::Value two_word_builtin(Expression e,
                                         codegen::gen::FunctionBuilder &b,
                                         Optional<codegen::gen::Value> into);
    /* Context::destroyed_by_callee */
    bool destroyed_by_callee(Type type) const;
    /* ... which a call after the arguments made since `mark` does */
    void hand_over(uint32_t mark, codegen::gen::FunctionBuilder &b);
    codegen::gen::Value argument_object(Type type, const Passed &p,
                                        codegen::gen::FunctionBuilder &b);
    void pass_argument(Expression argument, Type type, const Passed &p,
                       OwnedArray<codegen::gen::Value> &arguments,
                       codegen::gen::FunctionBuilder &b);
    /* the target's rules for the function being lowered, which its vector
       registers are part of */
    codegen::gen::PassingRules passing_rules() const
    {
        codegen::gen::PassingRules rules = {.target = back_end.target(),
                                            .microsoft =
                                                back_end.microsoft_convention(),
                                            .vector_bytes = vectors.bytes};
        if (context.is_wasm()) {
            rules.binary128_align =
                context.fundamental_layout(FundamentalType::LongDouble)
                    ->alignment;
            rules.wasm_simd = vectors.is_wasm;
        }
        return rules;
    }
    bool passed_as(Type type, bool result, Passed &out) const;
    /* [abi:calls]: what a function takes, by the language: its result, the
       object pointer of a member function ([class.this]/1), what a
       constructor or destructor is told besides, the declared parameters,
       then a call's arguments through the ellipsis */
    struct CallShape {
        enum class Hidden : uint8_t {
            None,
            /* [abi:vtable-ctor-vtt]: a base object constructor's or
               destructor's VTT */
            Vtt,
            /* [impl.clang], Microsoft's ABI: whether a constructor's object
               is a complete one, whose virtual bases it makes (an int, after
               the parameters unless there is an ellipsis) */
            MostDerived,
            /* ... what a deleting destructor does (DeletingFlag, an
               unsigned int) */
            Flags,
        };
        struct Taken {
            Type type;
            /* [ext:gnu_attributes]: a pass_object_size parameter's code,
               which its size follows */
            uint8_t object_size = 0;
            bool unnamed = false;
        };
        Type returns = Type::fundamental(FundamentalType::Void);
        bool member = false;
        /* a constructor or destructor that returns its object's address */
        bool returns_object = false;
        Hidden hidden = Hidden::None;
        bool variadic = false;
        CallingConvention convention = CallingConvention::Standard;
        OwnedArray<Taken> parameters;

        void declare(ParameterList declared);
    };
    /* how much of a shape the target's classification describes */
    enum class Described : uint8_t {
        Whole,
        /* a parameter is not: `signature` ends with the object pointer and
           the VTT, enough for a definition that reads no other */
        WithoutParameters,
        /* the result is not */
        Nothing,
    };
    /* ... how it is called, the same for its definition, each call of it
       and its thunks: the signature VIR is given, and its groups of pieces
       in that order (an sret pointer is none, SPEC-vir.md 9.2) */
    struct AbiSignature {
        struct Group {
            Passed passed;
            /* of the pieces of all groups, its first */
            uint32_t first_piece = 0;
        };
        Described described = Described::Whole;
        bool has_result = false;
        /* Microsoft's ABI: the address for a class a member function
           returns, and on arm64 for one no register holds by the rules of
           C++ (returned_in_memory), is a parameter, after the object's, and
           is returned */
        bool result_is_parameter = false;
        /* its group */
        uint32_t result_group = 0;
        /* the group of the shape's hidden parameter */
        uint32_t hidden_group = 0;
        Passed result;
        OwnedArray<Group> groups;
        /* the group of each of the shape's parameters (its size's is the
           next) */
        OwnedArray<uint32_t> places;
        codegen::gen::Signature signature;

        void add(const Passed &passed, bool unnamed);
    };
    static constexpr uint32_t object_group = 0;
    static uint32_t piece_count(const Passed &p);
    void abi_signature(const CallShape &shape, AbiSignature &out) const;
    /* Apple's arm64 ABI ("C++ ABI: Constructors and destructors ... return
       this"): every one but a deleting destructor; Microsoft's: a
       constructor */
    bool structor_returns_object(bool destructor) const;
    bool returns_object(Function f) const;
    /* a definition's or thunk's incoming pieces, all groups', appended */
    static void incoming_pieces(const AbiSignature &abi,
                                OwnedArray<codegen::gen::Value> &out,
                                codegen::gen::FunctionBuilder &b);
    /* `argument` for the parameter `at` of `shape`, and its size */
    void pass_parameter(Expression argument, const CallShape &shape,
                        uint32_t at, const AbiSignature &abi,
                        OwnedArray<codegen::gen::Value> &arguments,
                        codegen::gen::FunctionBuilder &b);
    bool ignores_parameters(const CallShape &shape) const;
    /* [ext:clang_musttail]: why the frame cannot go before the call of
       `e` ("" when it can) */
    const char *no_tail_call(Expression e, bool non_throwing_callee,
                             const AbiSignature &abi, bool variadic);
    bool sysv_in_memory(Class c, uint64_t size) const;
    bool class_fields_of(Class c, uint64_t base,
                         OwnedArray<codegen::gen::Field> &out) const;
    bool fields_of(Type type, uint64_t base,
                   OwnedArray<codegen::gen::Field> &out) const;
    /* a frame object for an object of `type` (one with a layout) */
    /* the object of the local variable `v`, of the alignment it asks */
    codegen::gen::Value object_slot(Variable v,
                                    codegen::gen::FunctionBuilder &b);
    codegen::gen::Value temporary(Type type, codegen::gen::FunctionBuilder &b);
    /* a base class subobject under construction or destruction
       ([abi:mangling-special-ctor-dtor]: the base object variants): the
       VTT its constructor or destructor is given, when its class has
       virtual bases, or the delegating constructor's own answer to whether
       the object is a complete one (none: it is not) */
    struct BaseSubobject {
        Optional<codegen::gen::Value> vtt;
        Optional<codegen::gen::Value> most_derived;
    };
    /* [dcl.init] (initialization.cpp): the object of class or array type at
       `at` initialized by `initializer`, a prvalue of the type;
       `extended`: the temporaries bound to references in it live as long
       as it does ([class.temporary]/6); `base`: at `at` is not a complete
       object but a base class subobject; `overlapping`: it is a
       potentially-overlapping member, its tail padding another's too */
    bool stores_each_element(Type type, Expression initializer);
    void write_volatile(Type type, Expression initializer,
                        codegen::gen::Value at,
                        codegen::gen::FunctionBuilder &b);
    void initialize_object(Expression initializer, codegen::gen::Value at,
                           bool extended, codegen::gen::FunctionBuilder &b,
                           Optional<BaseSubobject> base = none_value,
                           bool overlapping = false);
    /* ... an object of any type */
    void initialize(Type type, Expression initializer, codegen::gen::Value at,
                    bool extended, codegen::gen::FunctionBuilder &b,
                    uint32_t alignment = 16, bool overlapping = false);
    void initialize_member(DataMember member, Expression initializer,
                           codegen::gen::Value at, bool extended,
                           codegen::gen::FunctionBuilder &b);
    void initialize_array(Expression aggregate, codegen::gen::Value at,
                          bool extended, codegen::gen::FunctionBuilder &b);
    void copy_array(Expression copy, codegen::gen::Value at,
                    codegen::gen::FunctionBuilder &b);
    codegen::gen::Value materialize(Expression e, bool extended,
                                    codegen::gen::FunctionBuilder &b);
    codegen::gen::Value extended_address(Expression e,
                                         codegen::gen::FunctionBuilder &b);
    void initialize_element(Type type, Expression initializer,
                            codegen::gen::Value at, uint64_t offset,
                            bool extended, codegen::gen::FunctionBuilder &b);
    void default_initialize(Type type, codegen::gen::Value at,
                            codegen::gen::FunctionBuilder &b);
    void destroy(Type type, codegen::gen::Value at,
                 codegen::gen::FunctionBuilder &b);
    /* [class.default.ctor]/3, [class.dtor]/8: an object of the type is
       default-initialized or destroyed by nothing */
    static bool trivially_destructible(Type type);
    bool is_zero_initializer(Expression e) const;
    static codegen::gen::Value
    element_address(codegen::gen::Value at, uint64_t offset,
                    codegen::gen::FunctionBuilder &b);
    struct ElementLoop {
        codegen::gen::Place offset;
        codegen::gen::Label test, end;
        uint64_t size = 0;
        bool reverse = false;
        codegen::gen::Value element;
        /* the element's offset in the array, inside the body */
        codegen::gen::Value position;
    };
    /* [class.copy.ctor]/14.1: the offsets of the elements the elementwise
       loops around are at, the outermost first: what an ArrayElement
       reads */
    OwnedArray<codegen::gen::Value> element_positions;
    /* [class.copy.assign]/12 (an Elementwise) */
    void append_pieces(codegen::gen::Value object, Type type, const Passed &p,
                       OwnedArray<codegen::gen::Value> &arguments,
                       codegen::gen::FunctionBuilder &b);
    void forward_argument(Expression argument, Type type, const Passed &p,
                          OwnedArray<codegen::gen::Value> &arguments,
                          codegen::gen::FunctionBuilder &b);
    void elementwise(Expression e, codegen::gen::FunctionBuilder &b);
    static ElementLoop begin_elements(codegen::gen::Value at, uint64_t first,
                                      uint64_t count, uint64_t size,
                                      bool reverse,
                                      codegen::gen::FunctionBuilder &b);
    static ElementLoop begin_element_bytes(codegen::gen::Value at,
                                           codegen::gen::Value first,
                                           codegen::gen::Value end,
                                           uint64_t size, bool reverse,
                                           codegen::gen::FunctionBuilder &b);
    static void end_elements(const ElementLoop &loop,
                             codegen::gen::FunctionBuilder &b);
    void scope(Scope region);
    void namespace_function(Function f);
    void hidden_friends(Class c);
    /* (two classes may befriend one) */
    IndexSet<DeclarationIndex> friends_defined;
    void aliases(Scope region);
    void alias(Declaration entity, const SymbolAttributes &asked);
    Optional<Symbol> symbol_of(Declaration entity);
    bool has_symbol(Declaration entity, std::string_view symbol);
    Optional<Declaration> definition_named(Scope region,
                                           std::string_view symbol);
    /* (`as`: a complete object constructor's or destructor's symbol, or that
       of the thunk `through`, whose body f's is too) */
    void function(Function f, Optional<Symbol> as = none_value,
                  Optional<Thunk> through = none_value);
    void naked_function(Function f, Statement body);
    void key_function_tables(Class c, Function f);
    /* [class.base.init]/13: the bases, then the members, of the object of
       class `c` at `at`, initialized by `constructor`'s mem-initializers
       or as default-initialization does; `complete`: its virtual bases
       too ([class.base.init]/13.1: "only for the constructor of the most
       derived class") */
    void initialize_subobjects(Class c, codegen::gen::Value at,
                               Optional<Function> constructor, bool complete,
                               codegen::gen::FunctionBuilder &b);
    void initialize_members(Class c, codegen::gen::Value at,
                            Optional<Function> constructor,
                            codegen::gen::FunctionBuilder &b);
    bool initialized_without_effects(Variable v);
    bool initialized_with_effects(Variable v);
    bool defined_elsewhere(Variable v);
    /* [impl.clang]: the imported unit has something to initialize, or one
       that it imports: its initializer is to be called */
    bool has_initializer(ModuleUnitNumber unit);
    bool has_initialized_objects(Scope region, ModuleUnitNumber unit);
    bool imports_initialized_units();
    void call_imported_initializers(codegen::gen::FunctionBuilder &b);
    /* those not made unless used, whose warnings were given */
    IndexSet<DeclarationIndex> warned_static_storage;
    bool constant_object(Variable v);
    bool destroyed_at_exit(Variable v);
    /* [impl.clang] -Wglobal-constructors, -Wexit-time-destructors: `v` is
       initialized (`dynamic`) or destroyed by code */
    void warn_static_storage(Variable v, bool dynamic);
    /* (constants.cpp) */
    /* (wide.cpp: the values held as 16-byte objects) */
    WideKind wide_kind(Type type) const;
    bool is_wide(Type type) const
    {
        return wide_kind(type) != WideKind::None;
    }
    /* an argument of a run-time helper: the object of `kind` at `value`,
       or the scalar */
    struct WideOperand {
        WideKind kind = WideKind::None;
        codegen::gen::Value value;
        codegen::gen::Scalar scalar = codegen::gen::Scalar::I64;
    };
    codegen::gen::Passing wide_passing(WideKind kind, bool result) const;
    codegen::gen::Value wide_word(codegen::gen::Value at, uint32_t i,
                                  bool is_volatile,
                                  codegen::gen::FunctionBuilder &b);
    void store_wide(codegen::gen::Value at, codegen::gen::Value low,
                    codegen::gen::Value high, bool is_volatile,
                    codegen::gen::FunctionBuilder &b);
    void store_wide_constant(codegen::gen::Value at, ConstantValue value,
                             Type type, codegen::gen::FunctionBuilder &b);
    codegen::gen::Value wide_address(Expression e,
                                     codegen::gen::FunctionBuilder &b);
    codegen::gen::Value helper_call(codegen::gen::Value callee,
                                    CheckedSpan<const WideOperand> given,
                                    codegen::gen::Signature &call_shape,
                                    Optional<codegen::gen::Scalar> scalar,
                                    Optional<WideKind> result,
                                    Optional<codegen::gen::Value> out,
                                    codegen::gen::FunctionBuilder &b);
    codegen::gen::Value wide_call(codegen::gen::Runtime helper,
                                  CheckedSpan<const WideOperand> given,
                                  codegen::gen::Scalar scalar,
                                  codegen::gen::FunctionBuilder &b);
    void wide_result(codegen::gen::Runtime helper,
                     CheckedSpan<const WideOperand> given,
                     codegen::gen::Value out, WideKind kind,
                     codegen::gen::FunctionBuilder &b);
    void wide_from_scalar(codegen::gen::Value value, codegen::gen::Scalar from,
                          codegen::gen::Value at, WideKind to,
                          codegen::gen::FunctionBuilder &b);
    codegen::gen::Value wide_to_scalar(codegen::gen::Value from, WideKind kind,
                                       codegen::gen::Scalar to,
                                       codegen::gen::FunctionBuilder &b);
    codegen::gen::Value wide_to_scalar(codegen::gen::Value from, Type type,
                                       codegen::gen::Scalar to,
                                       codegen::gen::FunctionBuilder &b);
    void wide_convert(codegen::gen::Value out, WideKind to,
                      codegen::gen::Value x, WideKind from,
                      codegen::gen::FunctionBuilder &b);
    void wide_operation(Expression at, BinaryOperator op, bool is_signed,
                        codegen::gen::Value out, codegen::gen::Value x,
                        codegen::gen::Value y, WideKind kind,
                        codegen::gen::FunctionBuilder &b);
    void wide_shift(codegen::gen::Value out, bool left, bool is_signed,
                    codegen::gen::Value x, codegen::gen::Value count,
                    codegen::gen::FunctionBuilder &b);
    void wide_binary(Expression e, codegen::gen::Value out,
                     codegen::gen::FunctionBuilder &b);
    codegen::gen::Value wide_compare(codegen::gen::Compare c,
                                     codegen::gen::Value x,
                                     codegen::gen::Value y, Type operands,
                                     codegen::gen::FunctionBuilder &b);
    bool wide_value(Expression e, codegen::gen::Value at,
                    codegen::gen::FunctionBuilder &b);
    codegen::gen::Value assign_complex(Expression e,
                                       codegen::gen::FunctionBuilder &b);
    codegen::gen::Value assign_wide(Expression e,
                                    codegen::gen::FunctionBuilder &b);
    /* (extended-floating.cpp: x87's long double and binary128) */
    codegen::gen::Value x87_power_of_two(uint32_t bits,
                                         codegen::gen::FunctionBuilder &b);
    void float_from_scalar(codegen::gen::Value value, codegen::gen::Scalar from,
                           codegen::gen::Value at, WideKind to,
                           codegen::gen::FunctionBuilder &b);
    codegen::gen::Value float_to_scalar(codegen::gen::Value from, WideKind kind,
                                        codegen::gen::Scalar to,
                                        codegen::gen::FunctionBuilder &b);
    codegen::gen::Value float_truth(codegen::gen::Value x, WideKind kind,
                                    codegen::gen::FunctionBuilder &b);
    void float_convert(codegen::gen::Value out, WideKind to,
                       codegen::gen::Value x, WideKind from,
                       codegen::gen::FunctionBuilder &b);
    void float_arithmetic(BinaryOperator op, WideKind kind,
                          codegen::gen::Value out, codegen::gen::Value x,
                          codegen::gen::Value y,
                          codegen::gen::FunctionBuilder &b);
    void float_binary(Expression e, codegen::gen::Value out,
                      codegen::gen::FunctionBuilder &b);
    void float_negate(codegen::gen::Value out, codegen::gen::Value x,
                      WideKind kind, codegen::gen::FunctionBuilder &b);
    codegen::gen::Value float_class(codegen::gen::Value x, WideKind kind,
                                    codegen::gen::FunctionBuilder &b);
    void float_copy_sign(codegen::gen::Value out, codegen::gen::Value x,
                         Optional<codegen::gen::Value> sign, WideKind kind,
                         codegen::gen::FunctionBuilder &b);
    Optional<codegen::gen::Value>
    float_builtin(Expression e, codegen::gen::FunctionBuilder &b,
                  Optional<codegen::gen::Value> into);
    codegen::gen::Value power_of_integer(Expression e,
                                         codegen::gen::FunctionBuilder &b,
                                         Optional<codegen::gen::Value> into);
    codegen::gen::Value wide_nan(Expression e, codegen::gen::Value text,
                                 codegen::gen::FunctionBuilder &b,
                                 Optional<codegen::gen::Value> into);
    /* (half-values.cpp) */
    bool excess_precision(WideKind kind);
    bool keeps_excess(Expression e);
    codegen::gen::Value half_bits(codegen::gen::Value at, bool is_volatile,
                                  codegen::gen::FunctionBuilder &b);
    void store_half_bits(codegen::gen::Value at, codegen::gen::Value bits,
                         bool is_volatile, codegen::gen::FunctionBuilder &b);
    codegen::gen::Value half_to_float(codegen::gen::Value at, WideKind kind,
                                      codegen::gen::Scalar to,
                                      codegen::gen::FunctionBuilder &b);
    void half_from_float(codegen::gen::Value out, WideKind kind,
                         codegen::gen::Value value, codegen::gen::Scalar from,
                         codegen::gen::FunctionBuilder &b);
    void half_from_integer(codegen::gen::Value out, WideKind kind,
                           codegen::gen::Value value, codegen::gen::Scalar from,
                           codegen::gen::FunctionBuilder &b);
    void half_convert(codegen::gen::Value out, WideKind to,
                      codegen::gen::Value x, WideKind from,
                      codegen::gen::FunctionBuilder &b);
    codegen::gen::Value half_operand(Expression e,
                                     codegen::gen::FunctionBuilder &b);
    codegen::gen::Value half_arithmetic(Expression e,
                                        codegen::gen::FunctionBuilder &b);
    void half_negate(Expression e, codegen::gen::Value out,
                     codegen::gen::FunctionBuilder &b);
    codegen::gen::Value half_compare(codegen::gen::Compare c,
                                     codegen::gen::Value x,
                                     codegen::gen::Value y, WideKind kind,
                                     codegen::gen::FunctionBuilder &b);
    codegen::gen::Value half_truth(codegen::gen::Value x,
                                   codegen::gen::FunctionBuilder &b);
    codegen::gen::Value float_compare(codegen::gen::Compare c,
                                      codegen::gen::Value x,
                                      codegen::gen::Value y, WideKind kind,
                                      codegen::gen::FunctionBuilder &b);
    bool relocate(const StaticBytes &made,
                  OwnedArray<StoredAddress> &addresses);
    void initialize_base(Class of, Class base, codegen::gen::Value at,
                         const BaseSubobject &subobject,
                         Optional<Function> constructor, bool direct,
                         codegen::gen::FunctionBuilder &b);
    /* what the constructor or destructor of `c` being lowered gives its
       base class subobject of class `base` at `offset` */
    BaseSubobject base_subobject(Class c, Class base, uint64_t offset,
                                 codegen::gen::FunctionBuilder &b);
    void variable(Variable v);
    void statement(Statement s, codegen::gen::FunctionBuilder &b);
    void return_statement(Statement s, codegen::gen::FunctionBuilder &b);
    /* [ext:clang_musttail] (musttail.cpp): a return whose call is a jump,
       and what stops one */
    void tail_return(Statement s, codegen::gen::FunctionBuilder &b);
    void refuse_tail(Location at, const char *what);
    bool nothing_to_destroy() const;
    void substatement(Statement s, codegen::gen::FunctionBuilder &b);
    /* [ext:clang_bit_int]: the width of a _BitInt whose holder has more
       bits than it: what is made of its type is extended from them */
    Optional<uint32_t> padded_width(Type type) const;
    codegen::gen::Value extended(Type type, codegen::gen::Value value,
                                 codegen::gen::FunctionBuilder &b);
    codegen::gen::Value extended(Type type, uint32_t width,
                                 codegen::gen::Value value,
                                 codegen::gen::FunctionBuilder &b);
    void extend_object(Type type, codegen::gen::Value at,
                       codegen::gen::FunctionBuilder &b);
    codegen::gen::Value unextended(Expression e,
                                   codegen::gen::FunctionBuilder &b);
    codegen::gen::Value loaded(Expression e, codegen::gen::FunctionBuilder &b);
    codegen::gen::Value converted(Expression e,
                                  codegen::gen::FunctionBuilder &b);
    codegen::gen::Value not_lowered(Expression e,
                                    codegen::gen::FunctionBuilder &b);
    void initialize_unextended(Expression initializer, codegen::gen::Value at,
                               bool extended, codegen::gen::FunctionBuilder &b,
                               Optional<BaseSubobject> base, bool overlapping);
    codegen::gen::Value expression(Expression e,
                                   codegen::gen::FunctionBuilder &b);
    void sized_parameter(Variable of, uint8_t object_size,
                         codegen::gen::Value size,
                         codegen::gen::FunctionBuilder &b);
    Optional<codegen::gen::Value> passed_size(Expression pointer, uint64_t kind,
                                              codegen::gen::FunctionBuilder &b);
    codegen::gen::Value object_size_argument(Expression argument,
                                             uint8_t object_size,
                                             codegen::gen::FunctionBuilder &b);
    void parameter_slots(Function f, const AbiSignature &abi,
                         const OwnedArray<codegen::gen::Value> &incoming,
                         codegen::gen::FunctionBuilder &b);
    /* [class.default.ctor]/4: the implicit default constructor of a class
       with default member initializers, run on the object at `at` */
    void default_initialize(Class c, codegen::gen::Value at,
                            codegen::gen::FunctionBuilder &b,
                            Optional<BaseSubobject> base = none_value);
    bool zeroed_first(Variable v) const;
    codegen::gen::Value zeroed_allocation(codegen::gen::Value bytes,
                                          codegen::gen::FunctionBuilder &b);
    void local_variable(Variable v, codegen::gen::FunctionBuilder &b);
    void automatic_variable(Variable v, codegen::gen::FunctionBuilder &b);
    codegen::gen::Value variable_object(Variable v,
                                        codegen::gen::FunctionBuilder &b);
    void variable_length_array(Variable v, codegen::gen::FunctionBuilder &b);
    void variable_bound(Expression e, codegen::gen::FunctionBuilder &b);
    codegen::gen::Value object_bytes(Location at, Type type,
                                     codegen::gen::FunctionBuilder &b);
    void construct_elements(Location where, Type type,
                            Optional<Expression> each, codegen::gen::Value at,
                            codegen::gen::FunctionBuilder &b);
    void parameter_bounds(Function f, codegen::gen::FunctionBuilder &b);
    codegen::gen::Value local_slot(Variable v, codegen::gen::Scalar scalar,
                                   codegen::gen::FunctionBuilder &b);
    static uint32_t alignment_in(DataMember member, uint32_t wanted);
    uint32_t alignment_of(Expression e, uint32_t wanted) const;
    uint32_t access_alignment(Expression e, codegen::gen::Scalar scalar) const;
    uint32_t pointee_alignment(Expression e, uint32_t wanted) const;
    void aligned_object(DataMember member);
    codegen::gen::Value address(Expression e, codegen::gen::FunctionBuilder &b);
    Symbol string_symbol(Expression literal);
    /* constant initialization (constants.cpp) */
    /* by a kept constant's number: the static objects of temporaries, and
       the read-only copies of the constants functions copy */
    OwnedArray<Optional<Symbol>> kept_objects, copied_objects;
    uint32_t merged_constants = 0;
    /* the copies made, which names each: the order in which code needed
       them, not the analysis' number of the object (that one depends on
       when a template's specialization was defined) */
    uint32_t copied_count = 0;
    /* the name of the variable being initialized, which names the
       temporaries it extends, and how many it has named */
    Optional<const OwnedBuffer &> naming;
    /* a vague object's temporaries are vague, too; others are the unit's */
    ObjectLinkage naming_linkage = ObjectLinkage::Internal;
    uint32_t naming_count = 0;
    enum class StaticInitialization : uint8_t { Refused, Constant, Dynamic };
    StaticInitialization static_object(Variable v, const OwnedBuffer &name,
                                       ObjectLinkage linkage);
    StaticInitialization flexible_object(Variable v, const OwnedBuffer &name,
                                         ObjectLayout layout,
                                         ObjectLinkage linkage,
                                         Expression initializer);
    bool has_mutable_member(Type type) const;
    /* the arrays in an object of the type, as -fstack-protector asks */
    uint32_t slot_holds(Type type) const;
    uint32_t arrays_held(Type type, bool is_member) const;
    void contents(Symbol symbol, ConstantView kept, Location at);
    Optional<Symbol> designated_symbol(ConstantAddress address, Location at);
    Optional<Symbol> temporary_symbol(uint32_t block, Location at);
    void constant_local(Variable v, codegen::gen::FunctionBuilder &b);
    void store_constant(Variable v, codegen::gen::Value at,
                        codegen::gen::FunctionBuilder &b);
    bool is_object_constant(Type type);
    bool is_kept_constant(Type type);
    codegen::gen::Value uncaptured_constant(Variable v,
                                            codegen::gen::FunctionBuilder &b);
    codegen::gen::Value address_value(uint64_t bits, Location at,
                                      codegen::gen::FunctionBuilder &b);
    Symbol constant_object(uint32_t block, uint32_t alignment, Location at);
    Optional<Symbol> merged_constant(Type type, Expression initializer);
    bool is_mergeable(Type type);
    bool merged_local(Variable v);
    void copy_constant(uint32_t block, codegen::gen::Value to, Location at,
                       codegen::gen::FunctionBuilder &b, uint64_t size);
    codegen::gen::Value variable_address(Variable v, Location at,
                                         codegen::gen::FunctionBuilder &b);
    codegen::gen::Value initial_value(Type type, Expression initializer,
                                      codegen::gen::FunctionBuilder &b);
    Optional<int64_t> constant(Expression e);
    /* ... which calls of constexpr functions may give */
    Optional<int64_t> initializer_constant(Expression e);
    /* `e` is a constant pointer to a function */
    bool designates_function(Expression e);
    Optional<int64_t> modelled_value(Expression e,
                                     const EvaluationResult &result);
    int64_t held_value(Type type, uint64_t value);
    uint64_t word_of(Type type, ConstantValue value) const;
    bool in_one_word(Type type, const EvaluationResult &result) const;
    codegen::gen::Value binary(Expression e, codegen::gen::FunctionBuilder &b);
    codegen::gen::Value binary(Expression e,
                               Optional<codegen::gen::Value> known_left,
                               codegen::gen::FunctionBuilder &b);
    bool continues_chain(Expression e);
    bool may_contract(Expression e);
    static bool may_be_product(Expression e);
    codegen::gen::Value three_way(Expression e,
                                  codegen::gen::FunctionBuilder &b);
    codegen::gen::Value pointer_binary(Expression e,
                                       Optional<codegen::gen::Value> known_left,
                                       codegen::gen::FunctionBuilder &b);
    codegen::gen::Value unary(Expression e, codegen::gen::FunctionBuilder &b);
    /* [expr.log.and], [expr.log.or]: the right operand evaluated only
       when the left does not decide */
    codegen::gen::Value logical(Expression e, codegen::gen::FunctionBuilder &b,
                                bool only_tested = false);
    struct PendingLogical {
        Expression operation;
        codegen::gen::Place result;
    };
    codegen::gen::Place logical_result(codegen::gen::FunctionBuilder &b);
    bool leaves_right_out(Expression e);
    codegen::gen::Value innermost_logical(Expression e,
                                          codegen::gen::FunctionBuilder &b,
                                          bool only_tested);
    codegen::gen::Value logical_joined(PendingLogical pending,
                                       codegen::gen::Value left,
                                       codegen::gen::FunctionBuilder &b);
    /* what is folded (folded-conditions.cpp) */
    /* the const variables initialized with data whose value is no constant
       expression's */
    struct LateConstant {
        Variable of;
        int64_t value = 0;
    };
    OwnedArray<LateConstant> late_constants;
    codegen::gen::Value no_value(Type type, codegen::gen::FunctionBuilder &b);
    Optional<int64_t> decided(Expression condition);
    codegen::gen::Value tested(Expression condition,
                               codegen::gen::FunctionBuilder &b);
    void address_named(uint64_t address);
    void variable_named(Variable v);
    void object_named(Expression glvalue);
    void objects_named(Expression folded);
    /* [expr.cond]/1: the chosen operand's value, or of a glvalue its
       address; discarded: evaluated for its effects alone */
    /* [conv.lval]/3.4: the object `glvalue` designates, read */
    codegen::gen::Value read(Expression glvalue, codegen::gen::Scalar scalar,
                             codegen::gen::FunctionBuilder &b);
    /* what is computed of a conditional's chosen operand */
    enum class Chosen : uint8_t { Value, Address, Read };
    codegen::gen::Value conditional(Expression e, Chosen what,
                                    codegen::gen::FunctionBuilder &b);
    Optional<Expression> chosen_operand(Expression e);

  public:
    /* (atomic-values.cpp) an atomic object: its bytes, and whether an
       instruction operates on them */
    struct AtomicAccess {
        codegen::gen::Value address;
        uint64_t size = 4;
        uint32_t align = 4;
        bool lock_free = true;
        bool is_volatile = false;
        /* [impl.clang]: a builtin's, which calls libatomic's functions of
           the object's size; a written access calls the generic ones */
        bool sized = false;
        codegen::gen::MemoryOrder order =
            codegen::gen::MemoryOrder::SequentiallyConsistent;
    };
    /* an atomic builtin's load or store with the memory order that its
       argument `written`, of value `order`, names */
    void atomic_load_ordered(AtomicAccess object, codegen::gen::Value to,
                             Expression written, codegen::gen::Value order,
                             codegen::gen::FunctionBuilder &b);
    void atomic_store_ordered(AtomicAccess object, codegen::gen::Value from,
                              Expression written, codegen::gen::Value order,
                              codegen::gen::FunctionBuilder &b);

  private:
    Optional<codegen::gen::Value>
    atomic_wide_delta(Expression e, codegen::gen::Value right,
                      const AtomicAccess &object,
                      codegen::gen::FunctionBuilder &b);
    /* `known`: the address's alignment where more, or less, than the
       type's is known of it */
    AtomicAccess atomic_access(Type atomic, codegen::gen::Value address,
                               Optional<uint32_t> known = none_value) const;
    codegen::gen::Value atomic_slot(const AtomicAccess &object,
                                    codegen::gen::FunctionBuilder &b);
    codegen::gen::Value atomic_sixteen(const char *name,
                                       CheckedSpan<const WideOperand> given,
                                       Optional<codegen::gen::Value> out,
                                       Optional<codegen::gen::Scalar> result,
                                       codegen::gen::FunctionBuilder &b);
    static WideOperand sixteen_bytes(codegen::gen::Value at);
    static WideOperand memory_order(codegen::gen::FunctionBuilder &b);
    void atomic_combined_floating(const AtomicOperation &operation,
                                  WideKind kind, codegen::gen::Value old,
                                  codegen::gen::Value operand,
                                  codegen::gen::Value made,
                                  codegen::gen::FunctionBuilder &b);
    void atomic_load_into(const AtomicAccess &object, codegen::gen::Value to,
                          codegen::gen::FunctionBuilder &b);
    void atomic_store_from(const AtomicAccess &object, codegen::gen::Value from,
                           codegen::gen::FunctionBuilder &b);
    /* whether the object held `expected`'s bytes and now holds `desired`'s;
       what it held is left in `expected` */
    codegen::gen::Value atomic_compare_exchange_from(
        const AtomicAccess &object, codegen::gen::Value expected,
        codegen::gen::Value desired, codegen::gen::FunctionBuilder &b);
    codegen::gen::Value atomic_read(Type atomic, codegen::gen::Value address,
                                    codegen::gen::Scalar scalar,
                                    codegen::gen::FunctionBuilder &b);
    codegen::gen::Value read_atomic(Expression glvalue,
                                    codegen::gen::Scalar scalar,
                                    codegen::gen::FunctionBuilder &b);
    Optional<codegen::gen::Value>
    atomic_delta(Expression e, codegen::gen::Value right,
                 const AtomicAccess &object, codegen::gen::FunctionBuilder &b);
    codegen::gen::Value atomic_assign(Expression e, codegen::gen::Value &stored,
                                      codegen::gen::FunctionBuilder &b);
    void discarded_conditional(Expression e, codegen::gen::FunctionBuilder &b);
    /* the two paths of a conditional, for its operands in turn */
    struct ConditionalPaths {
        codegen::gen::Label if_true, if_false, first_end, joined;
        uint32_t mark = 0, second_mark = 0;
    };
    void initialize_conditional(Expression e, codegen::gen::Value at,
                                bool extended, codegen::gen::FunctionBuilder &b,
                                Optional<BaseSubobject> base, bool overlapping);
    ConditionalPaths begin_conditional(Expression e,
                                       codegen::gen::FunctionBuilder &b);
    Expression conditional_arm(Expression e, ConditionalPaths &paths,
                               bool first, codegen::gen::FunctionBuilder &b);
    void end_conditional_arm(const ConditionalPaths &paths, bool first,
                             codegen::gen::FunctionBuilder &b);
    bool flag_conditional_temporaries(uint32_t mark,
                                      codegen::gen::FunctionBuilder &b);
    void clear_conditional_flags(uint32_t mark, uint32_t end,
                                 codegen::gen::FunctionBuilder &b);
    codegen::gen::Value assign(Expression e, codegen::gen::FunctionBuilder &b);
    /* [class.bit]: the value of `field`, whose unit is at `unit`, and its
       assignment */
    codegen::gen::Value
    packed_bit_field_value(DataMember field, codegen::gen::Value at,
                           bool is_volatile, codegen::gen::FunctionBuilder &b);
    /* `width` bits, 64 at most, from bit `shift` below 8 of an address */
    struct BitSpan {
        uint32_t shift = 0;
        uint32_t width = 0;
        bool is_signed = false;
    };
    codegen::gen::Value bits_value(codegen::gen::Value at, BitSpan bits,
                                   bool is_volatile,
                                   codegen::gen::FunctionBuilder &b);
    void store_bits(codegen::gen::Value at, BitSpan bits,
                    codegen::gen::Value value, bool is_volatile,
                    codegen::gen::FunctionBuilder &b);
    /* a bit-field of an integer of several words: its value in the object
       at `out`, and the object at `from` stored in it */
    bool wide_constant_read(Expression e, codegen::gen::Value at,
                            codegen::gen::FunctionBuilder &b);
    void load_wide_bit_field(DataMember field, codegen::gen::Value at,
                             bool is_volatile, codegen::gen::Value out,
                             codegen::gen::FunctionBuilder &b);
    void store_wide_bit_field(DataMember field, codegen::gen::Value at,
                              codegen::gen::Value from, bool is_volatile,
                              codegen::gen::FunctionBuilder &b);
    void store_packed_bit_field(DataMember field, codegen::gen::Value at,
                                codegen::gen::Value value, bool is_volatile,
                                codegen::gen::FunctionBuilder &b);
    BitFieldUnit bit_field_unit(DataMember field);
    codegen::gen::Place bit_field_place(DataMember field,
                                        codegen::gen::Value unit,
                                        bool is_volatile,
                                        codegen::gen::FunctionBuilder &b);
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
    codegen::gen::Value os_log(Expression e, codegen::gen::FunctionBuilder &b);
    bool counts_zero_itself(Expression e);
    codegen::gen::Value builtin_call(Expression e,
                                     codegen::gen::FunctionBuilder &b,
                                     Optional<codegen::gen::Value> into);
    codegen::gen::Value lock_free_query(Expression e,
                                        codegen::gen::FunctionBuilder &b);
    codegen::gen::Value variadic_argument(Expression e,
                                          codegen::gen::FunctionBuilder &b,
                                          Optional<codegen::gen::Value> into);
    /* (atomic-operations.cpp) */
    codegen::gen::Value atomic_call(Expression e,
                                    codegen::gen::FunctionBuilder &b,
                                    Optional<codegen::gen::Value> into);
    codegen::gen::Value atomic_combined(const AtomicOperation &operation,
                                        codegen::gen::Value old,
                                        codegen::gen::Value operand,
                                        codegen::gen::Scalar held,
                                        codegen::gen::FunctionBuilder &b);
    codegen::gen::Value atomic_fetch(const AtomicOperation &operation,
                                     const AtomicAccess &access, Type value,
                                     codegen::gen::Value operand,
                                     codegen::gen::Scalar passed,
                                     Optional<codegen::gen::Value> into,
                                     codegen::gen::FunctionBuilder &b);
    void atomic_combined_wide(const AtomicOperation &operation,
                              codegen::gen::Value old,
                              codegen::gen::Value operand,
                              codegen::gen::Value made, bool is_signed,
                              codegen::gen::FunctionBuilder &b);
    codegen::gen::Value atomic_fetch_wide(const AtomicOperation &operation,
                                          const AtomicAccess &access,
                                          Type value,
                                          codegen::gen::Value operand,
                                          Optional<codegen::gen::Value> into,
                                          codegen::gen::FunctionBuilder &b);
    codegen::gen::Value atomic_operand_slot(const AtomicAccess &access,
                                            Expression argument,
                                            codegen::gen::Value given,
                                            codegen::gen::FunctionBuilder &b);
    void atomic_exchange_from(const AtomicAccess &access,
                              codegen::gen::Value from, codegen::gen::Value to,
                              codegen::gen::FunctionBuilder &b);
    codegen::gen::Value atomic_exchange_expected(
        const AtomicAccess &access, Type value, codegen::gen::Value expected,
        codegen::gen::Value desired, codegen::gen::FunctionBuilder &b);
    codegen::gen::Value atomic_result(Type value, codegen::gen::Value from,
                                      uint32_t align,
                                      Optional<codegen::gen::Value> into,
                                      codegen::gen::FunctionBuilder &b);
    codegen::gen::Value nan(Expression e, codegen::gen::Value text,
                            codegen::gen::FunctionBuilder &b);
    bool clear_padding(Type type, codegen::gen::Value at,
                       codegen::gen::FunctionBuilder &b);
    codegen::gen::Value
    coroutine_builtin(Expression e, BuiltinId which,
                      const ScratchFrame<codegen::gen::Value> &arguments,
                      codegen::gen::FunctionBuilder &b);
    codegen::gen::Value callee_of(Expression e, Optional<Function> named,
                                  bool complete,
                                  Optional<codegen::gen::Value> &object_pointer,
                                  codegen::gen::FunctionBuilder &b);
    codegen::gen::Value call(Expression e, codegen::gen::FunctionBuilder &b,
                             Optional<codegen::gen::Value> into = none_value,
                             Optional<BaseSubobject> base = none_value);
    static bool unit_local(Declaration entity, const SymbolName &name);
    Symbol function_symbol(Function f);
    /* WebAssembly: `made` is `f`'s symbol (a destructor's variant: the
       complete or deleting one), not defined here: its type, for where its
       address alone is used (BackEnd::signature_note) */
    void note_signature(Function f, Symbol made, bool variant = false);
    void note_destructor_signature(Symbol made, bool deleting);
    /* another symbol `name` for a variant of `f` (or, none, of an
       implicitly-defined member), linked as `f` is; `emitted`: its body is
       this unit's to make */
    Symbol variant_symbol(Optional<Function> f, bool local,
                          const OwnedBuffer &name, bool &emitted);
    /* [abi:mangling-special-ctor-dtor]: the constructor `f` called for a
       complete object, or for a base class subobject: one function when
       its class has no virtual bases */
    Symbol constructor_symbol(Function f, bool complete);
    bool complete_variant_elsewhere(Function f);
    bool inlined_from_elsewhere(Function f) const;
    void refuse_condition_alone(Function f, const OwnedBuffer &name);
    /* a function with an enable_if condition has a symbol */
    bool conditions_used = false;
    Symbol complete_constructor(Function f);
    Symbol complete_destructor(Class c);
    /* [ext:gnu_attributes]: what is asked of a function's or variable's
       symbol, by its template too; done to the symbol made for it */
    SymbolAttributes asked_of(Declaration entity) const;
    bool asks_inlining(Function f) const;
    std::string_view spelled(Optional<Name> name) const;
    void code_attributes(const SymbolAttributes &asked, Symbol made);
    void symbol_attributes(Declaration entity, Symbol made);
    /* [temp.explicit]/2: an explicit instantiation definition's
       specialization, emitted */
    void explicit_instantiation(Function f);
    void explicit_specializations();
    void kept_instantiations();
    void explicit_variables(Optional<Location> at);
    uint32_t next_explicit = 0;
    static bool made_where_used(Function f);
    Optional<Symbol> variable_symbol(Variable v);
    /* static storage duration (static-storage.cpp) */
    const OwnedBuffer &temporary_name();
    codegen::gen::Value static_temporary(Expression materialized,
                                         codegen::gen::FunctionBuilder &b);
    ObjectLinkage object_linkage(Variable v) const;
    void namespace_object(Variable v);
    /* [basic.stc.thread]: a thread_local variable of namespace scope or
       class, which code may initialize or destroy: reached through its
       wrapper function (thread-storage.cpp) */
    struct ThreadVariable {
        Variable of;
        Symbol object;
        /* (none by Microsoft's ABI) */
        Optional<Symbol> wrapper;
        /* what initializes it: none where nothing does, or another unit's
           wrapper calls it */
        Optional<Symbol> initializer;
        /* every use goes through the wrapper */
        bool initialized = false;
        bool defined = false;
    };
    Optional<ThreadVariable> thread_variable(Variable v) const;
    bool declare_thread_variable(Variable v, ObjectLinkage linkage,
                                 bool initialized);
    Optional<codegen::gen::Value>
    thread_object(Variable v, codegen::gen::FunctionBuilder &b);
    void thread_wrapper(ThreadVariable variable);
    void thread_initialization();
    codegen::gen::Value static_address(Symbol object, ObjectLinkage linkage,
                                       codegen::gen::FunctionBuilder &b) const;
    struct StaticLocal {
        Variable of;
        Symbol guard;
        bool initialize = false;
        /* its bit of a Microsoft guard of a thread's variables */
        uint32_t bit = 1;
    };
    void thread_static_local(const StaticLocal &local, const OwnedBuffer &name,
                             ObjectLinkage linkage,
                             codegen::gen::FunctionBuilder &b);
    void call_each(const OwnedArray<Symbol> &functions,
                   codegen::gen::FunctionBuilder &b);
    OwnedArray<ThreadVariable> thread_variables;
    void static_local(Variable v, codegen::gen::FunctionBuilder &b);
    /* the function whose body defines `local` is lowered, called or not */
    void define_enclosing(Variable local);
    /* each of named_locals has been defined */
    void every_named_local_defined();
    Symbol generated_function(const char *prefix, bool &made);
    void register_destruction(Type type, Location where, codegen::gen::Value at,
                              bool thread, codegen::gen::FunctionBuilder &b);
    struct ArrayDestroyer {
        Symbol symbol;
        Type type;
        Location at;
        /* what it destroys: none, its argument */
        Optional<Symbol> object;
        /* ... of the thread it runs in */
        bool thread = false;
    };
    void array_destroyer(const ArrayDestroyer &d);
    /* Microsoft's initialization (microsoft-initialization.cpp) */
    void destroy_at_exit(ArrayDestroyer d, const OwnedBuffer &name,
                         codegen::gen::FunctionBuilder &b);
    Symbol microsoft_initializer(Variable v, bool shared);
    void initializer_tables();
    void initializer_table(const char *section,
                           const OwnedArray<Symbol> &functions,
                           Optional<Variable> with);
    void linker_option(std::string_view option);
    void initialize_thread_on_demand(codegen::gen::FunctionBuilder &b);
    uint32_t initializer_table_count = 0;
    bool guarded_by_thread(Variable v);
    bool thread_guard(Variable v, bool shared, ObjectLinkage linkage,
                      StaticLocal &local);
    /* the guards of the functions' thread_local variables, 32 in each */
    struct ThreadGuard {
        Variable first;
        uint32_t number = 0;
        Symbol symbol;
    };
    OwnedArray<ThreadGuard> thread_guards;
    void initialize_static(Variable v, Symbol object, bool initialize_it,
                           codegen::gen::FunctionBuilder &b);
    bool at_exit_alone(bool thread) const;
    void guard_first(codegen::gen::Value guard, codegen::gen::Label mine,
                     codegen::gen::Label made,
                     codegen::gen::FunctionBuilder &b);
    void guard_acquire(codegen::gen::Value guard, codegen::gen::Label mine,
                       codegen::gen::Label made,
                       codegen::gen::FunctionBuilder &b);
    void microsoft_guard_acquire(codegen::gen::Value guard,
                                 codegen::gen::Label mine,
                                 codegen::gen::Label made,
                                 codegen::gen::FunctionBuilder &b);
    /* _Init_thread_epoch and __tls_guard, once declared */
    Optional<Symbol> initialization_epoch;
    Optional<Symbol> on_demand_guard;
    Symbol guard_variable(Variable v, const OwnedBuffer &name,
                          ObjectLinkage linkage);
    void initialize_dynamically(Variable v);
    void dynamic_initializer(uint32_t index);
    struct DynamicInitializer;
    bool runs_by_itself(const DynamicInitializer &d);
    void order_of_initializers();
    void dynamic_initialization(const char *main_path);
    void module_initializer(const OwnedArray<Symbol> &calls);
    void check_inlined_features(Function f, Location at);
    void refuse(Location at, const char *subclause, const char *what);

    Context &context;
    BackEnd &back_end;
    Evaluator folding;
    Evaluator initialization;
    Evaluator conditions;
    SymbolVisibilities visibilities;
    DebugInformation debug;
    /* objects of different types are apart: alias_tag */
    const bool types_alias_apart;
    void give_visibility(Symbol made, SymbolVisibility v);
    void entity_visibility(Symbol made, Declaration entity,
                           const SymbolAttributes &asked);
    void type_symbol_visibility(Symbol made, Type type);
    void declared_type_visibility(Symbol declared, Type type);
    void variant_attributes(Symbol made, Optional<Function> f, Class c);
    /* by declaration index: a function's or global variable's symbol, a
       local variable's slot in the function being lowered */
    Table<DeclarationIndex, Optional<Symbol>> symbols;
    Table<DeclarationIndex, Optional<codegen::gen::Value>> locals;
    /* ... a bit-field's unit, once its class is divided (none: no bytes) */
    Table<DeclarationIndex, BitFieldUnit> bit_field_units;
    /* ... the locals that have one, which the next function forgets */
    OwnedArray<DeclarationIndex> placed_locals;
    void place_local(Declaration v, codegen::gen::Value at);
    /* [expr.ass]/1, /6: the RHS and its already emitted value always
       travel together. Only a compound assignment reads the old LHS. */
    struct AssignmentState {
        Expression operand;
        codegen::gen::Value right;
        Optional<codegen::gen::Value> old_left;
        /* (of a _Float16 or __bf16 compound assignment, the operand kept
           in float, half_operand; a vector's, the slot of its lanes) */
        Optional<codegen::gen::Value> right_float = none_value;
    };
    Optional<AssignmentState> assignment;
    /* [ext:gnu_conditional_omitted] the operand of the a ?: b being
       lowered: its value, or the address of the object it designates */
    struct CommonState {
        Expression operand;
        codegen::gen::Value value;
    };
    Optional<CommonState> common;
    /* the operand, of the expression being lowered, whose temporary a
       reference extends */
    Optional<Expression> extending;
    /* the list a constructor initializes a base or member from, or one in it:
       AggregateElement::keeps_temporaries is asked of its elements */
    Optional<Expression> constructing_from;
    /* where the temporaries begin of the array the next variable copies */
    Optional<uint32_t> copied_array;
    /* the common operand of `conditional`, if it has one, lowered for the
       condition and the second operand to use; the caller restores
       `common` */
    void share_common(Expression conditional, codegen::gen::FunctionBuilder &b);
    codegen::gen::Value stack_space(Expression e, codegen::gen::Value size,
                                    codegen::gen::FunctionBuilder &b,
                                    bool zeroed = true);
    codegen::gen::Value microsoft_list_start(Expression e,
                                             codegen::gen::FunctionBuilder &b);
    Optional<codegen::gen::Value>
    library_copy(Expression e, codegen::gen::FunctionBuilder &b);
    codegen::gen::Value extended_part(Expression e, Expression whole,
                                      codegen::gen::FunctionBuilder &b);
    codegen::gen::Value extended_conditional(Expression e,
                                             codegen::gen::FunctionBuilder &b);
    /* the value the last compound assignment lowered read (E++'s) */
    Optional<codegen::gen::Value> last_old_left;
    /* ... and the value of the ++E or --E lowered last, of a scalar */
    Optional<codegen::gen::Value> last_stored;
    BackEnd::VectorRegisters vectors;
    /* the function being lowered, and the names of its static locals so
       far ([abi:mangling-scope]'s discriminators) */
    Optional<Function> lowered;
    /* ... and its body */
    Optional<Statement> body_block;
    uint32_t next_early = 0;
    void number_closures(Function f);
    /* set: only the objects defined after it are named */
    Optional<Location> defined_after;
    /* [class.this]/1: of a member function, its object pointer */
    Optional<codegen::gen::Value> this_value;
    /* the thunk whose body is being made of `lowered`'s */
    Optional<Thunk> lowered_through;
    /* the object this constructor or destructor returns, where the target's
       do (structor_returns_object) */
    Optional<codegen::gen::Value> returned_object;
    /* a return of a scalar, a reference's address among them */
    void return_scalar(codegen::gen::Value value, codegen::gen::Scalar scalar,
                       codegen::gen::FunctionBuilder &b);
    /* [class.virtual]/8: a null pointer that a thunk returns stays null:
       returned here */
    void return_null(Type returns, codegen::gen::Value value,
                     codegen::gen::FunctionBuilder &b);
    /* a return of a class whose object is made, or is in `pieces` */
    void return_class(const codegen::gen::Passing &p,
                      const codegen::gen::Value *pieces,
                      codegen::gen::FunctionBuilder &b);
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
    struct CompleteStructor {
        Function function;
        Symbol symbol;
        bool emitted = false;
    };
    OwnedArray<CompleteStructor> complete_structors;
    void implicit_member_body(const ImplicitMember &member);
    /* [stmt.jump]/2, [stmt.dcl]/2: the objects of automatic storage
       duration with a destructor to call, in the order made; a block
       destroys back to its mark as it ends, a return all of them */
    /* and the other cleanups of a scope's end: what an exception leaving it
       undoes too ([except.ctor]/1) */
    struct LiveObject {
        enum class Kind : uint8_t {
            /* the object of type `of` at `at`; [ext:clang_vla]: `of` none, the
               stack as it was before a variable length array */
            Object,
            /* [except.ctor]/3: the elements of class type `of` of an array,
               from `at` up to the one whose address is in the slot `extent` */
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
            /* [abi:guards]: the initialization the guard variable `at` is
               held for */
            Guard,
            /* [ext:gnu_attributes]: cleanup's `function`, called with the
               variable's address `at` */
            Cleanup,
            /* [dcl.fct.def.coroutine]: the coroutine whose frame is `at`,
               not returned from yet; and /14: its own body, out of which
               unhandled_exception() threw */
            Coroutine,
            Body,
            Done, /* nothing: it was undone, or has an owner now */
        };
        Optional<Type> of;
        codegen::gen::Value at;
        Kind kind = Kind::Object;
        /* undone only when an exception leaves the scope */
        bool unwinding_only = false;
        /* Handled: ending the handler may run a destructor that throws */
        bool throws = false;
        /* [class.temporary]/6: lives with the reference bound to it */
        bool extended = false;
        /* the argument of a call not made yet, which the function called
           destroys (destroyed_by_callee) */
        bool argument = false;
        /* [expr.call]/7: a parameter object the caller destroys */
        bool parameter = false;
        /* made on one path only: whether it was */
        Optional<codegen::gen::Value> flag;
        /* the function's result object ([class.copy.elision]/1.1) */
        bool is_result = false;
        /* (Handled: the try block's, try_regions[action]) */
        uint32_t action = 0;
        /* its unwind_nodes[node - 1], once a call unwinds to it */
        uint32_t node = 0;
        Optional<codegen::gen::Value> extent;
        /* a base class subobject: its base object destructor */
        Optional<BaseSubobject> base;
        /* Cleanup's */
        Optional<Function> function;
        /* no jump out of the scope undoes it: an argument is destroyed by
           one that leaves before the call */
        bool only_unwound() const
        {
            return unwinding_only && !argument;
        }
        /* an object or a part of one, no storage or lock held for it */
        bool is_made() const
        {
            return kind == Kind::Object || kind == Kind::Elements;
        }
    };
    /* whether the parts made of an object that is not whole yet are kept in
       `live`: an exception destroys them, and so does the end of a
       coroutine suspended between them */
    bool guards_parts() const
    {
        return back_end.exceptions() || suspending.active;
    }
    OwnedArray<LiveObject> live;
    /* [basic.start.dynamic]: the variables to initialize before main (or
       only to register the destruction of) */
    struct DynamicInitializer {
        Variable of;
        Symbol object;
        bool initialize = false;
        bool guarded = false;
        /* one for each thread, by its wrapper instead */
        bool thread = false;
        bool lowered = false;
        /* its __cxx_global_var_init, once lowered ... */
        Optional<Symbol> code;
        /* ... when the unit's own start calls it */
        Optional<Symbol> function;
    };
    /* [ext:gnu_attributes]: a __cxx_global_var_init run by priority */
    struct PrioritizedCall {
        uint16_t priority = 0;
        Symbol call;
    };
    void initialize_by_priority(const OwnedArray<PrioritizedCall> &prioritized);
    OwnedArray<DynamicInitializer> dynamic_initializers;
    uint32_t first_not_lowered = 0;
    OwnedArray<StaticLocal> guarded_locals;
    /* the static variables of blocks named before their definitions */
    OwnedArray<Variable> named_locals;
    OwnedArray<ArrayDestroyer> array_destroyers;
    /* __builtin_coro_noop's frame and function, once used
       (coroutine-builtins.cpp) */
    struct NoopCoroutine {
        Symbol frame, function;
        Location at;
    };
    Optional<NoopCoroutine> noop;
    bool noop_defined = false;
    /* [dcl.fct.def.coroutine] (coroutines.cpp): the functions a coroutine's
       frame names, and its size */
    struct CoroutineLowering {
        /* (what is lowered is no coroutine) */
        bool active = false;
        Symbol resume, destroy;
        uint64_t size = 0;
        /* where in it the promise is, and the CoroutineFields after it */
        uint32_t promise = 0, fields = 0;
        codegen::gen::Value frame;
        /* of the body: the objects outside its try block, the final suspend
           point's number and where it is, and where a suspension returns */
        uint32_t outer = 0, last = 0;
        codegen::gen::Label final, leave;
    };
    /* what the frame keeps: the addresses of the arguments, until they are
       copied, its size, the suspend point it is at, and whether it is being
       destroyed there */
    enum class CoroutineField : uint8_t {
        Resume,
        Destroy,
        Arguments,
        Size,
        Index,
        Destroying
    };
    bool coroutine_body(Function f, CoroutineLowering &out);
    void coroutine_destroyer(Function f, const CoroutineLowering &of);
    void coroutine_begin(Function f, codegen::gen::FunctionBuilder &b);
    void coroutine_try(Function f, codegen::gen::FunctionBuilder &b);
    void coroutine_start(codegen::gen::FunctionBuilder &b);
    void coroutine_return(Statement s, codegen::gen::FunctionBuilder &b);
    void coroutine_result(uint32_t unreturned,
                          codegen::gen::FunctionBuilder &b);
    codegen::gen::Value coroutine_value(Expression e,
                                        codegen::gen::FunctionBuilder &b);
    void call_coroutine(Symbol function, codegen::gen::Value frame,
                        codegen::gen::FunctionBuilder &b);
    /* e suspends if it is not ready; its await-resume, evaluated next */
    Expression await(Expression e, codegen::gen::FunctionBuilder &b,
                     bool final = false);
    codegen::gen::Label suspension_point(codegen::gen::FunctionBuilder &b,
                                         bool final);
    void resumption(codegen::gen::Label at, codegen::gen::Label going_on,
                    codegen::gen::FunctionBuilder &b);
    void finally_suspended(codegen::gen::FunctionBuilder &b);
    codegen::gen::Place frame_place(CoroutineField field,
                                    codegen::gen::FunctionBuilder &b);
    Symbol noop_coroutine(Location at);
    void noop_coroutine_body();
    Optional<Symbol> terminating;
    Optional<Location> terminating_at;
    bool terminating_defined = false;
    void terminating_body();
    /* a function of the prefix has its name; and those that got a number */
    bool array_destructors = false, variable_initializers = false;
    uint32_t renamed_functions = 0;
    Optional<Symbol> dso_handle;
    OwnedBuffer static_temporary_name;
    /* [stmt.break], [stmt.cont]: the enclosing loops and switches, the
       innermost last: where each jumps, and the live objects' marks a
       break and a continue destroy back to (the condition's variable is
       between them) */
    struct JumpTarget {
        codegen::gen::Label break_to, continue_to;
        bool continues = false;
        /* a break jumped there */
        bool left = false;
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
    /* the label a switch on a constant goes to (none: past it) */
    bool case_decided = false;
    Optional<Statement> case_taken;
    codegen::gen::Label case_entry;
    void wide_dispatch(codegen::gen::Value value, Type type,
                       codegen::gen::Label fallback,
                       codegen::gen::FunctionBuilder &b);
    void decided_switch(Statement s, uint64_t known, uint32_t mark,
                        codegen::gen::FunctionBuilder &b);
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
    /* [stmt.jump]: the jumps out of scopes not ended yet, in the order of
       their marks, each at the block `at` with the live objects up to `mark`
       still to destroy.  Those with one target destroy what they have in
       common once */
    struct PendingGoto {
        /* [stmt.goto]: a label not placed yet ... */
        Optional<Label> to;
        /* ... or [stmt.break], [stmt.cont]: `out`, from where the live
           objects are `stop`; neither: [stmt.return], the function's end */
        Optional<codegen::gen::Label> out;
        uint32_t stop = 0;
        /* a return of the variable that is the result object */
        bool returns_elided = false;
        codegen::gen::Label at;
        uint32_t mark = 0;

        bool returns() const
        {
            return !to && !out;
        }
        bool has_target_of(const PendingGoto &other) const
        {
            if (to || other.to)
                return to && other.to && *to == *other.to;
            if (out || other.out)
                return out && other.out && out->id == other.out->id;
            return returns_elided == other.returns_elided;
        }
    };
    OwnedArray<PendingGoto> pending_gotos;
    void leave_through_scopes(PendingGoto jump,
                              codegen::gen::FunctionBuilder &b);
    bool has_to_destroy(uint32_t mark, bool result_made) const;
    bool return_is_shared(bool result_made) const;
    bool returns_pending() const;
    void finish_returns(codegen::gen::FunctionBuilder &b);
    void store_returned(codegen::gen::Value v, codegen::gen::Scalar scalar,
                        codegen::gen::FunctionBuilder &b);
    codegen::gen::Value return_slot(uint64_t size, uint32_t align,
                                    codegen::gen::FunctionBuilder &b);
    /* the result of the returns that share their way out */
    Optional<codegen::gen::Value> returned_in;
    LoweredLabel &lowered_label(Label label);
    Symbol label_symbol(Label label, Location at);
    uint32_t label_number(Label label);
    codegen::gen::Value
    statement_expression(Expression e, codegen::gen::FunctionBuilder &b,
                         Optional<codegen::gen::Value> into = none_value);
    void place_label(Label label, codegen::gen::FunctionBuilder &b);
    void goto_label(Label label, codegen::gen::FunctionBuilder &b);
    codegen::gen::Value condition_value(Expression condition, bool only_tested,
                                        codegen::gen::FunctionBuilder &b);
    /* a condition, a full-expression, branched on: to `yes` or to `no` */
    void branch_condition(Expression condition, bool only_tested,
                          codegen::gen::Label yes, codegen::gen::Label no,
                          codegen::gen::FunctionBuilder &b,
                          Optional<bool> expected = none_value);
    void branch_operands(Expression condition, bool only_tested,
                         codegen::gen::Label yes, codegen::gen::Label no,
                         Optional<bool> expected,
                         codegen::gen::FunctionBuilder &b);
    /* [impl.clang]: what a condition that is __builtin_expect(e, k), or
       written around one, is expected to be */
    Optional<bool> expected_value(Expression e);
    void unreached_variables(Statement s, codegen::gen::FunctionBuilder &b);
    void case_label(Statement s, codegen::gen::FunctionBuilder &b);
    void assume(Expression condition, codegen::gen::FunctionBuilder &b);
    void loop(Statement s, codegen::gen::FunctionBuilder &b);
    void switch_statement(Statement s, codegen::gen::FunctionBuilder &b);
    void jump_out(bool is_break, codegen::gen::FunctionBuilder &b);
    void destroy(Class c, codegen::gen::Value at,
                 codegen::gen::FunctionBuilder &b,
                 Optional<BaseSubobject> base = none_value);
    void destroy_live(uint32_t first, uint32_t last,
                      codegen::gen::FunctionBuilder &b,
                      bool result_made = false, bool suspended = false);
    void end_scope(uint32_t mark, codegen::gen::FunctionBuilder &b);
    void leave_by_gotos(uint32_t mark, codegen::gen::FunctionBuilder &b);
    void end_full_expression(uint32_t mark, codegen::gen::FunctionBuilder &b);
    void initialize_aggregate(Expression aggregate, codegen::gen::Value at,
                              bool extended, codegen::gen::FunctionBuilder &b);
    void destroy_subobjects(Class c, codegen::gen::Value at,
                            codegen::gen::FunctionBuilder &b);
    /* before a return: the live objects, then a destructor's subobjects */
    void leave(codegen::gen::FunctionBuilder &b, bool result_made = false);
    void leave_subobjects(codegen::gen::FunctionBuilder &b);
    void call_structor(Symbol structor, bool destructor, codegen::gen::Value at,
                       codegen::gen::FunctionBuilder &b, bool may_throw = true,
                       Optional<BaseSubobject> base = none_value,
                       CallShape::Hidden hidden = CallShape::Hidden::None);
    codegen::gen::Value destructor_object(Class c, codegen::gen::Value at,
                                          bool complete,
                                          codegen::gen::FunctionBuilder &b);
    /* what a constructor or destructor of class `c` is given besides the
       object and its parameters: `complete`, the complete object one */
    CallShape::Hidden hidden_parameter(Class c, bool destructor,
                                       bool complete) const;
    /* ... its value for a complete object (`base` none), or a base class
       subobject */
    codegen::gen::Value hidden_argument(CallShape::Hidden hidden,
                                        const Optional<BaseSubobject> &base,
                                        codegen::gen::FunctionBuilder &b);
    /* the parameter the function being lowered is given, kept */
    void take_hidden(CallShape::Hidden hidden, codegen::gen::Value given,
                     codegen::gen::FunctionBuilder &b);
    /* [class.virtual] (virtual-tables.cpp): a polymorphic class's virtual
       table ([abi:vtable-components]) and type_info object
       ([abi:rtti-layout]), defined here or in the unit of its key
       function ([abi:vague-vtable]); its deleting destructor (D0) */
    /* [abi:vague-vtable]: where a class's tables are defined; Unit: of a
       class no other unit can name */
    enum class TableHome : uint8_t {
        Elsewhere,
        Here,
        Vague,
        /* [temp.explicit]/2: an explicit instantiation's, as Vague but kept */
        Instantiated,
        Unit,
    };
    struct ClassSymbols {
        Class of;
        Optional<Symbol> vtable, vtt, typeinfo, complete, deleting;
        /* table_home, once asked */
        Optional<TableHome> home = none_value;
        /* Microsoft's: the first of its vftables and of its vbtables in
           table_symbols, in the order MicrosoftTables gives them, and the
           hierarchy its type information describes */
        Optional<uint32_t> function_tables, base_tables;
        Optional<Symbol> hierarchy;
    };
    OwnedArray<ClassSymbols> class_symbols;
    ClassSymbols &symbols_of(Class c);
    Optional<Function> key_function(Class c);
    TableHome table_home(Class c);
    TableHome found_table_home(Class c);
    static ObjectLinkage table_linkage(TableHome home);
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
    codegen::gen::Value direct_base_address(codegen::gen::Value at, Class c,
                                            Class base,
                                            codegen::gen::FunctionBuilder &b);
    codegen::gen::Value base_address(codegen::gen::Value at, Class c,
                                     Class base,
                                     codegen::gen::FunctionBuilder &b);
    /* [class.virtual]/2: the address of the final overrider of virtual
       function `f` of the object `object` points to, read from its
       virtual table; Microsoft's: `object` becomes what the function is
       given */
    codegen::gen::Value virtual_callee(Function f, codegen::gen::Value &object,
                                       codegen::gen::FunctionBuilder &b);
    /* [impl.clang], Microsoft's ABI (microsoft-virtual-tables.cpp) */
    MicrosoftTables microsoft_tables;
    OwnedArray<Symbol> table_symbols;
    uint32_t function_table_symbols(Class c);
    uint32_t base_table_symbols(Class c);
    Symbol function_table(Class c, const TablePointer &pointer);
    Symbol base_table(Class c, const TablePointer &pointer);
    /* the bytes of a table or a piece of type information, its symbol named
       before what it holds */
    Symbol table_object(Class c, const OwnedBuffer &name, uint32_t size,
                        uint32_t alignment);
    Symbol object_locator(Class c, const TablePointer &pointer,
                          CheckedSpan<const Class> path);
    Symbol hierarchy_descriptor(Class c);
    Symbol base_descriptor(Class c, const MicrosoftBase &where,
                           uint32_t contained);
    Symbol type_descriptor(Type type);
    struct BaseDescriptor {
        MicrosoftBase where;
        Symbol symbol;
        /* the next of the same class (0: none), one more than its place */
        uint32_t next = 0;
    };
    OwnedArray<BaseDescriptor> base_descriptors;
    /* ... the last of each class, one more than its place */
    unordered_map<uint32_t, uint32_t> last_base_descriptor;
    /* the pointers to the vftables of `c` and the vtordisps, or (of a
       complete object, before anything is constructed) to the vbtables, of
       the object at `at` */
    void store_function_tables(Class c, codegen::gen::Value at,
                               codegen::gen::FunctionBuilder &b);
    void store_base_tables(Class c, codegen::gen::Value at,
                           codegen::gen::FunctionBuilder &b);
    /* how far a virtual base is from its class's own object, by the object's
       vbtable: `entry` bytes into the one whose pointer is at `pointer` */
    codegen::gen::Value base_table_offset(codegen::gen::Value pointer,
                                          int64_t entry,
                                          codegen::gen::FunctionBuilder &b);
    /* where `function`, or (none) the destructor, of `c` is called through;
       none, and refused, where it has no table */
    Optional<VirtualSlot> virtual_slot(Class c, Optional<Function> function);
    /* the object of class `c` at `at`, as the function in `slot` is given
       it */
    codegen::gen::Value slot_object(codegen::gen::Value at, Class c,
                                    const VirtualSlot &slot,
                                    codegen::gen::FunctionBuilder &b);
    /* how far past the object's start `this` is given to the virtual
       function, or (none) to the destructor: a table's place in `c` */
    int64_t given_past(Class c, Optional<Function> function);
    /* the vftable of the subobject at `offset` in an object of class `c` */
    Optional<Symbol> function_table_at(Class c, uint64_t offset);
    Symbol microsoft_thunk(const FunctionTableEntry &entry);
    Symbol table_entry_symbol(const VirtualMember &member);
    codegen::gen::Value adjusted_object(const MicrosoftThunk &thunk,
                                        codegen::gen::Value object,
                                        codegen::gen::FunctionBuilder &b);
    codegen::gen::Value adjusted_result(const MicrosoftThunk &thunk,
                                        codegen::gen::Value result,
                                        codegen::gen::FunctionBuilder &b);
    /* the body of ??_E: the object at `object`, or the elements of an array
       from there, destroyed and freed as `flags` says */
    void vector_deleting_body(Class c, codegen::gen::Value object,
                              codegen::gen::Value flags,
                              codegen::gen::FunctionBuilder &b);
    void free_as_global(Class c, codegen::gen::Value object, bool array,
                        codegen::gen::Value size,
                        codegen::gen::FunctionBuilder &b);
    /* the object the run-time library is asked about, which begins with a
       vftable pointer: `offset` from `at` */
    codegen::gen::Value polymorphic_part(Class c, codegen::gen::Value at,
                                         codegen::gen::Value &offset,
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
    void destroy_complete_object(Class c, codegen::gen::Value object,
                                 codegen::gen::FunctionBuilder &b);
    /* [abi:mangling-special-thunks]: the thunks made, and the bodies this
       unit gives them */
    struct ThunkBody {
        VtableComponent entry;
        Symbol symbol;
        bool emitted = false;
        /* it calls what is there in the object's virtual table
           (table_thunk_symbol), not the function */
        Optional<uint32_t> table_slot;
        /* Microsoft's (`entry` says what it calls) */
        Optional<FunctionTableEntry> microsoft;
    };
    OwnedArray<ThunkBody> thunks;
    /* [impl.clang], the Microsoft ABI: what a pointer to the virtual
       member function `f` holds, a function that calls the final
       overrider, the entry `slot` of the table */
    Symbol table_thunk_symbol(Function f, uint32_t slot);
    Symbol thunk_symbol(const VtableComponent &entry);
    void thunk_body(const ThunkBody &body);
    void jump_thunk_body(const ThunkBody &body);
    codegen::gen::Value adjusted(codegen::gen::Value pointer, int64_t constant,
                                 int64_t entry, bool result,
                                 codegen::gen::FunctionBuilder &b);
    /* the function `symbol` is begun: every body's first step, before its
       signature; an exception out of it calls std::terminate when it
       `terminates` */
    void begin_function(Symbol symbol, bool terminates);
    /* ... its builder */
    codegen::gen::FunctionBuilder
    body_builder(vir::Function &built, codegen::gen::Signature &signature);
    /* ... its body given to the back end, unless it is refused, at `at` */
    [[nodiscard]] bool finish_body(Location at, vir::Function &built,
                                   codegen::gen::FunctionBuilder &b);
    /* ... of one that returns nothing, where its code ends */
    /* [stmt.return]/2: a return without an operand */
    void return_nothing(codegen::gen::FunctionBuilder &b);
    [[nodiscard]] bool finish_void_body(Location at, vir::Function &built,
                                        codegen::gen::FunctionBuilder &b);
    /* the VTT the constructor or destructor being lowered was given */
    Optional<codegen::gen::Value> vtt_value;
    /* ... or whether its object is a complete one */
    Optional<codegen::gen::Value> most_derived;
    /* [expr.new], [expr.delete], [expr.prim.id.dtor] (new-delete.cpp) */
    codegen::gen::Value new_expression(Expression e,
                                       codegen::gen::FunctionBuilder &b);
    void delete_expression(Expression e, codegen::gen::FunctionBuilder &b);
    void destructor_call(Expression e, codegen::gen::FunctionBuilder &b);
    /* [except] (exceptions.cpp) */
    void throw_expression(Expression e, codegen::gen::FunctionBuilder &b);
    /* (`whole`: s is the function-try-block of that constructor or
       destructor, the `complete` object one) */
    void try_statement(Statement s, codegen::gen::FunctionBuilder &b,
                       Optional<Function> whole = none_value,
                       bool complete = false);
    void handler(Statement s, uint32_t region, bool rethrows,
                 codegen::gen::Label done, codegen::gen::FunctionBuilder &b);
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
        /* Microsoft's: the slot with the end of the stack in the block */
        Optional<codegen::gen::Value> stack;
    };
    TryRegion try_region(codegen::gen::FunctionBuilder &b);
    Symbol caught_as(Type type);
    void rethrow(codegen::gen::FunctionBuilder &b);
    void initialize_exception(Expression operand, Type type,
                              codegen::gen::Value object,
                              codegen::gen::FunctionBuilder &b);
    /* Microsoft's exceptions (microsoft-exceptions.cpp) */
    struct ExceptionType {
        static constexpr uint32_t const_pointee = 1, volatile_pointee = 2;
        Type type;
        uint32_t qualifiers = 0;
        bool operator==(const ExceptionType &) const = default;
    };
    ExceptionType exception_type(Type type) const;
    Symbol exception_record(const OwnedBuffer &name, const ObjectData &data,
                            bool unit_local);
    Optional<Symbol> exception_copy(Class c, OwnedBuffer &name);
    Symbol catchable_type(Type type, const MicrosoftBase &where);
    void catchable_as(Type type, OwnedArray<Symbol> &out);
    Symbol catchable_list(Type type, uint32_t &count);
    Symbol throw_information(Type type);
    Symbol handler_type(Type type);
    void throw_microsoft(Optional<Expression> operand, Type type,
                         const ObjectLayout &layout,
                         codegen::gen::FunctionBuilder &b);
    void keep_stack(codegen::gen::FunctionBuilder &b);
    void begin_microsoft_handler(const LiveObject &handled,
                                 Optional<Variable> variable, bool copied,
                                 codegen::gen::FunctionBuilder &b);
    void end_microsoft_handler(const LiveObject &handled,
                               codegen::gen::FunctionBuilder &b);
    struct CopyClosure {
        Class of;
        Symbol symbol;
    };
    void copy_closure(const CopyClosure &closure);
    struct CatchableType {
        Type type;
        MicrosoftBase where;
        Symbol symbol;
    };
    struct CatchableList {
        Type type;
        uint32_t count = 0;
        Symbol symbol;
    };
    struct ThrowInformation {
        ExceptionType of;
        Symbol symbol;
    };
    OwnedArray<CopyClosure> copy_closures;
    OwnedArray<CatchableType> catchable_types;
    OwnedArray<CatchableList> catchable_lists;
    OwnedArray<ThrowInformation> throw_informations, handler_types;
    struct Deallocation {
        Function function;
        codegen::gen::Value storage;
        Optional<codegen::gen::Value> size;
        uint64_t alignment = 0;
        /* a usual one's parameters */
        UsualParameters usual = {};
        /* a placement one's arguments: deallocation_arguments */
        bool placement = false;
        uint32_t first = 0, count = 0;
    };
    OwnedArray<UnwindNode> unwind_nodes;
    OwnedArray<TryHandler> try_handlers;
    OwnedArray<TryRegion> try_regions;
    OwnedArray<Deallocation> deallocations;
    OwnedArray<codegen::gen::Value> deallocation_arguments;
    /* the exception and the selector a landing pad received */
    Optional<codegen::gen::Value> exception_slot, selector_slot;
    Optional<codegen::gen::Label> resume_block, terminate_block, terminate_pad;
    /* [except.spec]/5: an exception leaving the function calls
       std::terminate */
    bool function_terminates = false;
    /* [diff.cpp14.except]/1, before C++17: ... one that is of none of these
       types calls std::unexpected */
    bool function_filters = false;
    OwnedArray<uint32_t> allowed_exceptions;
    Optional<codegen::gen::Label> filter_pad;
    /* the parameters' entries of `live`: not destroyed before that call
       ([impl.clang]; [except.terminate]/2 leaves it to the implementation) */
    uint32_t parameters_live = 0;
    /* the next call made is a musttail return's */
    bool pending_tail = false;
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
    void begin_unwinding(bool terminates);
    [[nodiscard]] bool filters_exceptions(Function f) const;
    void allow_exceptions(Function f);
    void receive_exception(codegen::gen::Label pad,
                           const OwnedArray<uint32_t> &types, bool cleanup,
                           bool caught, codegen::gen::FunctionBuilder &b);
    /* -finstrument-functions: the hooks around the body begun, of symbol
       `self` */
    void instrument(Symbol self, codegen::gen::FunctionBuilder &b);
    /* its landing pads and cleanups written, its last code */
    void finish_unwinding(Location at, codegen::gen::FunctionBuilder &b);
    /* the next call may throw (or not): where it unwinds to */
    void before_call(bool may_throw, codegen::gen::FunctionBuilder &b);
    Optional<codegen::gen::Label> unwind_pad(codegen::gen::FunctionBuilder &b);
    bool handler_around(uint32_t node) const;
    uint32_t unwind_node(uint32_t depth, codegen::gen::FunctionBuilder &b);
    void landing_pad(uint32_t node, codegen::gen::FunctionBuilder &b);
    void unwind_block(uint32_t node, codegen::gen::FunctionBuilder &b);
    void go_on_unwinding(uint32_t outer, codegen::gen::FunctionBuilder &b);
    /* [ext:gnu_attributes]: the cleanup function's call */
    void run_cleanup(const LiveObject &entry, codegen::gen::FunctionBuilder &b);
    void clean_up(const LiveObject &entry, codegen::gen::FunctionBuilder &b);
    /* entry `index` of `live` needs no undoing from here on */
    void retire(uint32_t index);
    /* the subobject of type `type` at `at` is constructed: destroyed if the
       constructor throws ([except.ctor]/3) */
    void constructed(Type type, codegen::gen::Value at,
                     Optional<BaseSubobject> base = none_value);
    Optional<codegen::gen::Value>
    guard_elements(Type element, codegen::gen::Value at,
                   codegen::gen::FunctionBuilder &b);
    static void elements_made(Optional<codegen::gen::Value> extent,
                              codegen::gen::Value element, uint64_t size,
                              codegen::gen::FunctionBuilder &b);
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
                                    uint64_t cookie, uint64_t least,
                                    codegen::gen::FunctionBuilder &b);
    uint64_t cookie_bytes(Type element) const;
    /* where the count is, in the `cookie` bytes before the `elements` */
    codegen::gen::Value cookie_count(codegen::gen::Value elements,
                                     uint64_t cookie,
                                     codegen::gen::FunctionBuilder &b);
    void destroy_virtually(Class c, bool deleting, codegen::gen::Value at,
                           codegen::gen::FunctionBuilder &b);
    codegen::gen::Value destroy_through_table(Class c,
                                              Flags<DeletingFlag> flags,
                                              codegen::gen::Value at,
                                              codegen::gen::FunctionBuilder &b);
    void call_destructor(codegen::gen::Value callee, bool deleting,
                         codegen::gen::Value at, bool may_throw,
                         codegen::gen::FunctionBuilder &b);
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
    /* [abi:rtti-emission]: the objects of the fundamental types and of the
       pointers to them, which the run-time library's unit defines */
    void fundamental_type_infos();
    /* the run-time library's virtual table `kind` */
    Symbol runtime_table(const char *kind);
    /* ... of `size` bytes: the virtual table of its class `kind`, its name,
       and of a pointer's `flags` and the pointee's object */
    Symbol type_info_object(Type type, const char *kind, uint32_t flags,
                            Optional<Symbol> pointee,
                            Optional<Symbol> member_of, bool internal);
    /* ... of the type (none: a fundamental one's, the runtime library's)
       spelled `name` */
    Symbol type_info_data(const TypeInfoName &name, Optional<Type> type,
                          const char *kind, uint32_t flags,
                          Optional<Symbol> pointee, Optional<Symbol> member_of,
                          ObjectLinkage linkage);
    /* what each starts with: the address point of `kind` and the string of
       its name, which is defined */
    void begin_type_info(const TypeInfoName &name, Optional<Type> type,
                         const char *kind, ObjectLinkage linkage,
                         ObjectData &data);
    /* ... its object */
    Symbol define_type_info(const TypeInfoName &name, Optional<Type> type,
                            ObjectLinkage linkage, const ObjectData &data);
    bool many_type_infos(Type type, ObjectLinkage linkage) const;
    void type_info_visibility(Symbol made, Optional<Type> type,
                              ObjectLinkage linkage);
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
    /* how the function being lowered returns its result, and of one
       returned in memory the caller's object (SPEC-vir.md 9.2) */
    Passed returned;
    Optional<codegen::gen::Value> result_object;
    /* the result is returned in memory: result_object is the caller's */
    bool result_in_memory = false;
    /* [class.copy.elision]/1.1 (named-return.cpp): the local variables made
       in the result object */
    OwnedArray<Variable> elided;
    /* (its returns are not seen by find_elided_variables) */
    bool in_statement_expression = false;
    struct Returns {
        bool any = false;
        /* the variable each names, if all name one */
        Optional<Variable> variable;
        void join(const Returns &other);
    };
    Returns find_elided_variables(Statement s);
    Optional<Variable> returned_variable(Expression operand) const;
    bool may_be_flexible(Expression array) const;
    void check_bounds(Expression sum, codegen::gen::Value index,
                      codegen::gen::FunctionBuilder &b);
    void check_index(codegen::gen::Value index, codegen::gen::Value bound,
                     bool accessed, codegen::gen::FunctionBuilder &b);
    codegen::gen::Value element_address(Expression e,
                                        codegen::gen::FunctionBuilder &b);
    codegen::gen::Value array_address(Expression e,
                                      codegen::gen::FunctionBuilder &b);
    codegen::gen::Value accessed_address(Expression e,
                                         codegen::gen::FunctionBuilder &b);
    bool is_elided(Variable v) const;
    /* the function's pass_object_size parameters and their sizes' slots */
    struct SizedParameter {
        DeclarationIndex of;
        uint8_t object_size = 0;
        codegen::gen::Value size;
    };
    OwnedArray<SizedParameter> sized_parameters;
    /* [ext:clang_vla]: each variable bound evaluated, by its expression, and
       the slot of its value */
    struct VariableCount {
        ExpressionIndex bound;
        codegen::gen::Place count;
    };
    OwnedArray<VariableCount> variable_counts;
    /* [ext:clang_array_bounds] (array-bounds.cpp): this function's subscripts
       are checked; the sum of the subscript whose element is accessed; the
       pointer operand of the subscript being lowered */
    bool checks_bounds = false;
    Optional<Expression> accessed_sum;
    Optional<Expression> subscripted;
    /* the bytes of the blocks being lowered: a block's are free again after
       it ([basic.stc.auto]/1), so sibling blocks share them */
    uint64_t block_bytes = 0;
    /* of a coroutine: its body's or its own; the addresses of the function's
       parameters, or of their copies, each reference's of the pointer; the
       awaiter evaluated last, get_return_object()'s result, and the places
       the body is resumed at */
    CoroutineLowering suspending;
    OwnedArray<codegen::gen::Value> coroutine_parameters;
    codegen::gen::Value awaiter, return_object;
    OwnedArray<codegen::gen::Label> resumptions;
    /* a slot for a variable or temporary of the innermost block */
    codegen::gen::Value block_slot(uint64_t size, uint32_t alignment, Type type,
                                   codegen::gen::FunctionBuilder &b);
    /* a refusal in the function being lowered */
    bool failed = false;
};

} // namespace cplusplus::sema
