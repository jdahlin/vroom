/*
 * codegen.h: the C++ front end's code generation straight to VIR, through
 * the front-end-neutral builder (include/codegen/gen.h), in place of the
 * lowering to C's AST (doc/PLAN-cxx-vir.md).  It reads the analysis alone;
 * the lowering hands it the symbols of the entities it refers to, which the
 * code generator resolves.
 *
 * Today (CV2) it builds functions of scalars: parameters, locals and results
 * of arithmetic, enumeration and pointer types, their expressions, control
 * flow and direct calls.  Anything else is refused with the reason, and the
 * function is compiled from its C lowering as before.
 */
#ifndef VCC_CPLUSPLUS_CODEGEN_H
#define VCC_CPLUSPLUS_CODEGEN_H

#include "codegen/x86-stencil.h"
#include "codegen/gen.h"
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
    const StaticTemporary *temporaries = nullptr;
    uint32_t temporary_count = 0;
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
           virtual table, the parameters) */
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
    };
    Kind kind = Kind::None;
    /* a thunk of a complete or base object destructor */
    bool returns_this = false;
    int64_t adjustment = 0, vcall = 0;
    uint32_t target = 0, deallocation = 0;
    EntityIndex destructor;
    bool sized = false;
    uint64_t size = 0;
    const uint32_t *calls = nullptr;
    uint32_t call_count = 0, guard = 0, object = 0;
    uint64_t count = 0;
    bool constant = false;
    /* a thread-local guard or object: its access model (ThreadAccess);
       of Calls, guard is then a byte of this thread's */
    int model = 0;
    bool weak = false, reference = false, per_thread = false;
};

