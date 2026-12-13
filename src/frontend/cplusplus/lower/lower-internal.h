/*
 * lower-internal.h: lowering the semantic tree as C's AST (include/frontend/cplusplus/
 * lower.h; doc/PLAN-cxx-sema.md S1d), so that the code generator C uses
 * makes the translation unit's code.
 *
 * The semantic tree has every implicit step explicit, so each node maps to
 * the C node of the same operation; what C has no node for is said with
 * the ones it has:
 *
 *   - a reference is a pointer: a variable of reference type holds the
 *     address of the object it is bound to, a name of it is that address
 *     dereferenced, and binding it takes the address (a prvalue's
 *     temporary is a compound literal of the enclosing block);
 *   - a comparison, ! and the logical operators are int in C, so their
 *     value is converted to bool;
 *   - a condition that declares, and an init-statement, are blocks around
 *     the statement, as the standard's equivalences say;
 *   - a glvalue comma or conditional is the object whose address the C
 *     comma or conditional selects.
 *
 * The C AST takes the analysis's word for every rule: lowering checks
 * nothing.  A construct with no rule here fails the translation unit
 * (lowering_failure); nothing is guessed.
 */
#ifndef VCC_CPLUSPLUS_LOWER_INTERNAL_H
#define VCC_CPLUSPLUS_LOWER_INTERNAL_H

#include "common/int128.h"
#include "../cplusplus-internal.h"
#include "frontend/cplusplus/constant-data.h"
#include "frontend/cplusplus/builtin-registry.h"
#include "frontend/cplusplus/lower.h"
#include "frontend/cplusplus/sema/enum.h"
#include "../vir-build/codegen.h"
#include "frontend/cplusplus/emission-worklist.h"
#include "frontend/cplusplus/definition-policy.h"
#include "frontend/cplusplus/nothrow-inference.h"
#include "frontend/cplusplus/string-literal-data.h"
#include "frontend/cplusplus/symbol-attributes.h"
#include "frontend/cplusplus/symbol-linkage.h"
#include "frontend/cplusplus/basic-type.h"
#include "frontend/cplusplus/call-rules.h"
#include "frontend/cplusplus/raw-object.h"
#include "frontend/cplusplus/c-symbol-table.h"
#include "frontend/cplusplus/class-struct-plan.h"
#include "frontend/cplusplus/symbol-rules.h"
#include "frontend/cplusplus/symbol-visibility.h"
#include "frontend/cplusplus/typeinfo-plan.h"
#include "frontend/cplusplus/vtable-layout.h"

namespace cplusplus::lowering
{

/* while it lives, the nodes built are at this source location */
class Located
{
  public:
    Located(cc::Context *c, SourceLocation location)
        : unit(c), previous(cc::ast_builder_location(c, location))
    {
    }
    ~Located()
    {
        cc::ast_builder_location(unit, previous);
    }
    Located(const Located &) = delete;
    Located &operator=(const Located &) = delete;

  private:
    cc::Context *unit;
    uint32_t previous;
};

/* C nodes said once */
inline uint32_t c_variable(cc::Context *c, uint32_t s, cc::AstQualifiedType t)
{
    return cc::ast_builder_node(c, cc::AstNodeVariable, t, s, 0, 0, 0,
                                cc::AstNodeFlagLvalue);
}

inline uint32_t c_statement(cc::Context *c, uint32_t e)
{
    return cc::ast_builder_node(c, cc::AstNodeExpression,
                                cc::ast_builder_type_basic(cc::AstTypeVoid), e,
                                0, 0, 0, 0);
}

inline uint32_t c_declare(cc::Context *c, uint32_t s, uint32_t init = 0)
{
    return cc::ast_builder_node(c, cc::AstNodeDeclaration,
                                cc::ast_builder_type_basic(cc::AstTypeVoid), s,
                                init, 0, 0, 0);
}

/* an unnamed automatic variable of type t */
inline uint32_t c_local(cc::Context *c, cc::AstQualifiedType t)
{
    return cc::ast_builder_symbol(c, cc::AstSymbolVariable, "", 0, t,
                                  cc::AstStorageAuto, 0, 1);
}

class CLowering : public CSymbolTable, public codegen::UnitServices
{
  public:
    CLowering(SemanticAnalysis &semantics, TokenStream &token_stream,
              cc::Context *unit, int target, const char *main_path, bool rtti,
              bool inlines_hidden, int default_visibility)
        : CSymbolTable(semantics, token_stream, unit, target, inlines_hidden,
                       default_visibility),
          evaluator(semantics), main_path(main_path), rtti(rtti)
    {
        cover_tables();
    }
    bool explicit_instantiations_complete();
    bool translation_unit();
    bool names_unanalysed_class(QualifiedType t) const;

