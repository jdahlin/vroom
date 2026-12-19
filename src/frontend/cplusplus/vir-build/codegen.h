/*
 * codegen.h: the C++ front end's code generation straight to VIR, through
 * the front-end-neutral builder (include/codegen/gen.h), in place of the
 * lowering to C's AST (doc/PLAN-cxx-vir.md).  It reads the analysis alone;
 * the lowering hands it the symbols of the entities it refers to, which the
 * code generator resolves.
 *
 * It builds functions of every kind the analysis covers: scalars, classes,
 * structors, exceptions, virtual calls, builtins, statics and the functions
 * the lowering synthesizes.  What it does not handle yet is refused with
 * the reason (-fvir-report prints it); whether the function is then
 * compiled from its C lowering depends on -fvir-cxx (CEmitter::
 * direct_declined: `only` makes it an error).
 */
#ifndef VCC_CPLUSPLUS_CODEGEN_H
#define VCC_CPLUSPLUS_CODEGEN_H

#include "codegen/x86-stencil.h"
#include "codegen/gen.h"
#include "frontend/cplusplus/constant-data.h"
#include "frontend/cplusplus/sema.h"
#include "frontend/cplusplus/sema/enum.h"

namespace cplusplus::codegen
{

/* [class.temporary]/6: a temporary of static storage, and the function
   that destroys its elements (an initializer_list's array; 0: none) */
/* a symbol of the back end's table (cc::ast_builder_symbol's index); none:
   the entity has no symbol */
struct SymbolIndex {
    uint32_t index = 0;
    explicit operator bool() const
    {
        return index != 0;
    }
};

struct StaticTemporary {
    uint32_t symbol = 0, destroyer = 0;
};

/* [abi:guards] a block-scope static's guard variable and the functions its
   guarded initialization calls, as the C lowering of the body declared
   them; abort: 0 without exceptions; atexit and dso_handle: 0 without a
   destructor */
struct StaticGuard {
    uint32_t guard = 0, acquire = 0, release = 0, abort = 0;
    uint32_t atexit = 0, dso_handle = 0;
    /* the function that destroys an array's elements, registered in place
       of a destructor; 0: not an array with one */
    uint32_t array_destroyer = 0;
    /* the temporaries of static storage the initialization makes, in the
       order it makes them */
    CheckedSpan<const StaticTemporary> temporaries;
    /* they are the thread's own, reached by this ThreadAccess model */
    bool temporary_per_thread = false;
    int temporary_model = 0;
};

/* [basic.stc.thread] how this thread's object of a variable is reached: by
   a call of its wrapper ([abi:mangling-special] _ZTW), or its symbol with a TLS
   model (SPEC-vir.md tlsaddr: 0 local-exec, 1 initial-exec, 2 general
   dynamic) */
struct ThreadAccess {
    uint32_t wrapper = 0, symbol = 0;
    int model = 0;
};

/* [ext:clang_source_location] a builtin's value: the reference to its
   string or object, or (reference 0) its line or column */
struct SourceLocationValue {
    uint32_t reference = 0;
    uint64_t number = 0;
};

/* [ext:clang_builtin_functions] an x86 builtin that is a stencil: the back
   end's record of the call, and the arguments its code reads from memory */
struct Stencil {
    uint32_t record = 0, in_block = 0;
    ::codegen::X86Operator op;
};

/* what a throw-expression calls and names: __cxa_allocate_exception,
   __cxa_free_exception, __cxa_throw, __cxa_rethrow, the thrown type's
   std::type_info and destructor (0: none) */
struct ThrowSymbols {
    uint32_t allocate = 0, free = 0, thrown = 0, rethrow = 0;
    uint32_t type = 0, destructor = 0;
};

/* a function the implementation makes, with no body of the program's:
   request.function is what it is made for */
struct Synthesis {
    enum class Kind : uint8_t {
        None,
        /* [abi:mangling-special-thunks]: target(this adjusted by
           adjustment and then by the vcall offset at vcall in the object's
           virtual table, the parameters), plus result_adjustment unless a
           null pointer */
        Thunk,
        /* [abi:mangling-special-ctor-dtor] D0: the destructor (target)
           on this, then deallocation(this) and, sized, the size */
        Deleting,
        /* [basic.start.dynamic] the calls of calls, in order */
        Calls,
        /* the dynamic initialization, or with constant only the
           registration of the destruction, of the static variable
           request.function; under guard (a weak guard variable), if one */
        Initialize,
        /* [class.dtor]/13: destructor on each of the count elements, size
           bytes apart, of the array object, the last first */
        DestroyArray,
        /* [impl.clang] _ZTW: target (_ZTH) run, if one, and if weak only
           where another unit defines it; then this thread's object, or
           what it refers to */
        ThreadWrapper,
        /* [dcl.fct.def.coroutine] the resume and destroy functions of the
           coroutine request.function (doc/PLAN-cxx-coroutines.md) */
        CoroutineResume,
        CoroutineDestroy,
    };
    Kind kind = Kind::None;
    /* a thunk of a complete or base object destructor */
    bool returns_this = false;
    /* a Thunk that calls the function at byte offset vcall of the virtual
       table this points to (a Microsoft virtual member function's pointer),
       no adjustment */
    bool through_table = false;
    int64_t adjustment = 0, vcall = 0, result_adjustment = 0;
    uint32_t target = 0, deallocation = 0;
    Optional<sema::Function> destructor;
    bool sized = false;
    /* a destroying operator delete: it destroys the object, no destructor
       is called and its tag argument takes no register */
    bool destroying = false;
    uint64_t size = 0;
    CheckedSpan<const uint32_t> calls;
    uint32_t guard = 0, object = 0;
    uint64_t count = 0;
    bool constant = false;
    /* a thread-local guard or object: its access model (ThreadAccess);
       of Calls, guard is then a byte of this thread's */
    int model = 0;
    bool weak = false, reference = false, per_thread = false;
};

/* What the unit's owner answers while a function is built: the symbols of
   the entities it refers to, and what the lowering of the body made.  The
   direct builder calls it; CEmitter implements it today. */
class UnitServices
{
  protected:
    /* (never deleted through the interface: no operator delete to link) */
    ~UnitServices() = default;