struct FunctionRequest {
    Synthesis synthesis;
    const SemanticAnalysis *analysis = nullptr;
    const ImplementationDefinedBehavior *behavior = nullptr;
    EntityIndex function;
    /* [abi:mangling-special-ctor-dtor] of a constructor or destructor of a
       class with virtual bases: 1 the complete object constructor, 2 the
       base object one or destructor (a VTT parameter after this), 3 the
       complete object destructor; 0 any other function */
    int variant = 0;
    /* the symbol the code generator compiles it as */
    uint32_t symbol = 0;
    vir::Target target = vir::Target::A64Linux;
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
    /* -g: the code generator's location of a token, null without -g.  */
    uint32_t (*location_of)(void *context, TokenIndex at) = nullptr;
    /* -g: the symbol the variable or parameter e is described by, 0 if
       none; and whether variables' slots stay memory (-O0, with and
       without -g, which changes no code) */
    uint32_t (*variable_of)(void *context, EntityIndex e) = nullptr;
    bool keep_variables = false;
    /* -fwrapv: signed overflow wraps */
    bool wrapv = false;
    /* the C library's functions may be treated as the compiler's own (no
       -fno-builtin or -ffreestanding) */
    bool builtin_functions = false;
    /* ... and memcpy by its plain name (no -fno-builtin-memcpy either) */
    bool builtin_memcpy = false;
    /* [ext:gnu_labels_as_values] the code generator's reference to the
       label of an identifier whose address is taken, 0 if it is not */
    uint32_t (*label_reference)(void *context, uint32_t identifier) = nullptr;
    /* the same for a label whose address is taken (&&label): it is named */
    uint32_t (*label_address)(void *context, uint32_t identifier) = nullptr;
    /* -ftrivial-auto-var-init=zero: a local without an initializer is
       zeros */
    bool auto_zero = false;
    /* the std::type_info symbols a dynamic exception specification of the
       function allows (at most room of them) and __cxa_call_unexpected's;
       false: no filter can be made */
    bool (*filter_symbols)(void *context, EntityIndex e, uint32_t *types,
                           uint32_t room, uint32_t *count,
                           uint32_t *unexpected) = nullptr;
    /* -finstrument-functions: the hooks' symbols; null: none */
    bool (*instrument_symbols)(void *context, uint32_t *enter,
                               uint32_t *exit) = nullptr;
    /* the labels the built function names, filled in with it */
    ::codegen::gen::NamedBlocks *named_blocks = nullptr;
    /* the symbol of an entity the function refers to, none if it has no
       symbol */
    SymbolIndex (*symbol_of)(void *context, EntityIndex e) = nullptr;
    /* the symbol a call of constructor or destructor e names (its complete
       object variant, or the base object one it is an alias of) */
    SymbolIndex (*special_symbol_of)(void *context, EntityIndex e) = nullptr;
    /* [abi:vtable] the symbol of class k's virtual table and the byte
       offset in it of vtable group group's address point; 0 if none */
    SymbolIndex (*address_point)(void *context, EntityIndex k, uint32_t group,
                                 int64_t *offset) = nullptr;
    /* ... of its base object variant, which takes a VTT */
    SymbolIndex (*base_symbol_of)(void *context, EntityIndex e) = nullptr;
    /* [abi:vtable-ctor-vtt] the VTT of class k */
    SymbolIndex (*vtt_symbol_of)(void *context, EntityIndex k) = nullptr;
    /* the element of class k's VTT that is the sub-VTT of its base
       subobject b: UINT32_MAX if b takes none; false: not found */
    bool (*sub_vtt)(void *context, EntityIndex k, EntityIndex b,
                    uint32_t *index) = nullptr;
    /* the element of class k's VTT its vtable group group is stored from,
       UINT32_MAX if none */
    uint32_t (*vtt_group)(void *context, EntityIndex k,
                          uint32_t group) = nullptr;
    /* the reference to the array of a string literal or predefined name
       (semantic node index) */
    uint32_t (*string_of)(void *context, uint32_t node) = nullptr;
    /* the glvalue node a reference variable's name stands for without
       reading the reference; 0: it is read */
    uint32_t (*referent_of)(void *context, EntityIndex e) = nullptr;
    /* the source location builtin of node n, evaluated at the call (at,
       function) of the default argument it is in (at none: where it is
       written) */
    bool (*source_location)(void *context, const SemanticNode &n, TokenIndex at,
                            EntityIndex function,
                            SourceLocationValue *out) = nullptr;
    /* the integer a read of node's glvalue folds to, as the C lowering's
       data says; false: not folded */
    bool (*integer_value)(void *context, uint32_t node,
                          uint64_t *value) = nullptr;
    /* the unwinder's symbols, and whether this target's tables can be
       written (false: no landing pads) */
    bool (*eh_symbols)(void *context, uint32_t *personality,
                       uint32_t *begin_catch, uint32_t *terminate,
                       uint32_t *end_catch, uint32_t *rethrow) = nullptr;
    /* of throw-expression n (null: a rethrow, only that symbol) */
    bool (*throw_symbols)(void *context, const SemanticNode *n,
                          ThrowSymbols *out) = nullptr;
    /* the std::type_info object of t, 0: none */
    SymbolIndex (*typeinfo_symbol)(void *context, TypeIndex t,
                                   TokenIndex at) = nullptr;
    /* whether a static variable's initializer (semantic node, 0: none) is
       data */
    bool (*static_initialized)(void *context, uint32_t node) = nullptr;
    /* the next object of static storage the initialization of variable owner
       makes, for the prvalue (or, backing, the std::initializer_list's
       array) of semantic node n: its symbol and the function that destroys
       an array's elements (0: none); false: the unit has none */
    bool (*static_temporary)(void *context, EntityIndex owner, uint32_t n,
                             bool backing, uint32_t taken,
                             StaticTemporary *out) = nullptr;
    /* the guard of static variable e; false: it has none */
    bool (*static_guard)(void *context, EntityIndex e,
                         StaticGuard *out) = nullptr;
    /* [ext:gnu_asm_statements] the back end's record of the asm statement
       node n, which the C lowering of the body made; false: none */
    bool (*asm_statement)(void *context, const SemanticNode &n,
                          uint32_t *index) = nullptr;
    /* x86-64's CPU runtime: a table of that many words, or (0) the
       function that fills them */
    SymbolIndex (*cpu_symbol)(void *context, const char *name,
                              uint32_t words) = nullptr;
    /* the C library's memset, 0 if it cannot be declared */
    SymbolIndex (*memset_symbol)(void *context) = nullptr;
    /* [ext:clang_builtin_functions] the C library's nanf (single) or nan,
       0 if it cannot be declared */
    SymbolIndex (*nan_symbol)(void *context, bool single) = nullptr;
    /* the back end's record of an asm statement that reads the thread
       pointer into its one register output; false: the target has none */
    bool (*thread_pointer_asm)(void *context, uint32_t *index) = nullptr;
    /* the no-operation coroutine's frame (two pointers, zero until stored)
       and the function both of them hold */
    bool (*noop_coroutine)(void *context, uint32_t *frame,
                           uint32_t *function) = nullptr;
    /* [ext:gnu_library_builtins] the answer for the call node n, which the C
       lowering of the body made; false: none */
    bool (*object_size)(void *context, const SemanticNode &n,
                        uint64_t *size) = nullptr;
    /* false: the variable has no symbol or wrapper */
    bool (*thread_access)(void *context, EntityIndex e,
                          ThreadAccess *out) = nullptr;
    /* [abi:dynamic_cast] the type_info objects of two classes and
       __dynamic_cast; false: not available */
    bool (*dynamic_cast_symbols)(void *context, TypeIndex source,
                                 TypeIndex target, uint32_t *source_info,
                                 uint32_t *target_info, uint32_t *function,
                                 uint32_t *bad_cast) = nullptr;
    /* the stencil of call node n of builtin e; false: it is not one */
    bool (*stencil)(void *context, const SemanticNode &n, EntityIndex e,
                    Stencil *out) = nullptr;
    /* the stencil of a type-generic vector builtin (a VectorShuffle node of
       kind 15 and up: __builtin_elementwise_fma, ...); false: none */
    bool (*generic_stencil)(void *context, const SemanticNode &n,
                            Stencil *out) = nullptr;
    /* the back end's record of an asm of one instruction: outputs in fixed
       registers, and a register input */
    bool (*machine_asm)(void *context, const char *text, uint32_t outputs,
                        bool input, uint32_t *index) = nullptr;
    void *context = nullptr;
};

/* the function's body as VIR in f (the thread's context, complete and
   canonical); false: why says which construct it does not build yet */
bool build_function(const FunctionRequest &request, vir::Function *f,
                    const char **why);

} // namespace cplusplus::codegen

#endif