  private:
    /* the same analysis, for a question that evaluates (integer_value): the
       callbacks run one at a time, as the C AST they build requires */
    SemanticAnalysis &evaluator;
    const char *main_path;
    /* -frtti: classes' type_info objects are made */
    bool rtti;
    /* [basic.start.dynamic]: the calls of the functions initializing the
       variables of namespace scope dynamically, in the order of their
       definitions ([basic.start.term]/1: or registering the destruction
       of a constant-initialized one) */
    OwnedArray<uint32_t> initializers;
    /* ... those of constexpr variables, which run before them: a template's
       static members first (static-storage.cpp) */
    OwnedArray<uint32_t> constant_member_initializers, constant_initializers;
    /* ... and those of variables with an init_priority, which run in
       their own functions, by priority ([ext:gnu_attributes]) */
    struct PrioritizedInitializer {
        uint32_t priority;
        uint32_t call;
    };
    OwnedArray<PrioritizedInitializer> prioritized_initializers;
    bool global_initializer(EntityIndex e, bool only_destroy);
    bool dynamic_initialization();
    /* [basic.stc.thread]: a thread_local variable of namespace
       or class scope that code may have to initialize is reached through
       its thread wrapper _ZTW, which runs its initialization function
       _ZTH first (static-storage.cpp) */
    struct ThreadSymbols {
        EntityIndex variable;
        uint32_t wrapper, init;
    };
    OwnedArray<ThreadSymbols> thread_variables;
    /* the temporary _ZGR<name>_ a reference of static storage extends, as
       constant data: its symbol, made once (extended_temporary_data), and
       named by &r in another static initializer */
    struct ExtendedTemporarySymbol {
        EntityIndex reference;
        uint32_t symbol;
        cc::AstQualifiedType type;
    };
    OwnedArray<ExtendedTemporarySymbol> extended_temporaries;
    /* __tls_init and the calls it makes: the ordered ones' initializers
       ([basic.start.dynamic]/7) */
    uint32_t tls_init = 0;
    OwnedArray<uint32_t> tls_calls;
    bool needs_thread_wrapper(EntityIndex e) const;
    bool exports_thread_wrapper(EntityIndex e) const;
    cc::AstQualifiedType thread_result(EntityIndex e, cc::AstQualifiedType t);
    size_t thread_entry(EntityIndex e, TokenIndex at);
    uint32_t thread_symbol(EntityIndex e, const char *prefix,
                           cc::AstQualifiedType f, TokenIndex at);
    uint32_t call_void(uint32_t f);
    /* the function each call_void statement calls: statement nodes rise as
       they are made, so a binary search finds one */
    OwnedArray<uint32_t> called_statements, called_functions;
    uint32_t called_by(uint32_t statement) const;
    uint32_t guarded_by_thread(uint32_t guard,
                               const OwnedArray<uint32_t> &calls);
    bool thread_initializer(EntityIndex e);
    bool thread_initialization();
    /* [basic.start.term], [abi:guards]: the run time's functions and
       __dso_handle, 0 until declared */
    uint32_t memset_function = 0;
    uint32_t nan_function = 0, nanf_function = 0, noop_frame = 0;
    /* the guard variables made, by their entity: a function body lowered
       again (a member template's) defines its guard once */
    OwnedArray<EntityIndex> guarded_entities;
    OwnedArray<uint32_t> guards;
    /* what a static's initialization made, for the VIR builder: a
       temporary of static storage, or (temporary 0) the static array
       itself, with the function that destroys its elements */
    struct StaticStorage {
        EntityIndex owner;
        uint32_t temporary = 0, destroyer = 0;
    };
    OwnedArray<StaticStorage> static_storage;
    /* what the last StaticGuard's temporaries point at */
    OwnedArray<codegen::StaticTemporary> guard_temporaries;
    void static_temporaries_of(EntityIndex e, codegen::StaticGuard *out);
    uint32_t cxa_atexit = 0, cxa_thread_atexit = 0, cxa_dynamic_cast = 0,
             cxa_bad_cast = 0, dso_handle = 0, guard_acquire = 0,
             guard_abort = 0, guard_release = 0, noop_coro_symbol = 0;
    uint32_t
    runtime_call(uint32_t &slot, const char *name, cc::AstQualifiedType result,
                 CheckedSpan<const cc::AstQualifiedType> parameters = {},
                 CheckedSpan<const uint32_t> arguments = {});
    /* __cxa_atexit(d, object, &__dso_handle): d a function of type f */
    uint32_t destructor_registration(uint32_t d, cc::AstQualifiedType f,
                                     uint32_t object,
                                     bool thread_local_var = false);
    uint32_t guard_symbol(EntityIndex e, EntityIndex function, TokenIndex at);
    bool guarded_static_symbols(EntityIndex e);
    uint32_t local_function(const char *name, size_t length);
    /* the class whose initializer list is such a base's */
    EntityIndex data_initialized = 0;
    /* the aggregate object being initialized, for default_member_initializer
       nodes that reference `this` ([dcl.init.aggr]) */
    uint32_t aggregate_object = 0;
    cc::AstQualifiedType aggregate_type = {};
    /* the labels of the function being lowered: identifier, C label */
    struct LabelRecord {
        uint32_t identifier = 0, label = 0;
    };
    OwnedArray<LabelRecord> labels;
    /* lowering a function's body (else a namespace-scope initializer) */
    bool in_function = false;
    /* the body lowered has a call or throw that can throw */
    bool body_may_throw = false;
    /* [except.spec]/5, [except.terminate]/1.4: block of a function that
       cannot throw, with a handler that calls std::terminate */
    /* the std::type_info symbol of the specification's i-th type */
    uint32_t filter_type(const ExceptionSpecification &allowed, uint32_t i,
                         TokenIndex at);
    uint32_t terminate_function = 0;
    /* a call in the body being lowered: one whose callee may throw by its
       type but is a function named directly is kept in throwing_callees,
       which may yet be found not to throw (non_throwing_inference) */
    void note_call_may_throw(EntityIndex callee,
                             QualifiedType function_type) override;
    bool parameter_object_data(uint32_t s, EntityIndex e) override;
    OwnedArray<EntityIndex> throwing_callees;
    /* each lowered definition: whether its body may throw other than
       through its callees, the callees (throw_record_callees[first, first
       + count)) and, for a non-throwing function, its terminate handler
       (the block holding it and the body it guards) */
    struct ThrowRecord : ThrowSummary {
        uint32_t wrapper = 0, guarded = 0;
        /* the C function the body is (0: none) */
        uint32_t symbol = 0;
    };
    OwnedArray<ThrowRecord> throw_records;
    /* the same records for infer_may_throw */
    OwnedArray<ThrowSummary> throw_summaries;
    OwnedArray<EntityIndex> throw_record_callees;
    /* [except.spec]/5: the functions that cannot throw though not declared
       so (no throw, every call to one that cannot either), as LLVM infers
       nounwind; a terminate handler around a body that cannot throw is
       dropped, so the function can be inlined */
    void non_throwing_inference();
    bool deleting_destructor(EntityIndex e, TokenIndex at, bool define);
    /* [abi:vtable]: __cxa_pure_virtual's ([abi:pure-virtual]) */
    uint32_t pure_virtual = 0;
    /* __cxa_deleted_virtual, the slot of a destructor defined as deleted */
    uint32_t deleted_virtual = 0;
    bool tables_elsewhere(EntityIndex k) const;
    uint32_t vtable(EntityIndex k, TokenIndex at);
    /* [abi:rtti]: type t's std::type_info object, the symbol _ZTI <type>
       (the exception lowering's way to a thrown or caught type's: call
       typeinfo_address for the void * a __cxa_throw or a handler's match
       takes).  Defined when the translation unit is its owner (a class's
       with its key function, else weak in every file using it) and declared
       when it is the run-time library's or another file's; 0 and a failure
       without -frtti (clang's -fno-rtti emits none) or for a type with no
       rules yet.  The table of a class's virtual table uses it too */
    uint32_t typeinfo(TypeIndex t, TokenIndex at) override;
    bool typeinfo_internal(TypeIndex t) const;
    bool class_internal(EntityIndex k) const;
    uint32_t typeinfo_class_vtable(const char *name);
    bool fundamental_typeinfos();
    OwnedArray<TypeIndex> typeinfo_types;
    OwnedArray<uint32_t> typeinfo_symbols;
    OwnedArray<cc::AstQualifiedType> typeinfo_arrays;
    /* the library's virtual tables of the type_info classes, by name */
    OwnedArray<const char *> runtime_vtable_names;
    OwnedArray<uint32_t> runtime_vtables;
    cc::AstQualifiedType vtable_type(EntityIndex k);
    /* the address point of class k's virtual table: &vtable[2]
       ([abi:vtable-general]: after the offset to top and the RTTI
       pointer), a void ** */
    uint32_t address_point(EntityIndex k, uint32_t group, TokenIndex at);
    struct TableEntry {
        uint32_t symbol = 0;
        int64_t value = 0;
    };
    void define_table(uint32_t s, const OwnedArray<TableEntry> &entries);
    /* the table's initializer, its symbol s defined with it */
    bool table_definition(const TableSpec &t, uint32_t s, TokenIndex at);
    uint32_t vtt(EntityIndex k, TokenIndex at);
    uint32_t vtt_define(EntityIndex k, uint32_t table, int storage,
                        uint32_t flags, TokenIndex at);
    /* the address of the virtual base v of the object of class k at the
       address p (and again, a second copy of it): it plus
       the vbase offset in its virtual table ([abi:vtable-components]) */
    uint32_t virtual_base_address(uint32_t p, uint32_t again, EntityIndex k,
                                  EntityIndex v, cc::AstQualifiedType t);
    /* lowering a constructor's or destructor's body as one variant
       ([abi:mangling-special-ctor-dtor]): 1 complete object, 2 base object
       (which takes the VTT after this and leaves the virtual bases out),
       0 any other function; its class, its this and its VTT parameter */
    int structor_variant = 0;
    EntityIndex structor_class = 0, structor_this = 0;
    uint32_t vtt_parameter = 0;
    /* the C type of the base object constructor or destructor e of a
       class with virtual bases: (this, VTT, parameters) */
    cc::AstQualifiedType structor_type(EntityIndex e, TokenIndex at) override;
    bool definition_body(EntityIndex e, uint32_t s, int variant);
    /* -fvir-cxx: e's body built as VIR for symbol s too (doc/PLAN-cxx-vir.md);
       false: -fvir-cxx=only and it cannot be */
    bool direct_function(EntityIndex e, uint32_t s, TokenIndex at, int variant,
                         const codegen::Synthesis &made = {});
    bool direct_function_built(EntityIndex e, uint32_t s, TokenIndex at,
                               int variant, const codegen::Synthesis &made);
    /* the array destroyers a function asked for while it was built: built
       after it (one function is built at a time) */
    struct PendingDestroyer {
        uint32_t function, object;
        QualifiedType type;
        TokenIndex at;
        bool per_thread;
    };
    OwnedArray<PendingDestroyer> pending_destroyers;
    /* a function the direct builder does not take: -fvir-report says why,
       -fvir-cxx=only fails */
    void define_static_locals(SemanticIndex n);
    void static_local_symbols(const SemanticNode &n);
    void define_static_locals_in(SemanticIndex n);
    bool direct_declined(EntityIndex e, const char *why, TokenIndex at);
    codegen::SymbolIndex symbol_of(EntityIndex e) override;
    uint32_t location_of(TokenIndex at) override;
    uint32_t variable_of(EntityIndex e) override;
    codegen::SymbolIndex special_symbol_of(EntityIndex e) override;
    bool dynamic_cast_symbols(TypeIndex source, TypeIndex target,
                              uint32_t *source_info, uint32_t *target_info,
                              uint32_t *function, uint32_t *bad_cast) override;
    uint32_t string_of(SemanticIndex node) override;
    bool integer_value(SemanticIndex node, uint64_t *value) override;
    bool source_location(const SemanticNode &n, TokenIndex at,
                         EntityIndex function,
                         codegen::SourceLocationValue *out) override;
    /* the symbol or string the last SourceLocation made, as the code
       generator's reference */
    uint32_t location_reference = 0;
    bool filter_symbols(EntityIndex e, uint32_t *types, uint32_t room,
                        uint32_t *count, uint32_t *unexpected) override;
    bool instrument_symbols(uint32_t *enter, uint32_t *exit) override;
    uint32_t enter_hook = 0, exit_hook = 0;
    codegen::SymbolIndex memset_symbol() override;
    bool global_guard(EntityIndex e, codegen::StaticGuard *out) override;
    /* the access model of a thread-local variable defined here or not */
    int thread_model(bool local) const;
    /* the function s that only calls what the statements call, once per
       thread under the guard byte */
    bool direct_thread_calls(uint32_t s, uint32_t guard,
                             const OwnedArray<uint32_t> &statements);
    /* the function s that destroys the array object of this type */
    bool direct_destroy_array(uint32_t s, uint32_t object, QualifiedType type,
                              TokenIndex at, bool per_thread);
    /* the function s that only calls what the statements call */
    bool direct_calls(uint32_t s, const OwnedArray<uint32_t> &statements);
    codegen::SymbolIndex nan_symbol(bool single) override;
    bool thread_pointer_asm(uint32_t *index) override;
    bool noop_coroutine(uint32_t *frame, uint32_t *function) override;
    bool object_size(const SemanticNode &n, uint64_t *size) override;
    /* [ext:clang_builtin_functions] the function of a no-operation
       coroutine's frame */
    uint32_t noop_coroutine_function();
    /* each __builtin_object_size call lowered, and its C node */
    struct ObjectSizeRecord {
        Optional<const SemanticNode &> node;
        uint32_t made = 0;
    };
    OwnedArray<ObjectSizeRecord> object_sizes;
    bool machine_asm(const char *text, uint32_t outputs, bool input,
                     uint32_t *index) override;
    /* the symbol of the function the direct builder is on */
    uint32_t direct_built = 0;
    bool generic_stencil(const SemanticNode &n, codegen::Stencil *out) override;
    bool stencil(const SemanticNode &n, EntityIndex e,
                 codegen::Stencil *out) override;
    bool thread_access(EntityIndex e, codegen::ThreadAccess *out) override;
    bool static_temporary(EntityIndex owner, SemanticIndex n, bool backing,
                          uint32_t taken,
                          codegen::StaticTemporary *out) override;
    bool static_guard(EntityIndex e, codegen::StaticGuard *out) override;
    uint32_t label_reference(uint32_t identifier) override;
    uint32_t label_address(uint32_t identifier) override;
    bool eh_symbols(uint32_t *personality, uint32_t *begin_catch,
                    uint32_t *terminate, uint32_t *end_catch,
                    uint32_t *rethrow) override;
    bool throw_symbols(Optional<const SemanticNode &> n,
                       codegen::ThrowSymbols *out) override;
    codegen::SymbolIndex cpu_symbol(const char *name, uint32_t words) override;
    struct CpuSymbol {
        const char *name;
        uint32_t symbol;
    };
    OwnedArray<CpuSymbol> cpu_symbols;
    codegen::SymbolIndex typeinfo_symbol(TypeIndex t, TokenIndex at) override;
    codegen::SymbolIndex base_symbol_of(EntityIndex e) override;
    codegen::SymbolIndex vtt_symbol_of(EntityIndex k) override;
    bool sub_vtt(EntityIndex k, EntityIndex b, uint32_t *index) override;
    uint32_t vtt_group(EntityIndex k, uint32_t group) override;
    /* the element of class k's VTT that is the sub-VTT of its base
       subobject b, UINT32_MAX if b takes none; false: not found */
    bool base_sub_vtt(EntityIndex k, EntityIndex b, uint32_t &index) const;
    /* the element of class k's VTT vtable group group is stored from */
    uint32_t vtt_group_index(EntityIndex k, uint32_t group) const;
    codegen::SymbolIndex address_point(EntityIndex k, uint32_t group,
                                       int64_t *offset) override;
    /* [abi:mangling-special-thunks]: the non-virtual thunk of virtual function f that adds
       adjustment to this, declared or (where f is defined) defined */
    /* and the virtual thunk ([abi:mangling-special-thunks] _ZTv): this
       plus adjustment, then plus the vcall offset at vcall bytes from
       the address point of the table it then points to; variant: a
       destructor's (1 complete object, 0 deleting) */
    struct ThunkRecord {
        EntityIndex f = 0;
        int64_t adjustment = 0, vcall = 0;
        int variant = 2;
        uint32_t symbol = 0;
        bool defined = false;
    };
    OwnedArray<ThunkRecord> thunks;
    uint32_t thunk(EntityIndex f, int64_t adjustment, TokenIndex at,
                   int64_t vcall = 0, int variant = 2);
    bool thunk_definitions(EntityIndex f, TokenIndex at);
    bool thunk_body(const ThunkRecord &r, TokenIndex at);
    uint32_t virtual_function(EntityIndex f, uint32_t object, TokenIndex at,
                              uint32_t next = 0);
    /* [stmt.dcl]/2: the automatic objects with a destructor that are in
       scope where the lowering is, in the order they were constructed,
       with the statements a break or continue leaves; in a destructor,
       first the destruction of its class's members and bases
       ([class.dtor]/13), the semantic block in symbol */
    struct ScopeRecord {
        enum class Kind : uint8_t {
            Object,
            Loop,
            Switch,
            Subobjects,
            /* a base or member the constructor has constructed: its
               guard, cleared when the constructor is left normally
               ([except.ctor]/3) */
            Constructed
        } kind = Kind::Object;
        uint32_t symbol = 0;
        /* an object's type: a class or an array of classes */
        QualifiedType object_type;
        /* an object constructed in an operand that may not be evaluated:
           the bool variable set once it is ([class.temporary]/4), 0 if
           none */
        uint32_t flag = 0;
        /* the variable the object is (or whose reference it is bound to,
           [class.temporary]/6): what a goto's target has in scope */
        EntityIndex owner = 0;
        /* a loop whose continue is a goto to continue_label (a for
           statement whose condition declares: [stmt.for]/1 runs the step
           before the condition's variable is destroyed), leaving
           live[continue_mark ..] */
        uint32_t continue_label = 0;
        size_t continue_mark = 0;
        /* with exceptions: the void * variable holding the object's address, a cleanup variable
           whose function destroys the object when an exception unwinds past it ([except.ctor]/1);
           set to null where the lowering destroys the object itself; 0 if none */
        uint32_t guard = 0;
        /* the named return variable, which is the result object: guard
           (set whether or not exceptions are enabled) holds its address
           until a return statement naming it clears it, and every other
           way out of its scope destroys it */
        bool in_result = false;
    };
    OwnedArray<ScopeRecord> live;
    /* [except]: the exception run-time functions, 0 until declared; in a handler, the void *
       variable holding what __cxa_begin_catch returned; per destructor the function that
       destroys the object its guard points to */
    uint32_t call_unexpected_function = 0;
    uint32_t cxa_allocate_exception = 0, cxa_throw = 0, cxa_rethrow = 0,
             cxa_begin_catch = 0, cxa_free_exception = 0;
    uint32_t exception_symbol = 0;
    OwnedArray<EntityIndex> unwind_destructors;
    OwnedArray<uint32_t> unwind_functions;
    /* (parallel to them: the function takes a base object destructor's
       sub-VTT too) */
    OwnedArray<uint8_t> unwind_with_vtt;
    /* (parallel: the elements of the array destroyed, 0 for one object) */
    OwnedArray<uint64_t> unwind_counts;
    /* [except.ctor]/3 for an array part way through its initialization: the
       guard of a pair, the first element and how many are built, which
       partial_array_set stores before each element's initialization */
    struct PartialArray {
        uint32_t pair = 0, guard = 0;
        cc::AstQualifiedType array{};
    };
    /* the unwind_counts value of that function */
    static constexpr uint64_t counted_at_run_time = UINT64_MAX;
    uint32_t cleanup_body(uint32_t f, uint32_t g, uint32_t statement);
    /* the member array whose array_loop is being lowered */
    PartialArray member_array;
    /* a destructor's guards of its subobjects, by the index of their destruction in the
       function_body's c (0: none), which subobject_destructions clears as each begins */
    OwnedArray<uint32_t> destruction_guards;
    void unwind_function_nothrow(uint32_t f, EntityIndex destructor);
    uint32_t unwind_function(EntityIndex destructor, QualifiedType object,
                             TokenIndex at, bool with_vtt = false);
    /* void f(void **g) { if (*g) __cxa_guard_abort(*g); }, 0 until made */
    uint32_t guard_abort_cleanup = 0;
    uint32_t guard_object(uint32_t symbol, QualifiedType object,
                          EntityIndex destructor, TokenIndex at,
                          OwnedArray<uint32_t> &out);
    uint32_t guard_subobject(uint32_t lvalue, QualifiedType object,
                             EntityIndex destructor, TokenIndex at,
                             OwnedArray<uint32_t> &out);
    /* [expr.new]/28: a placement new-expression's arguments kept for its deallocation function, in a
       record of the frame (field 0 the allocated pointer, field 1 + i argument i: a glvalue's address,
       another's value) that the guard points to; while saved_arguments is not empty, expression()
       of one of them reads its field, through saved_frame_pointer (a local of the unwinding
       function) when that is not 0 */
    OwnedArray<SemanticIndex> saved_arguments;
    OwnedArray<cc::AstQualifiedType> saved_types;
    OwnedArray<uint8_t> saved_addresses;
    /* per saved argument: its guard in handed_guards' sense, or 0 */
    OwnedArray<uint32_t> saved_guards;
    /* [except.ctor]/1, [impl.clang] trivial_abi: the guards of the arguments lowered so far that
       the function called destroys, cleared by hand_over_arguments as it is called */
    OwnedArray<uint32_t> handed_guards;
    uint32_t hand_over_arguments(size_t first, OwnedArray<uint32_t> &arguments,
                                 Optional<uint32_t &> callee = {});
    uint32_t saved_frame = 0, saved_frame_pointer = 0;
    cc::AstQualifiedType saved_frame_type = 0;
    /* the declaration lowered now: the owner of what it makes live */
    EntityIndex declaring = 0;
    /* [stmt.dcl]/2 for a goto: per label of the function lowered, the
       automatic variables in scope at it, as identifier, count, then the
       variables; made at the function's first goto */
    OwnedArray<uint32_t> label_paths;
    /* for each element of the array in symbol s (type array, elements of
       type element), first to last or last to first: a call of special
       member e on its address (a construct's arguments, each element's
       own evaluation of them, [dcl.fct.default]/9) */
    uint32_t counted_loop(uint32_t i, cc::AstQualifiedType t, uint32_t count,
                          bool reverse, uint32_t body);
    uint32_t each_element(uint32_t s, cc::AstQualifiedType array,
                          cc::AstQualifiedType element, uint64_t bound,
                          EntityIndex e, TokenIndex at);

