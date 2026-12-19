/*
 * emit-internal.h: the C emitter (CEmitter) of a translation unit: the C
 * AST's symbols, definitions and data that the direct VIR builder and the
 * code generator read (include/frontend/cplusplus/emit-unit.h;
 * doc/PLAN-cxx-emit.md), on top of CSymbolTable and CTypeTable.  The
 * function bodies are the direct builder's (vir-build/); a construct with
 * no rule here fails the translation unit (lowering_failure), nothing is
 * guessed.
 */
#ifndef VCC_CPLUSPLUS_EMIT_INTERNAL_H
#define VCC_CPLUSPLUS_EMIT_INTERNAL_H

#include "common/int128.h"
#include "../cplusplus-internal.h"
#include "frontend/cplusplus/constant-data.h"
#include "frontend/cplusplus/builtin-registry.h"
#include "frontend/cplusplus/emit-unit.h"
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

namespace cplusplus::emission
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

/* an unnamed automatic variable of type t */
inline uint32_t c_local(cc::Context *c, cc::AstQualifiedType t)
{
    return cc::ast_builder_symbol(c, cc::AstSymbolVariable, "", 0, t,
                                  cc::AstStorageAuto, 0, 1);
}

class CEmitter : public CSymbolTable, public codegen::UnitServices
{
  public:
    CEmitter(SemanticAnalysis &semantics, TokenStream &token_stream,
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
    bool global_initializer(sema::Declared e, bool only_destroy);
    bool dynamic_initialization();
    /* [basic.stc.thread]: a thread_local variable of namespace
       or class scope that code may have to initialize is reached through
       its thread wrapper _ZTW, which runs its initialization function
       _ZTH first (static-storage.cpp) */
    struct ThreadSymbols {
        sema::Variable variable;
        uint32_t wrapper{}, init{};
    };
    OwnedArray<ThreadSymbols> thread_variables;
    /* the temporary _ZGR<name>_ a reference of static storage extends, as
       constant data: its symbol, made once (extended_temporary_data), and
       named by &r in another static initializer */
    struct ExtendedTemporarySymbol {
        sema::Variable reference;
        uint32_t symbol{};
        cc::AstQualifiedType type{};
        /* a member of the temporary: its offset */
        int64_t addend{};
    };
    OwnedArray<ExtendedTemporarySymbol> extended_temporaries;
    /* the objects of static storage the builder made for a static's
       initialization, by owner and position: a function built again (the
       conditional temporaries' flags) asks for the same ones */
    struct MadeStaticTemporary {
        EntityIndex owner;
        uint32_t taken{};
        codegen::StaticTemporary made;
    };
    OwnedArray<MadeStaticTemporary> made_static_temporaries;
    /* __tls_init and the calls it makes: the ordered ones' initializers
       ([basic.start.dynamic]/7) */
    uint32_t tls_init = 0;
    OwnedArray<uint32_t> tls_calls;
    /* the target's C++ ABI: the names of the unit's symbols */
    AbiNames abi() const
    {
        return {.analysis = analysis, .tokens = tokens};
    }
    bool needs_thread_wrapper(sema::Declared e);
    bool exports_thread_wrapper(sema::Declared e);
    cc::AstQualifiedType thread_result(sema::Declared e,
                                       cc::AstQualifiedType t);
    size_t thread_entry(sema::Declared e, TokenIndex at);
    uint32_t thread_symbol(sema::Declared e, const char *prefix,
                           cc::AstQualifiedType f, TokenIndex at);
    void mark_used(const OwnedArray<uint32_t> &callees);
    bool thread_initializer(sema::Declared e);
    bool thread_initialization();
    /* [basic.start.term], [abi:guards]: the run time's functions and
       __dso_handle, 0 until declared */
    uint32_t memset_function = 0;
    uint32_t nan_function = 0, nanf_function = 0, noop_frame = 0;
    /* the guard variables made, by their entity: a function body lowered
       again (a member template's) defines its guard once */
    OwnedArray<sema::Declared> guarded_entities;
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
    void static_temporaries_of(sema::Declared e, codegen::StaticGuard *out);
    uint32_t cxa_atexit = 0, cxa_thread_atexit = 0, cxa_dynamic_cast = 0,
             cxa_bad_cast = 0, dso_handle = 0, guard_acquire = 0,
             guard_abort = 0, guard_release = 0, noop_coro_symbol = 0;
    void
    runtime_symbol(uint32_t &slot, const char *name,
                   cc::AstQualifiedType result,
                   CheckedSpan<const cc::AstQualifiedType> parameters = {});
    uint32_t guard_symbol(sema::Declared e, sema::Function function,
                          TokenIndex at);
    bool guarded_static_symbols(sema::Declared e);
    uint32_t local_function(const char *name, size_t length);
    /* the aggregate object being initialized, for default_member_initializer
       nodes that reference `this` ([dcl.init.aggr]) */
    uint32_t aggregate_object = 0;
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
    /* a call in the body being lowered: one whose callee may throw by its
       type but is a function named directly is kept in throwing_callees,
       which may yet be found not to throw (non_throwing_inference) */
    void note_call_may_throw(Optional<sema::Function> callee,
                             QualifiedType function_type) override;
    bool parameter_object_data(uint32_t s, EntityIndex e) override;
    OwnedArray<sema::Function> throwing_callees;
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
    OwnedArray<sema::Function> throw_record_callees;
    /* [except.spec]/5: the functions that cannot throw though not declared
       so (no throw, every call to one that cannot either), as LLVM infers
       nounwind; a terminate handler around a body that cannot throw is
       dropped, so the function can be inlined */
    void non_throwing_inference();
    bool deleting_destructor(sema::Declared e, TokenIndex at, bool define);
    /* [abi:vtable]: __cxa_pure_virtual's ([abi:pure-virtual]) */
    uint32_t pure_virtual = 0;
    /* __cxa_deleted_virtual, the slot of a destructor defined as deleted */
    uint32_t deleted_virtual = 0;
    bool tables_elsewhere(sema::Class k) const;
    uint32_t vtable(sema::Class k, TokenIndex at);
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
    bool class_internal(sema::Class k) const;
    uint32_t typeinfo_class_vtable(const char *name);
    bool fundamental_typeinfos();
    OwnedArray<TypeIndex> typeinfo_types;
    OwnedArray<uint32_t> typeinfo_symbols;
    OwnedArray<cc::AstQualifiedType> typeinfo_arrays;
    /* the library's virtual tables of the type_info classes, by name */
    OwnedArray<const char *> runtime_vtable_names;
    OwnedArray<uint32_t> runtime_vtables;
    cc::AstQualifiedType vtable_type(sema::Class k);
    /* the address point of class k's virtual table: &vtable[2]
       ([abi:vtable-general]: after the offset to top and the RTTI
       pointer), a void ** */
    uint32_t address_point(sema::Class k, uint32_t group, TokenIndex at);
    struct TableEntry {
        uint32_t symbol = 0;
        int64_t value = 0;
    };
    void define_table(uint32_t s, const OwnedArray<TableEntry> &entries);
    /* the table's initializer, its symbol s defined with it */
    bool table_definition(const TableSpec &t, uint32_t s, TokenIndex at);
    uint32_t vtt(sema::Class k, TokenIndex at);
    uint32_t vtt_define(sema::Class k, uint32_t table, int storage,
                        uint32_t flags, TokenIndex at);
    /* lowering a constructor's or destructor's body as one variant
       ([abi:mangling-special-ctor-dtor]): 1 complete object, 2 base object
       (which takes the VTT after this and leaves the virtual bases out),
       0 any other function; its class, its this and its VTT parameter */
    int structor_variant = 0;
    EntityIndex structor_this;
    uint32_t vtt_parameter = 0;
    /* the C type of the base object constructor or destructor e of a
       class with virtual bases: (this, VTT, parameters) */
    cc::AstQualifiedType structor_type(EntityIndex e, TokenIndex at) override;
    bool definition_body(sema::Declared e, uint32_t s, int variant);
    /* -fvir-cxx: e's body built as VIR for symbol s too (doc/PLAN-cxx-vir.md);
       false: -fvir-cxx=only and it cannot be */
    bool direct_function(EntityIndex e, uint32_t s, TokenIndex at, int variant,
                         const codegen::Synthesis &made = {});
    bool direct_function_built(EntityIndex e, uint32_t s, TokenIndex at,
                               int variant, const codegen::Synthesis &made);
    /* the array destroyers a function asked for while it was built: built
       after it (one function is built at a time) */
    struct PendingDestroyer {
        uint32_t function{}, object{};
        QualifiedType type;
        TokenIndex at;
        bool per_thread{};
    };
    OwnedArray<PendingDestroyer> pending_destroyers;
    /* a function the direct builder does not take: -fvir-report says why,
       -fvir-cxx=only fails */
    void define_static_locals(SemanticIndex n);
    void static_local_symbols(const SemanticNode &n);
    void define_static_locals_in(SemanticIndex n);
    bool direct_declined(Optional<sema::Declared> e, const char *why,
                         TokenIndex at);
    codegen::SymbolIndex symbol_of(sema::Declared e) override;
    void keep_symbol(codegen::SymbolIndex s) override;
    bool has_rtti() const override
    {
        return rtti;
    }
    codegen::SymbolIndex vcall_thunk_of(sema::Function f) override;
    uint32_t location_of(TokenIndex at) override;
    uint32_t variable_of(sema::Declared e) override;
    codegen::SymbolIndex special_symbol_of(sema::Function e) override;
    bool dynamic_cast_symbols(TypeIndex source, TypeIndex target,
                              uint32_t *source_info, uint32_t *target_info,
                              uint32_t *function, uint32_t *bad_cast) override;
    uint32_t string_of(SemanticIndex node) override;
    bool integer_value(SemanticIndex node, uint64_t *value) override;
    bool source_location(const SemanticNode &n, TokenIndex at,
                         Optional<sema::Function> function,
                         codegen::SourceLocationValue *out) override;
    /* the symbol or string the last SourceLocation made, as the code
       generator's reference */
    uint32_t location_reference = 0;
    bool filter_symbols(sema::Function e, uint32_t *types, uint32_t room,
                        uint32_t *count, uint32_t *unexpected) override;
    bool instrument_symbols(uint32_t *enter, uint32_t *exit) override;
    uint32_t enter_hook = 0, exit_hook = 0;
    codegen::SymbolIndex memset_symbol() override;
    bool global_guard(sema::Declared e, codegen::StaticGuard *out) override;
    /* the access model of a thread-local variable defined here or not */
    int thread_model(bool local) const;
    /* the function s that only calls what the statements call, once per
       thread under the guard byte */
    bool direct_thread_calls(uint32_t s, uint32_t guard,
                             const OwnedArray<uint32_t> &callees);
    /* the function s that destroys the array object of this type */
    bool direct_destroy_array(uint32_t s, uint32_t object, QualifiedType type,
                              TokenIndex at, bool per_thread);
    /* the function s that only calls what the statements call */
    bool direct_calls(uint32_t s, const OwnedArray<uint32_t> &callees);
    codegen::SymbolIndex nan_symbol(bool single) override;
    bool thread_pointer_asm(uint32_t *index) override;
    bool system_register_asm(const char *name, uint32_t *index) override;
    bool plain_asm(const char *text, uint32_t inputs, uint32_t vector_mask,
                   uint32_t *index) override;
    bool noop_coroutine(uint32_t *frame, uint32_t *function) override;
    bool coroutine_parts(EntityIndex f, uint32_t *resume, uint32_t *destroy,
                         uint64_t *frame_bytes, uint32_t *frame_align,
                         uint64_t *shared_end) override;
    void coroutine_frame_size(EntityIndex f, uint64_t bytes, uint32_t align,
                              uint64_t shared_end) override;
    /* [dcl.fct.def.coroutine] a coroutine's resume and destroy functions,
       built before the function itself, which allocates the frame they
       size (vir-build/coroutines.cpp) */
    bool coroutine_definitions(EntityIndex e, TokenIndex at);
    struct CoroutineFunctions {
        EntityIndex function;
        uint32_t resume = 0, destroy = 0;
        uint64_t frame_bytes = 0;
        uint32_t frame_align = 16;
        uint64_t shared_end = 0;
    };
    OwnedArray<CoroutineFunctions> coroutine_functions;
    Optional<CoroutineFunctions &> coroutine_function(EntityIndex f);
    bool object_size(const SemanticNode &n, uint64_t *size) override;
    int strict_flex_arrays() override;
    bool function_has_x86_feature(codegen::SymbolIndex function,
                                  const char *name) override;
    /* [ext:clang_builtin_functions] the function of a no-operation
       coroutine's frame */
    uint32_t noop_coroutine_function();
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
    bool stencil(const SemanticNode &n, sema::Function e,
                 codegen::Stencil *out) override;
    bool thread_access(sema::Declared e, codegen::ThreadAccess *out) override;
    bool static_temporary(sema::Declared owner, SemanticIndex n, bool backing,
                          uint32_t taken,
                          codegen::StaticTemporary *out) override;
    bool static_guard(sema::Declared e, codegen::StaticGuard *out) override;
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
    codegen::SymbolIndex base_symbol_of(sema::Function e) override;
    codegen::SymbolIndex vtt_symbol_of(sema::Class k) override;
    bool sub_vtt(sema::Class k, sema::Base b, uint32_t *index) override;
    uint32_t vtt_group(sema::Class k, uint32_t group) override;
    /* the element of class k's VTT that is the sub-VTT of its base
       subobject b, UINT32_MAX if b takes none; false: not found */
    bool base_sub_vtt(sema::Class k, sema::Base b, uint32_t &index) const;
    /* the element of class k's VTT vtable group group is stored from */
    uint32_t vtt_group_index(sema::Class k, uint32_t group) const;
    codegen::SymbolIndex address_point(sema::Class k, uint32_t group,
                                       int64_t *offset) override;
    /* [abi:mangling-special-thunks]: the non-virtual thunk of virtual function f that adds
       adjustment to this, declared or (where f is defined) defined */
    /* and the virtual thunk ([abi:mangling-special-thunks] _ZTv): this
       plus adjustment, then plus the vcall offset at vcall bytes from
       the address point of the table it then points to; variant: a
       destructor's (1 complete object, 0 deleting) */
    struct ThunkRecord {
        sema::Function f;
        /* result: what a covariant one adds to f's */
        int64_t adjustment = 0, vcall = 0, result = 0;
        int variant = 2;
        uint32_t symbol = 0;
        bool defined = false;
        /* a thunk a table needs, to be built after the function now built */
        bool deferred = false;
        TokenIndex at = 0;
    };
    OwnedArray<ThunkRecord> thunks;
    uint32_t thunk(sema::Function f, int64_t adjustment, TokenIndex at,
                   int64_t vcall = 0, int variant = 2, int64_t result = 0);
    bool thunk_definitions(sema::Function f, TokenIndex at);
    uint32_t vcall_thunk(sema::Function f, TokenIndex at);
    bool vcall_thunk_definitions();
    bool thunk_body(const ThunkRecord &r, TokenIndex at);
    bool define_table_thunk(uint32_t s, TokenIndex at);
    bool table_thunk_definitions();
    /* [except]: the exception run-time functions, 0 until declared; in a handler, the void *
       variable holding what __cxa_begin_catch returned; per destructor the function that
       destroys the object its guard points to */
    uint32_t call_unexpected_function = 0;
    uint32_t cxa_allocate_exception = 0, cxa_throw = 0, cxa_rethrow = 0,
             cxa_begin_catch = 0, cxa_free_exception = 0;
    /* the declaration lowered now: the owner of what it makes live */
    EntityIndex declaring;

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
        return analysis.index_of(analysis.declared_of(e).enclosing_function());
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
    uint32_t special_callee(sema::Declared e, TokenIndex at);
    /* whether e is a constructor or destructor of a class with virtual
       bases ([abi:mangling-special-ctor-dtor]: its variants differ) */
    bool with_virtual_bases(EntityIndex e) const override;
    /* the complete object variant of e, a constructor or destructor of a
       class with virtual bases; of an inline one, made once called */
    bool complete_variant(sema::Declared e);
    bool complete_variants();
    /* the class or array of classes type: its innermost element type in
       element, and that class's destructor (0 if none or not a class) */
    Optional<sema::Function> element_destructor(QualifiedType type,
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
       with __cxa_atexit, registered */
    void static_destruction(sema::Declared e, TokenIndex at);
    /* [impl.clang]: a function lowering makes, named as LLVM names a
       clash: base, then base.N with one counter for the module */
    OwnedArray<const char *> generated_names;
    unsigned generated_suffix = 0;
    uint32_t generated_function(const char *base);
    /* [dcl.init]/17.6.1: the prvalue whose result object is the object
       being initialized (a declared variable, a returned value, an
       argument's temporary), and whether expression() is at it now */
    SemanticIndex result_object;
    /* the temporary's destructor call, in destructions */
    /* the same for the reference members an aggregate's braced list
       initializes */
    OwnedArray<const SemanticNode *> extended_members;
    void declare_atexit(bool thread_local_var);
    uint32_t reference_temporary_symbol(cc::AstQualifiedType t, TokenIndex at);
    /* [basic.stc.static]: the namespace-scope variable whose dynamic
       initialization is being lowered and the initializer's root node: a
       prvalue bound to the reference initialized there has static storage
       ([class.temporary]/6), _ZGR<name>_ */
    Optional<sema::Declared> static_owner;
    SemanticIndex static_root;
    /* the temporaries of static_owner named so far (the discriminator of
       the next one's symbol, itanium_reference_temporary_name) */
    uint32_t static_temporaries = 0;
    uint32_t static_temporary(const SemanticNode &n,
                              cc::AstQualifiedType pointer);
    /* the address of an extended temporary's data: a symbol and an offset */
    struct DataAddress {
        uint32_t symbol = 0;
        int64_t addend = 0;
    };
    DataAddress extended_temporary_data(sema::Declared e,
                                        SemanticIndex binding);
    DataAddress extended_member_data(sema::Declared e, SemanticIndex binding,
                                     SemanticIndex whole);
    OwnedArray<uint32_t> temporaries, destructions;
    /* the full-expression e: its temporaries' declarations in before,
       their destruction in after */

    /* expressions */
    /* [ext:clang_source_location] __builtin_FILE() and the others, and the
       default argument whose are those of the call that uses it (the call,
       and the function it is in, while the argument is lowered) */
    bool source_location(const SemanticNode &n);
    /* -Wpsabi's places (lower/psabi.cpp): of a definition's result and
       parameters, and of a call */
    void psabi_definition(sema::Declared e, uint32_t s,
                          const SemanticNode &body,
                          const OwnedArray<uint32_t> &parameters);
    TokenIndex type_specifier_token(TokenIndex at) const;
    TokenIndex parameter_token(Optional<sema::Declared> e, TokenIndex first,
                               TokenIndex end) const;
    TokenIndex call_site_at;
    Optional<sema::Declared> call_site_function;
    /* [impl.clang] one __builtin_source_location() object per content */
    struct EmittedSourceLocation {
        const char *file{};
        uint32_t line{};
        uint32_t column{};
        EntityIndex function;
        uint32_t symbol{};
    };
    OwnedArray<EmittedSourceLocation> source_locations;
    /* pointers to members ([dcl.mptr], [abi:member-pointers]) */
    bool static_zero_initialization(sema::Declared e, uint32_t s,
                                    TokenIndex at);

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
    bool psabi_call(codegen::SymbolIndex caller, codegen::SymbolIndex callee,
                    TokenIndex at, QualifiedType value_type,
                    bool result) override;
    void psabi_reference(codegen::SymbolIndex caller,
                         codegen::SymbolIndex callee) override;
    bool unreached_static(const SemanticNode &n);
    uint32_t label(uint32_t identifier);
    bool function_definition(sema::Declared e);
    /* an inline function, a static one of a system header, or a member of
       an implicit instantiation ([temp.inst]/4: instantiated where used),
       that cannot be lowered is dropped, and a use of it refused: clang
       emits none that nothing uses (<immintrin.h> defines hundreds over
       builtins vcc lacks); one a use already named is not */
    bool function_definition_or_drop(sema::Declared e);
    /* the unit's emission order: which functions a use made symbols of
       (symbol(), not declaring), the functions that wait for one and the
       structor variants made once called */
    /* [basic.def.odr]/11: the inline functions the analysis did not find
       needed wait in the worklist, lowered at the end only if a lowered
       definition uses them (lower_waiting_functions) */
    bool lowering_waiting = false;
    bool lower_waiting_functions();
    bool variable_definition(sema::Declared e);
    bool initialization_unneeded(EntityIndex e, SemanticIndex init);
    bool initializer_pure(SemanticIndex i);
    /* by entity: 1 where an expression of the unit names it */
    OwnedArray<uint8_t, EntityIndex> named_entities;
    bool raw_object(uint32_t s, QualifiedType object, SemanticIndex definition,
                    EntityIndex variable);
    /* [ext:microsoft_throw] the type_info vftable the descriptors
       point to, and what each thrown type's ThrowInfo is (by descriptor name) */
    uint32_t ms_type_info_vftable = 0;
    OwnedArray<TypeIndex> ms_thrown_types;
    OwnedArray<uint32_t> ms_throw_infos;
    uint32_t ms_data_object(const OwnedBuffer &name, OwnedArray<uint8_t> &bytes,
                            const OwnedArray<cc::RawRelocation> &rel);
    OwnedArray<uint64_t> ms_object_hashes;
    OwnedArray<uint32_t> ms_object_symbols;
    OwnedArray<TypeIndex> ms_descriptor_types;
    OwnedArray<uint32_t> ms_descriptors;
    uint32_t ms_type_descriptor(QualifiedType object, TokenIndex at,
                                OwnedBuffer *name);
    /* what a handler's type table names: the descriptor on the Microsoft ABI, else the type_info object */
    uint32_t exception_type_object(TypeIndex t, TokenIndex at);
    /* the descriptor of a decorated name ("PEAX" is void *), made once */
    uint32_t ms_descriptor_of(const OwnedBuffer &encoding,
                              const OwnedBuffer &descriptor_name);
    uint32_t ms_catchable_of(uint32_t descriptor,
                             const OwnedBuffer &descriptor_name,
                             uint64_t offset, uint64_t size, bool simple,
                             uint32_t copy);
    uint32_t ms_catchable_type(QualifiedType type, TokenIndex at,
                               uint64_t offset, uint64_t size, bool simple,
                               uint32_t copy);
    uint32_t ms_throw_info(QualifiedType object, TokenIndex at, uint64_t size);
    bool raw_data_set(uint32_t s, const RawObject &raw);
    bool null_object_data(QualifiedType t, uint32_t s, TokenIndex at);
};

} // namespace cplusplus::emission

#endif