  public:
    /* -g: the code generator's location of a token, null without -g.  */
    virtual uint32_t location_of(TokenIndex at) = 0;
    /* -g: the symbol the variable or parameter e is described by, 0 if
       none; and whether variables' slots stay memory (-O0, with and
       without -g, which changes no code) */
    virtual uint32_t variable_of(sema::Declared e) = 0;
    /* [ext:gnu_labels_as_values] the code generator's reference to the
       label of an identifier whose address is taken, 0 if it is not */
    virtual uint32_t label_reference(uint32_t identifier) = 0;
    /* the same for a label whose address is taken (&&label): it is named */
    virtual uint32_t label_address(uint32_t identifier) = 0;
    /* the std::type_info symbols a dynamic exception specification of the
       function allows (at most room of them) and __cxa_call_unexpected's;
       false: no filter can be made */
    virtual bool filter_symbols(sema::Function e, uint32_t *types,
                                uint32_t room, uint32_t *count,
                                uint32_t *unexpected) = 0;
    /* -finstrument-functions: the hooks' symbols; null: none */
    virtual bool instrument_symbols(uint32_t *enter, uint32_t *exit) = 0;
    /* the symbol of an entity the function refers to, none if it has no
       symbol */
    virtual SymbolIndex symbol_of(sema::Declared e) = 0;
    /* a symbol the object holds though no code is left referring to it */
    virtual void keep_symbol(SymbolIndex s) = 0;
    /* whether std::type_info objects are made (not -fno-rtti) */
    virtual bool has_rtti() const = 0;
    /* [msvc.member-pointers] the function a pointer to virtual member
       function f holds: the call through f's virtual table slot, defined
       here as a weak function; 0 if none */
    virtual SymbolIndex vcall_thunk_of(sema::Function f) = 0;
    /* the symbol a call of constructor or destructor e names (its complete
       object variant, or the base object one it is an alias of) */
    virtual SymbolIndex special_symbol_of(sema::Function e) = 0;
    /* [abi:vtable] the symbol of class k's virtual table and the byte
       offset in it of vtable group group's address point; 0 if none */
    virtual SymbolIndex address_point(sema::Class k, uint32_t group,
                                      int64_t *offset) = 0;
    /* ... of its base object variant, which takes a VTT */
    virtual SymbolIndex base_symbol_of(sema::Function e) = 0;
    /* [abi:vtable-ctor-vtt] the VTT of class k */
    virtual SymbolIndex vtt_symbol_of(sema::Class k) = 0;
    /* the element of class k's VTT that is the sub-VTT of its base
       subobject b: UINT32_MAX if b takes none; false: not found */
    virtual bool sub_vtt(sema::Class k, sema::Base b, uint32_t *index) = 0;
    /* the element of class k's VTT its vtable group group is stored from,
       UINT32_MAX if none */
    virtual uint32_t vtt_group(sema::Class k, uint32_t group) = 0;
    /* the reference to the array of a string literal or predefined name
       (semantic node index) */
    virtual uint32_t string_of(SemanticIndex node) = 0;
    /* the source location builtin of node n, evaluated at the call (at,
       function) of the default argument it is in (at none: where it is
       written) */
    virtual bool source_location(const SemanticNode &n, TokenIndex at,
                                 Optional<sema::Function> function,
                                 SourceLocationValue *out) = 0;
    /* the integer a read of node's glvalue folds to, as the C lowering's
       data says; false: not folded */
    virtual bool integer_value(SemanticIndex node, uint64_t *value) = 0;
    /* the unwinder's symbols, and whether this target's tables can be
       written (false: no landing pads) */
    virtual bool eh_symbols(uint32_t *personality, uint32_t *begin_catch,
                            uint32_t *terminate, uint32_t *end_catch,
                            uint32_t *rethrow) = 0;
    /* of throw-expression n (none: a rethrow, only that symbol) */
    virtual bool throw_symbols(Optional<const SemanticNode &> n,
                               ThrowSymbols *out) = 0;
    /* the std::type_info object of t, 0: none */
    virtual SymbolIndex typeinfo_symbol(TypeIndex t, TokenIndex at) = 0;
    /* the next object of static storage the initialization of variable owner
       makes, for the prvalue (or, backing, the std::initializer_list's
       array) of semantic node n: its symbol and the function that destroys
       an array's elements (0: none); false: the unit has none */
    virtual bool static_temporary(sema::Declared owner, SemanticIndex n,
                                  bool backing, uint32_t taken,
                                  StaticTemporary *out) = 0;
    /* the guard of static variable e; false: it has none */
    virtual bool static_guard(sema::Declared e, StaticGuard *out) = 0;
    /* [ext:gnu_asm_statements] the back end's record of the asm statement
       node n, which the C lowering of the body made; false: none */
    virtual bool asm_statement(const SemanticNode &n, uint32_t *index) = 0;
    /* -Wpsabi: a call in function caller of callee (0: a virtual one) at
       token at, with an argument (or, result, the result) of type
       value_type; true if it was noted */
    virtual bool psabi_call(SymbolIndex caller, SymbolIndex callee,
                            TokenIndex at, QualifiedType value_type,
                            bool result) = 0;
    /* -Wpsabi: a direct call of the function callee, which the checks
       reach through it (its own calls are then checked as well) */
    virtual void psabi_reference(SymbolIndex caller, SymbolIndex callee) = 0;
    /* x86-64's CPU runtime: a table of that many words, or (0) the
       function that fills them */
    virtual SymbolIndex cpu_symbol(const char *name, uint32_t words) = 0;
    /* the C library's memset, 0 if it cannot be declared */
    virtual SymbolIndex memset_symbol() = 0;
    /* [ext:clang_builtin_functions] the C library's nanf (single) or nan,
       0 if it cannot be declared */
    virtual SymbolIndex nan_symbol(bool single) = 0;
    /* the back end's record of an asm statement that reads the thread
       pointer into its one register output; false: the target has none */
    virtual bool thread_pointer_asm(uint32_t *index) = 0;
    /* an asm statement of a template with no operands of its own (the
       registers are fixed by the descriptors the caller builds) */
    /* a statement of one output and `inputs` inputs, each a 64-bit integer or,
       where its bit of vector_mask is set, a 16-byte vector (the operands the
       descriptors of its VIR instruction name) */
    virtual bool plain_asm(const char *text, uint32_t inputs,
                           uint32_t vector_mask, uint32_t *index) = 0;
    /* mrs of a system register, its name a string of letters, digits, _ */
    virtual bool system_register_asm(const char *name, uint32_t *index) = 0;
    /* [dcl.fct.def.coroutine] a coroutine's resume and destroy functions'
       symbols and its frame's bytes (0 until the resume function is built,
       which the unit does first); false: none */
    virtual bool coroutine_parts(EntityIndex f, uint32_t *resume,
                                 uint32_t *destroy, uint64_t *frame_bytes,
                                 uint32_t *frame_align,
                                 uint64_t *shared_end) = 0;
    /* (shared_end: where the frame objects the ramp and the resume function
       both make end, which the ramp checks) */
    virtual void coroutine_frame_size(EntityIndex f, uint64_t bytes,
                                      uint32_t align, uint64_t shared_end) = 0;
    /* the no-operation coroutine's frame (two pointers, zero until stored)
       and the function both of them hold */
    virtual bool noop_coroutine(uint32_t *frame, uint32_t *function) = 0;
    /* [ext:gnu_library_builtins] the answer for the call node n, which the C
       lowering of the body made; false: none */
    virtual bool object_size(const SemanticNode &n, uint64_t *size) = 0;
    /* -fstrict-flex-arrays=0..3: which trailing arrays object sizes treat
       as flexible */
    virtual int strict_flex_arrays() = 0;
    /* whether the function's target features (its own target attribute and
       the command line's) include the x86 feature NAME */
    virtual bool function_has_x86_feature(SymbolIndex function,
                                          const char *name) = 0;
    /* false: the variable has no symbol or wrapper */
    virtual bool thread_access(sema::Declared e, ThreadAccess *out) = 0;
    /* [abi:dynamic_cast] the type_info objects of two classes and
       __dynamic_cast; false: not available */
    virtual bool dynamic_cast_symbols(TypeIndex source, TypeIndex target,
                                      uint32_t *source_info,
                                      uint32_t *target_info, uint32_t *function,
                                      uint32_t *bad_cast) = 0;
    /* the stencil of call node n of builtin e; false: it is not one */
    virtual bool stencil(const SemanticNode &n, sema::Function e,
                         Stencil *out) = 0;
    /* the stencil of a type-generic vector builtin (a VectorShuffle node of
       kind 15 and up: __builtin_elementwise_fma, ...); false: none */
    virtual bool generic_stencil(const SemanticNode &n, Stencil *out) = 0;
    /* the back end's record of an asm of one instruction: outputs in fixed
       registers, and a register input */
    virtual bool machine_asm(const char *text, uint32_t outputs, bool input,
                             uint32_t *index) = 0;
    /* the guard of the static variable e of a function that runs the
       dynamic initialization of the unit's variables (Synthesis::Initialize)*/
    virtual bool global_guard(sema::Declared e, StaticGuard *out) = 0;
};

struct FunctionRequest {
    const SemanticAnalysis &analysis;
    /* which variables hold constant data */
    ConstantData &constants;
    const ImplementationDefinedBehavior &behavior;
    /* the labels the built function names, filled in with it */
    ::codegen::gen::NamedBlocks &named_blocks;
    UnitServices &unit;
    Synthesis synthesis;
    EntityIndex function;
    /* [abi:mangling-special-ctor-dtor] of a constructor or destructor of a
       class with virtual bases: 1 the complete object constructor, 2 the
       base object one or destructor (a VTT parameter after this), 3 the
       complete object destructor; 0 any other function */
    int variant = 0;
    /* the symbol the code generator compiles it as */
    uint32_t symbol = 0;
    vir::Target target = vir::Target::A64Linux;
    /* Windows x64 (the Microsoft convention; target is X8664linux for the
       instruction set): signatures say so, aggregates by address */
    bool windows = false;
    /* a population count instruction may be used (x86-64: POPCNT) */
    bool popcount = true;
    /* the widest vector register's bytes */
    uint32_t vector_bytes = 16;
    /* ... and of those with integer instructions */
    uint32_t integer_vector_bytes = 16;
    /* main: falling off its end returns 0 ([basic.start.main]/5) */
    bool is_main = false;
    /* the TU has exceptions: a call from a function that cannot throw needs
       a terminate landing pad, not built yet */
    bool exceptions = false;
    bool keep_variables = false;
    /* -fwrapv: signed overflow wraps */
    bool wrapv = false;
    /* the C library's functions may be treated as the compiler's own (no
       -fno-builtin or -ffreestanding) */
    bool builtin_functions = false;
    /* ... and memcpy by its plain name (no -fno-builtin-memcpy either) */
    bool builtin_memcpy = false;
    /* -ftrivial-auto-var-init=zero: a local without an initializer is
       zeros */
    bool auto_zero = false;
    /* -g: line rows (the code generator's location of a token), and the
       symbols the variables are described by */
    bool has_locations = false, has_variables = false;
    /* -finstrument-functions: the hooks' symbols */
    bool instruments = false;
    /* the unit makes the objects of static storage a function's
       initialization needs (the direct-only mode) */
    bool static_temporaries = false;
    /* the function is the unit's dynamic initialization: its guards come
       from global_guard */
    bool global_guard = false;
};

/* the function's body as VIR in f (the thread's context, complete and
   canonical); false: why says which construct it does not build yet */
bool build_function(const FunctionRequest &request, vir::Function *f,
                    const char **why);

} // namespace cplusplus::codegen

#endif