    const SemanticNode &node(SemanticIndex n) const
    {
        return analysis.semantics[n];
    }
    bool is_glvalue(const SemanticNode &n) const
    {
        return n.category != ValueCategory::Prvalue;
    }

    uint32_t variable_bound(SemanticIndex bound) override;
    /* the function whose definition a block-scope entity is in, 0 if none */
    EntityIndex enclosing_function(EntityIndex e) const
    {
        return cplusplus::enclosing_function(analysis.entity_table, e);
    }
    /* the function a member of a local class (or of a class nested in
       one) is in, 0 for any other entity */
    EntityIndex local_class_function(EntityIndex e) const
    {
        return next_enclosing_function(analysis.entity_table, e);
    }
    /* [impl.clang] visibility (STV_*): what a visibility attribute of k,
       or of the nearest class (when classes) or namespace around it,
       says; -1: none */
    /* a type's: its class's or enumeration's (attributed, else
       -fvisibility='s), restricted by its template arguments'; a
       pointer's, reference's or array's is its operand's */
    /* the most restrictive of the type arguments of specialization k's */
    /* entity e's symbol s: its visibility attribute, the class's and
       namespace's around it, -fvisibility-inlines-hidden, its template
       arguments' (and its classes'); s's visibility when one decides */
    /* class k's virtual table, VTT or type_info object s: the class's */
    /* a constructor or destructor called: its symbol for a call */
    uint32_t special_callee(EntityIndex e, TokenIndex at);
    bool trivial_default_constructor_entity(EntityIndex e) const;
    /* a call of the constructor or destructor e on the object at the
       address object, with the arguments; with a VTT argument, of its
       base object variant */
    uint32_t special_call(EntityIndex e, uint32_t object,
                          CheckedSpan<const uint32_t> arguments, TokenIndex at,
                          uint32_t vtt_argument = 0);
    /* whether e is a constructor or destructor of a class with virtual
       bases ([abi:mangling-special-ctor-dtor]: its variants differ) */
    bool with_virtual_bases(EntityIndex e) const override;
    /* the complete object variant of e, a constructor or destructor of a
       class with virtual bases; of an inline one, made once called */
    bool complete_variant(EntityIndex e);
    bool complete_variants();
    /* while it lives: the pointer new or delete holds (a variable of type
       t) and the element count array_count reads */
    struct Allocation {
        CLowering &l;
        uint32_t symbol, count;
        cc::AstQualifiedType type;
        Allocation(CLowering &l, uint32_t s, cc::AstQualifiedType t, uint32_t k)
            : l(l), symbol(l.allocated_symbol), count(l.count_symbol),
              type(l.allocated_type)
        {
            l.allocated_symbol = s;
            l.allocated_type = t;
            l.count_symbol = k;
        }
        ~Allocation()
        {
            l.allocated_symbol = symbol;
            l.allocated_type = type;
            l.count_symbol = count;
        }
    };
    /* the class or array of classes type: its innermost element type in
       element, and that class's destructor (0 if none or not a class) */
    EntityIndex element_destructor(QualifiedType type,
                                   QualifiedType &element) const;
    /* the number of elements of type element in an array type (an array
       of arrays too), 0 if type is not an array */
    uint64_t element_count(QualifiedType type, QualifiedType element) const
    {
        if (type == element || !analysis.size_of_type(element))
            return 0;
        return analysis.size_of_type(type) / analysis.size_of_type(element);
    }
    /* [basic.start.term]/1: the destruction of the static object e (an
       array's elements, last first, by a function of its own) registered
       with __cxa_atexit, appended to out */
    void static_destruction(EntityIndex e, OwnedArray<uint32_t> &out,
                            TokenIndex at);
    /* [impl.clang]: a function lowering makes, named as LLVM names a
       clash: base, then base.N with one counter for the module */
    OwnedArray<const char *> generated_names;
    unsigned generated_suffix = 0;
    uint32_t generated_function(const char *base);
    /* [dcl.stc]/8: the class or array of classes type has a mutable
       subobject (a const object of it is not in read-only memory) */
    /* [expr.new], [expr.delete]: the pointer the enclosing new_object or
       delete_object holds (a variable of type allocated_type) */
    uint32_t allocated_symbol = 0;
    cc::AstQualifiedType allocated_type = {};
    /* [abi:array-cookies]: the element count array_count reads */
    uint32_t count_symbol = 0;
    /* the index (a long variable) of the innermost enclosing array_loop,
       which array_index reads */
    uint32_t array_index_symbol = 0;
    /* [class.temporary]: the arguments' temporaries of the full-expression
       lowered now (collecting): their declarations, constructed where
       their argument is, and their destructor calls, run after it */
    bool collecting = false;
    /* [dcl.init]/17.6.1: the prvalue whose result object is the object
       being initialized (a declared variable, a returned value, an
       argument's temporary), and whether expression() is at it now */
    SemanticIndex result_object;
    /* [class.cdtor]: while a constant's base subobject is lowered, the
       class of the complete object, whose virtual table its virtual
       table pointer addresses, and the subobject's offset in it */
    EntityIndex vptr_class = 0;
    uint64_t vptr_offset = 0;
    bool at_result_object = false;
    /* [class.copy.elision]/1.1: the automatic variable every return
       statement of the function lowered returns, constructed in the
       result object (clang's NRVO), 0 if none */
    EntityIndex named_return = 0;
    /* the return type of a function that returns a class by address, which
       is built in the result object (AST_NODE_RESULT_OBJECT); none (0)
       for another */
    QualifiedType returned_in_place;
    /* ... in this local, where the result is C's return value */
    uint32_t result_local = 0;
    uint32_t function_symbol = 0;
    /* the temporary's destructor call, in destructions */
    /* [class.temporary]/6: the prvalue whose temporary lives as long as
       the reference it initializes (a declared variable's), not to the
       end of the full-expression */
    Optional<const SemanticNode &> extended_temporary;
    /* the same for the reference members an aggregate's braced list
       initializes */
    OwnedArray<const SemanticNode *> extended_members;
    /* [dcl.init.list]/6: the backing array of the std::initializer_list a
       variable is (or is bound to by reference): the array's initializer,
       none if init makes none */
    Optional<const SemanticNode &> backing_array(SemanticIndex init) const;
    /* ... of a variable of static storage being initialized: its array
       has static storage too */
    Optional<const SemanticNode &> static_backing;
    void declare_atexit(bool thread_local_var);
    uint32_t reference_temporary_symbol(cc::AstQualifiedType t, TokenIndex at);
    /* [basic.stc.static]: the namespace-scope variable whose dynamic
       initialization is being lowered and the initializer's root node: a
       prvalue bound to the reference initialized there has static storage
       ([class.temporary]/6), _ZGR<name>_ */
    EntityIndex static_owner = 0;
    SemanticIndex static_root;
    /* the temporaries of static_owner named so far (the discriminator of
       the next one's symbol, itanium_reference_temporary_name) */
    uint32_t static_temporaries = 0;
    /* the glvalue of that reference is being lowered: a temporary under it
       would be automatic, not extended */
    bool static_glvalue = false;
    uint32_t static_temporary(const SemanticNode &n,
                              cc::AstQualifiedType pointer);
    uint32_t extended_temporary_data(EntityIndex e, SemanticIndex binding);
    bool temporary_data(uint32_t s, EntityIndex e, QualifiedType type,
                        SemanticIndex prvalue);
    uint32_t extended_member_data(EntityIndex e, SemanticIndex binding,
                                  SemanticIndex whole);
    uint32_t destruction(uint32_t s, QualifiedType object_type, TokenIndex at);
    unsigned conditional_depth = 0;
    OwnedArray<uint32_t> temporaries, destructions;
    /* the full-expression e: its temporaries' declarations in before,
       their destruction in after */
    /* collecting the temporaries of a full-expression, from collect() to
       collected(): their declarations in before, their destruction in
       after */
    struct Collection {
        bool outer = false, outer_in_block = false;
        size_t first = 0, first_destruction = 0;
    };
    /* the temporaries collected go to the items of a block (not into an
       expression): the walker sees a guard declared there
       ([except.ctor]/1: guard_temporary) */
    bool temporaries_in_block = false;

    /* expressions */
    uint32_t make(int op, cc::AstQualifiedType t, uint32_t a, uint32_t b,
                  uint32_t c_, uint16_t aux, uint8_t flags)
    {
        return cc::ast_builder_node(c, op, t, a, b, c_, aux, flags);
    }
    uint32_t cast(uint32_t operand, cc::AstQualifiedType to, int kind)
    {
        return make(cc::AstNodeCast, to, operand, 0, 0,
                    static_cast<uint16_t>(kind), 0);
    }
    uint32_t dereference(uint32_t p, cc::AstQualifiedType t)
    {
        return make(cc::AstNodeDereference, t, p, 0, 0, 0,
                    cc::AstNodeFlagLvalue);
    }
    uint32_t assign(cc::AstQualifiedType t, uint32_t a, uint32_t b)
    {
        return make(cc::AstNodeAssign, t, a, b, 0, 0, 0);
    }
    uint32_t comma(cc::AstQualifiedType t, uint32_t a, uint32_t b)
    {
        return make(cc::AstNodeComma, t, a, b, 0, 0, 0);
    }
    template <typename Initialize>
    uint32_t statement_expression(cc::AstQualifiedType t, uint32_t block_node)
    {
        return make(cc::AstNodeStatementExpression, t, block_node, 0, 0, 0, 0);
    }
    uint32_t if_statement(uint32_t cond, uint32_t then, uint32_t otherwise)
    {
        return cc::ast_builder_node(c, cc::AstNodeIf, void_type, cond, then,
                                    otherwise, 0, 0);
    }
    uint32_t block(const OwnedArray<uint32_t> &items)
    {
        return block(items.data(), items.size());
    }
    uint32_t block()
    {
        return block(OwnedArray<uint32_t>());
    }
    cc::AstQualifiedType type_of(uint32_t n);
    uint32_t truth(uint32_t value);
    uint32_t to_ptrdiff(uint32_t integer);
    /* whether discard's operand is a discarded-value expression as written */
    bool materialize_discarded = false;
    uint32_t member_access(const SemanticNode &n, uint32_t object);
    uint32_t address_of(uint32_t lvalue, cc::AstQualifiedType pointer);
    /* [ext:clang_source_location] __builtin_FILE() and the others, and the
       default argument whose are those of the call that uses it (the call,
       and the function it is in, while the argument is lowered) */
    uint32_t SourceLocation(const SemanticNode &n);
    /* -Wpsabi's places (lower/psabi.cpp): of a definition's result and
       parameters, and of a call */
    void psabi_definition(EntityIndex e, uint32_t s, const SemanticNode &body,
                          const OwnedArray<uint32_t> &parameters);
    void psabi_constructor_call(TokenIndex at, uint32_t call);
    bool psabi_call_wanted(uint32_t call) const;
    TokenIndex name_before(TokenIndex at) const;
    TokenIndex type_specifier_token(TokenIndex at) const;
    TokenIndex parameter_token(EntityIndex e, TokenIndex first,
                               TokenIndex end) const;
    TokenIndex call_site_at = 0;
    EntityIndex call_site_function = 0;
    /* [impl.clang] one __builtin_source_location() object per content */
    struct EmittedSourceLocation {
        const char *file;
        uint32_t line;
        uint32_t column;
        EntityIndex function;
        uint32_t symbol;
    };
    OwnedArray<EmittedSourceLocation> source_locations;
    /* pointers to members ([dcl.mptr], [abi:member-pointers]) */
    /* [abi:member-function-pointers]: x86-64 has the generic
       representation (a virtual function's ptr is its vtable offset plus
       one, adj the this adjustment), arm64 the 32-bit ARM one: this is
       how many bits of adj the virtual flag takes there */
    int member_function_adj_shift() const
    {
        if (PP_IS_X86_64(target_id))
            return 0;
        return 1;
    }
    uint32_t null_member_pointer(QualifiedType t, TokenIndex at);
    uint32_t member_function_pointer_of(uint32_t ptr, uint32_t adj,
                                        TokenIndex at);
    /* a value read more than once: lowered again when that has no effect,
       else held in a temporary of the full-expression */
    struct Reread {
        SemanticIndex node;
        uint32_t symbol = 0;
        cc::AstQualifiedType type = 0;
    };
    bool static_zero_initialization(const Entity &x, uint32_t s, TokenIndex at);
    uint32_t zero_with_null_members(QualifiedType t, TokenIndex at);
    void address_taken(uint32_t lvalue);

    /* detached: the record alone (its template, constraints and clobbers),
       for the direct builder's inlined copy of a body this lowering did not
       walk; the operands are the builder's own */
    uint32_t asm_statement(const SemanticNode &n);
    /* each asm statement lowered, and the code generator's record of it */
    struct AsmRecord {
        Optional<const SemanticNode &> node;
        uint32_t index = 0;
    };
    OwnedArray<AsmRecord> asm_records;
    bool asm_statement(const SemanticNode &n, uint32_t *index) override;
    bool unreached_static(const SemanticNode &n);
    /* the statements of a condition that does not declare: none */
    OwnedArray<uint32_t> no_statements;
    uint32_t block(const uint32_t *items, uint32_t count);
    uint32_t label(uint32_t identifier);
    bool function_definition(EntityIndex e);
    /* an inline function, a static one of a system header, or a member of
       an implicit instantiation ([temp.inst]/4: instantiated where used),
       that cannot be lowered is dropped, and a use of it refused: clang
       emits none that nothing uses (<immintrin.h> defines hundreds over
       builtins vcc lacks); one a use already named is not */
    bool function_definition_or_drop(EntityIndex e);
    /* the unit's emission order: which functions a use made symbols of
       (symbol(), not declaring), the functions that wait for one and the
       structor variants made once called */
    /* [basic.def.odr]/11: the inline functions the analysis did not find
       needed wait in the worklist, lowered at the end only if a lowered
       definition uses them (lower_waiting_functions) */
    bool lowering_waiting = false;
    bool lower_waiting_functions();
    bool variable_definition(EntityIndex e);
    bool raw_object(uint32_t s, QualifiedType object, SemanticIndex definition,
                    EntityIndex variable);
    bool raw_data_set(uint32_t s, const RawObject &raw);
    uint32_t wide_integer(QualifiedType t, common::UInt128 v);
    bool needs_run_time(SemanticIndex n) const;
};

/* the C token of an operator, and whether it is a comparison
   (operators-and-calls.cpp) */
int c_operator(PreprocessingOpOrPunc op);
bool is_comparison(int op);

} // namespace cplusplus::lowering

#endif
