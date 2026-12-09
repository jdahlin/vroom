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

#include "../cplusplus-internal.h"
#include "../vir-build/constant-data.h"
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
#include "frontend/cplusplus/symbol-rules.h"
#include "frontend/cplusplus/symbol-visibility.h"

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

/* the C qualifiers (cc::AST_QUALIFIER_*) of cv */
inline int c_qualifiers(Qualifiers cv)
{
    int q = 0;
    if (cv.has(cv_const))
        q |= cc::AstQualifierConst;
    if (cv.has(cv_volatile))
        q |= cc::AstQualifierVolatile;
    if (cv.has(cv_restrict))
        q |= cc::AstQualifierRestrict;
    return q;
}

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

class CLowering
{
  public:
    CLowering(SemanticAnalysis &analysis, TokenStream &tokens, cc::Context *c,
              int target, const char *main_path, bool rtti, bool inlines_hidden,
              int default_visibility)
        : analysis(analysis), evaluator(analysis), tokens(tokens), c(c),
          target_id(target), main_path(main_path), rtti(rtti),
          constants(analysis),
          visibility(analysis, inlines_hidden, default_visibility)
    {
        cover_tables();
    }
    /* the per-entity and per-type tables cover every entity and type: the
       analysis may add some while the unit is lowered (an instantiation
       the lowering asks for); new slots are unset */
    template <typename T, typename I>
    static void cover(OwnedArray<T, I> &a, size_t n)
    {
        size_t from = a.size();
        if (from >= n)
            return;
        a.resize_zeroed(n);
        /* (a type whose unset value is not all zero bytes) */
        const T unset{};
        const auto *bytes = static_cast<const unsigned char *>(
            static_cast<const void *>(&unset));
        for (size_t k = 0; k < sizeof(T); k++)
            if (bytes[k]) {
                for (size_t i = from; i < n; i++)
                    a[I{static_cast<uint32_t>(i)}] = unset;
                return;
            }
    }
    void cover_tables()
    {
        size_t n = analysis.entity_table.size();
        if (symbols.size() >= n &&
            variable_arrays.size() >= analysis.type_table.size())
            return;
        cover(symbols, n);
        cover(records, n);
        cover(debug_enums, n);
        cover(first_enumerator, n);
        cover(next_enumerator, n);
        cover(data_records, n);
        cover(variable_arrays, analysis.type_table.size());
        cover(c_fields, n);
        cover(deferred_class, n);
        cover(tail_reused, n);
        cover(used_symbols, n);
        cover(complete_symbols, n);
        cover(deleting_symbols, n);
        cover(vtables, n);
        cover(vtts, n);
    }

    bool explicit_instantiations_complete();
    bool translation_unit();
    bool names_unanalysed_class(QualifiedType t) const;

    LoweringFailure failure;

  private:
    const SemanticAnalysis &analysis;
    /* the same analysis, for a question that evaluates (integer_value): the
       callbacks run one at a time, as the C AST they build requires */
    SemanticAnalysis &evaluator;
    TokenStream &tokens;
    cc::Context *c;
    int target_id;
    const char *main_path;
    /* -frtti: classes' type_info objects are made */
    bool rtti;
    /* what is constant data, which addresses the linker resolves */
    codegen::ConstantData constants;
    /* -fvisibility-inlines-hidden, -fvisibility= */
    VisibilityRules visibility;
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
    uint32_t thread_wrapper(EntityIndex e, TokenIndex at);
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
    uint32_t runtime_call(uint32_t &slot, const char *name,
                          cc::AstQualifiedType result,
                          const cc::AstQualifiedType *parameters,
                          const uint32_t *arguments, uint32_t count);
    /* __cxa_atexit(d, object, &__dso_handle): d a function of type f */
    uint32_t destructor_registration(uint32_t d, cc::AstQualifiedType f,
                                     uint32_t object,
                                     bool thread_local_var = false);
    cc::AstQualifiedType writable_type(QualifiedType t, TokenIndex at);
    uint32_t initialization(EntityIndex e, uint32_t init, TokenIndex at);
    void static_initialization(EntityIndex e, uint32_t init,
                               OwnedArray<uint32_t> &out, TokenIndex at);
    uint32_t guard_symbol(EntityIndex e, EntityIndex function, TokenIndex at);
    bool guarded_static_symbols(EntityIndex e);
    void guarded_initialization(const SemanticNode &n, EntityIndex destructor,
                                OwnedArray<uint32_t> &out);
    uint32_t local_function(const char *name, size_t length);
    /* the C symbol of each entity, 0 until made */
    OwnedArray<uint32_t, EntityIndex> symbols;
    /* the C struct of each class, 0 until made */
    OwnedArray<cc::AstQualifiedType, EntityIndex> records;
    OwnedArray<cc::AstQualifiedType, EntityIndex> data_records;
    /* the class whose initializer list is such a base's */
    EntityIndex data_initialized = 0;
    /* the aggregate object being initialized, for default_member_initializer
       nodes that reference `this` ([dcl.init.aggr]) */
    uint32_t aggregate_object = 0;
    cc::AstQualifiedType aggregate_type = {};
    /* [ext:clang_vla] the C type of each variable length array type (by
       the type's index), made once: its bound is lowered once, where the
       array is first named (its declaration) */
    OwnedArray<cc::AstQualifiedType, TypeIndex> variable_arrays;
    /* a data member or base subobject: its field's number in its class's
       C struct, which has padding fields where C's layout would place a
       member earlier than the ABI does; a class: its C struct's number of
       fields */
    OwnedArray<uint32_t, EntityIndex> c_fields;
    /* a base subobject whose field is the char array of its data size */
    OwnedArray<uint8_t, EntityIndex> tail_reused;
    /* a class named through a pointer or reference while another class's
       struct is being made: its tag exists, its fields wait until the
       outermost class is complete (else a member of it that is the class
       being made would be an incomplete struct); the classes waiting,
       with where each was named */
    OwnedArray<uint8_t, EntityIndex> deferred_class;
    OwnedArray<EntityIndex> deferred_classes;
    OwnedArray<TokenIndex> deferred_at;
    /* the nesting depth of the classes being made */
    uint32_t classes_in_progress = 0;
    /* the labels of the function being lowered: identifier, C label */
    struct LabelRecord {
        uint32_t identifier = 0, label = 0;
    };
    OwnedArray<LabelRecord> labels;
    /* lowering a function's body (else a namespace-scope initializer) */
    bool in_function = false;
    /* its symbol, for -g's static locals (0: none being lowered) */
    uint32_t defining_symbol = 0;
    /* the body lowered has a call or throw that can throw */
    bool body_may_throw = false;
    /* [except.spec]/5, [except.terminate]/1.4: block of a function that
       cannot throw, with a handler that calls std::terminate */
    uint32_t terminating_body(uint32_t block_node, TokenIndex at);
    /* the std::type_info symbol of the specification's i-th type */
    uint32_t filter_type(const ExceptionSpecification &allowed, uint32_t i,
                         TokenIndex at);
    uint32_t unexpected_filter(uint32_t block_node,
                               const ExceptionSpecification &allowed,
                               TokenIndex at);
    uint32_t terminate_function = 0;
    /* a call in the body being lowered: one whose callee may throw by its
       type but is a function named directly is kept in throwing_callees,
       which may yet be found not to throw (non_throwing_inference) */
    void note_call_may_throw(EntityIndex callee, QualifiedType function_type);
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
    /* the complete object constructor or destructor's symbol (C1, D1) of
       each special member function, 0 until made; symbols has the base
       object one (C2, D2) */
    OwnedArray<uint32_t, EntityIndex> complete_symbols;
    /* each virtual destructor's deleting destructor (D0), 0 until made */
    OwnedArray<uint32_t, EntityIndex> deleting_symbols;
    bool deleting_destructor(EntityIndex e, TokenIndex at, bool define);
    /* [abi:vtable]: each dynamic class's virtual table symbol, 0 until
       made, and __cxa_pure_virtual's ([abi:pure-virtual]) */
    OwnedArray<uint32_t, EntityIndex> vtables;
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
    uint32_t typeinfo(TypeIndex t, TokenIndex at);
    uint32_t parameter_object_symbol(EntityIndex e, const OwnedBuffer &name,
                                     cc::AstQualifiedType t, TokenIndex at);
    uint32_t typeinfo_address(TypeIndex t, TokenIndex at);
    bool typeinfo_internal(TypeIndex t) const;
    bool class_internal(EntityIndex k) const;
    uint32_t typeinfo_class_vtable(const char *name);
    bool fundamental_typeinfos();
    uint32_t string_symbol_pointer(uint32_t s, cc::AstQualifiedType array,
                                   cc::AstQualifiedType element);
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
    /* [abi:vtable-ctor]: a virtual table group as laid out for class k
       whose subobject is at base_offset in an object of class layout: k's
       own (k == layout) or a construction virtual table, which leaves out
       the tables of non-virtual bases without virtual bases
       ([abi:vtable-ctor-entries]) */
    struct TableSpec {
        EntityIndex k = 0, layout = 0;
        uint64_t base_offset = 0;
        /* a construction virtual table; of a virtual base of layout */
        bool construction = false, is_virtual = false;
    };
    uint64_t virtual_base_offset(EntityIndex layout, EntityIndex v) const;
    /* the offset of group's subobject from k's in the table's layout */
    int64_t group_location(const TableSpec &t, uint32_t group) const;
    bool group_included(const TableSpec &t, uint32_t group) const;
    /* [abi:vtable-components]: the vbase and vcall offsets before group's
       offset to top, nearest the address point first */
    void group_offsets(const TableSpec &t, uint32_t group,
                       OwnedArray<int64_t> &out) const;
    /* the number of pointers of the table, and the index of group's
       address point in it (UINT32_MAX if left out) */
    struct Shape {
        uint32_t length = 0;
        OwnedArray<uint32_t> points, first_offset;
        OwnedArray<int64_t> offsets;
    };
    void table_shape(const TableSpec &t, Shape &out) const;
    uint32_t table_length(const TableSpec &t) const;
    struct TableEntry {
        uint32_t symbol = 0;
        int64_t value = 0;
    };
    void define_table(uint32_t s, const OwnedArray<TableEntry> &entries);
    /* the table's initializer, its symbol s defined with it */
    bool table_definition(const TableSpec &t, uint32_t s, TokenIndex at);
    /* &table[index], a void ** */
    uint32_t element_address(uint32_t s, cc::AstQualifiedType array,
                             uint32_t index);
    /* [abi:vtable-ctor-vtt]: the VTT of class k: its virtual tables (the
       first k's own, the others construction virtual tables), its
       entries (a table's group's address point each), and where each
       base's sub-VTT starts */
    struct VttEntry {
        uint32_t table = 0, group = 0;
    };
    struct SubVtt {
        EntityIndex of = 0;
        uint64_t offset = 0;
        uint32_t index = 0;
    };
    struct VttLayout {
        EntityIndex k = 0;
        OwnedArray<TableSpec> tables;
        OwnedArray<VttEntry> entries;
        OwnedArray<SubVtt> subs;
    };
    void vtt_of(EntityIndex k, VttLayout &out) const;
    void vtt_tables(VttLayout &out, EntityIndex b, uint64_t at,
                    bool is_virtual) const;
    void vtt_pointer(VttLayout &out, uint64_t at, uint32_t table) const;
    void vtt_secondary_pointers(VttLayout &out, EntityIndex b, uint64_t at,
                                bool morally_virtual, uint32_t table,
                                OwnedArray<EntityIndex> &seen) const;
    /* whether e is not in seen yet, which it then is */
    static bool first_time(OwnedArray<EntityIndex> &seen, EntityIndex e)
    {
        for (EntityIndex s : seen)
            if (s == e)
                return false;
        seen.append(e);
        return true;
    }
    void vtt_virtual(VttLayout &out, EntityIndex b,
                     OwnedArray<EntityIndex> &seen) const;
    /* class k's VTT symbol, defined with its construction virtual tables
       where k's virtual table is */
    OwnedArray<uint32_t, EntityIndex> vtts;
    uint32_t vtt(EntityIndex k, TokenIndex at);
    uint32_t vtt_define(EntityIndex k, uint32_t table, int storage,
                        uint32_t flags, TokenIndex at);
    /* the index in class k's VTT of the sub-VTT of its base of class b at
       offset */
    uint32_t sub_vtt_index(EntityIndex k, EntityIndex b, uint64_t offset) const;
    /* the address of the virtual base v of the object of class k at the
       address p (and again, a second copy of it): it plus
       the vbase offset in its virtual table ([abi:vtable-components]) */
    uint32_t virtual_base_address(uint32_t p, uint32_t again, EntityIndex k,
                                  EntityIndex v, cc::AstQualifiedType t);
    uint32_t table_adjusted(uint32_t p, uint32_t again, int64_t index,
                            cc::AstQualifiedType t);
    /* lowering a constructor's or destructor's body as one variant
       ([abi:mangling-special-ctor-dtor]): 1 complete object, 2 base object
       (which takes the VTT after this and leaves the virtual bases out),
       0 any other function; its class, its this and its VTT parameter */
    int structor_variant = 0;
    EntityIndex structor_class = 0, structor_this = 0;
    uint32_t vtt_parameter = 0;
    /* whether semantic node n is *this or this (in the function lowered) */
    bool at_this(uint32_t n) const;
    /* the base subobject (an entity) the object node n is of *this, 0 if
       none */
    EntityIndex base_subobject_of(uint32_t n) const;
    /* the VTT argument of a base object constructor or destructor call
       on base subobject b, 0 if its class has no virtual bases */
    uint32_t vtt_argument(EntityIndex b, TokenIndex at);
    uint32_t subobject_vtt(uint32_t n, TokenIndex at);
    /* the C type of the base object constructor or destructor e of a
       class with virtual bases: (this, VTT, parameters) */
    cc::AstQualifiedType structor_type(EntityIndex e, TokenIndex at);
    uint32_t vtable_pointer_stores(const SemanticNode &n);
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
    void define_static_locals(uint32_t n);
    void define_static_locals_in(uint32_t n);
    bool direct_declined(EntityIndex e, const char *why, TokenIndex at);
    static codegen::SymbolIndex direct_symbol(void *self, EntityIndex e);
    static uint32_t direct_location(void *self, TokenIndex at);
    static uint32_t direct_variable(void *self, EntityIndex e);
    static codegen::SymbolIndex direct_special_symbol(void *self,
                                                      EntityIndex e);
    static bool direct_dynamic_cast(void *self, TypeIndex source,
                                    TypeIndex target, uint32_t *source_info,
                                    uint32_t *target_info, uint32_t *function,
                                    uint32_t *bad_cast);
    static uint32_t direct_string(void *self, uint32_t node);
    static bool direct_integer_value(void *self, uint32_t node,
                                     uint64_t *value);
    static bool direct_source_location(void *self, const SemanticNode &n,
                                       TokenIndex at, EntityIndex function,
                                       codegen::SourceLocationValue *out);
    /* the symbol or string the last SourceLocation made, as the code
       generator's reference */
    uint32_t location_reference = 0;
    static bool direct_filter(void *self, EntityIndex e, uint32_t *types,
                              uint32_t room, uint32_t *count,
                              uint32_t *unexpected);
    static bool direct_hooks(void *self, uint32_t *enter, uint32_t *exit);
    uint32_t enter_hook = 0, exit_hook = 0;
    static codegen::SymbolIndex direct_memset(void *self);
    static bool direct_global_guard(void *self, EntityIndex e,
                                    codegen::StaticGuard *out);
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
    static codegen::SymbolIndex direct_nan(void *self, bool single);
    static bool direct_thread_pointer_asm(void *self, uint32_t *index);
    static bool direct_noop_coroutine(void *self, uint32_t *frame,
                                      uint32_t *function);
    static bool direct_object_size(void *self, const SemanticNode &n,
                                   uint64_t *size);
    /* [ext:clang_builtin_functions] the function of a no-operation
       coroutine's frame */
    uint32_t noop_coroutine_function();
    uint32_t noop_coroutine_handle(cc::AstQualifiedType result);
    /* each __builtin_object_size call lowered, and its C node */
    struct ObjectSizeRecord {
        const SemanticNode *node = nullptr;
        uint32_t made = 0;
    };
    OwnedArray<ObjectSizeRecord> object_sizes;
    static bool direct_machine_asm(void *self, const char *text,
                                   uint32_t outputs, bool input,
                                   uint32_t *index);
    /* the symbol of the function the direct builder is on */
    uint32_t direct_built = 0;
    static bool direct_generic_stencil(void *self, const SemanticNode &n,
                                       codegen::Stencil *out);
    static bool direct_stencil(void *self, const SemanticNode &n, EntityIndex e,
                               codegen::Stencil *out);
    static bool direct_thread_access(void *self, EntityIndex e,
                                     codegen::ThreadAccess *out);
    static bool direct_static_temporary(void *self, EntityIndex owner,
                                        uint32_t n, bool backing,
                                        uint32_t taken,
                                        codegen::StaticTemporary *out);
    static bool direct_static_guard(void *self, EntityIndex e,
                                    codegen::StaticGuard *out);
    static uint32_t direct_label_reference(void *self, uint32_t identifier);
    static uint32_t direct_label_address(void *self, uint32_t identifier);
    static bool direct_eh_symbols(void *self, uint32_t *personality,
                                  uint32_t *begin_catch, uint32_t *terminate,
                                  uint32_t *end_catch, uint32_t *rethrow);
    static bool direct_throw_symbols(void *self, const SemanticNode *n,
                                     codegen::ThrowSymbols *out);
    static codegen::SymbolIndex direct_cpu_symbol(void *self, const char *name,
                                                  uint32_t words);
    struct CpuSymbol {
        const char *name;
        uint32_t symbol;
    };
    OwnedArray<CpuSymbol> cpu_symbols;
    static codegen::SymbolIndex direct_typeinfo_symbol(void *self, TypeIndex t,
                                                       TokenIndex at);
    static codegen::SymbolIndex direct_base_symbol(void *self, EntityIndex e);
    static codegen::SymbolIndex direct_vtt_symbol(void *self, EntityIndex k);
    static bool direct_sub_vtt(void *self, EntityIndex k, EntityIndex b,
                               uint32_t *index);
    static uint32_t direct_vtt_group(void *self, EntityIndex k, uint32_t group);
    /* the element of class k's VTT that is the sub-VTT of its base
       subobject b, UINT32_MAX if b takes none; false: not found */
    bool base_sub_vtt(EntityIndex k, EntityIndex b, uint32_t &index) const;
    /* the element of class k's VTT vtable group group is stored from */
    uint32_t vtt_group_index(EntityIndex k, uint32_t group) const;
    static codegen::SymbolIndex direct_address_point(void *self, EntityIndex k,
                                                     uint32_t group,
                                                     int64_t *offset);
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
    /* the C++ is built by the direct builder alone, without a C body */
    bool direct_only() const
    {
        const cc::Options *o = cc::ast_builder_options(c);
        return o->vir_aid.cxx_vir == 2 && o->vir_aid.cxx_skip_body;
    }
    /* [abi:vtable-components]: the functions of virtual base v's vcall
       offsets, in order (v's own final overriders: the first of each
       signature in its tables not in its virtual bases) */
    struct VcallEntry {
        EntityIndex f = 0;
        uint32_t group = 0, slot = 0;
    };
    void vcall_functions(EntityIndex v, OwnedArray<VcallEntry> &out) const;
    /* slot i of group g, a virtual base's own table (offset 0 in it): the
       virtual base's own function there, and where the vcall offset a
       virtual thunk reads is (bytes from the address point, 0: the slot
       needs none, its function is the virtual base's own) */
    EntityIndex virtual_slot_own(const VtableGroup &g, uint32_t i) const;
    int64_t vcall_offset_offset(const VtableGroup &g, uint32_t i) const;
    EntityIndex primary_virtual_class(EntityIndex k) const;
    /* the offset of the subobject of class f in the table's class k (the
       table's coordinates); false if not found once */
    bool subobject_location(const TableSpec &t, EntityIndex f,
                            int64_t &out) const;
    /* set when a vcall offset's overrider was not located (the table is
       then refused) */
    mutable bool vcall_unknown = false;
    /* &((char *)p)[offset] as a pointer of type t */
    uint32_t offset_pointer(uint32_t p, int64_t offset, cc::AstQualifiedType t);
    /* the pointer conversion n's operand plus offset bytes, a null pointer
       kept null */
    uint32_t null_checked_offset(const SemanticNode &n, int64_t offset,
                                 cc::AstQualifiedType t);
    uint32_t virtual_function(EntityIndex f, uint32_t object, TokenIndex at,
                              uint32_t next = 0);
    bool side_effect_free(uint32_t lowered) const;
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
    void named_return_cleanup(EntityIndex e, TokenIndex at,
                              OwnedArray<uint32_t> &out);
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
    PartialArray partial_array_cleanup(QualifiedType element, TokenIndex at,
                                       OwnedArray<uint32_t> &declarations);
    uint32_t partial_array_set(const PartialArray &p, uint32_t first,
                               uint32_t count);
    uint32_t partial_unwind_function(EntityIndex destructor,
                                     QualifiedType element, TokenIndex at);
    uint32_t cleanup_body(uint32_t f, uint32_t g, uint32_t statement);
    /* the member array whose array_loop is being lowered */
    PartialArray member_array;
    uint32_t throw_expression(const SemanticNode &n);
    uint32_t exception_object(const SemanticNode &n);
    uint32_t try_statement(const SemanticNode &n);
    /* a destructor's guards of its subobjects, by the index of their destruction in the
       function_body's c (0: none), which subobject_destructions clears as each begins */
    OwnedArray<uint32_t> destruction_guards;
    void guard_subobjects(uint32_t subobjects, OwnedArray<uint32_t> &out);
    uint32_t subobject_destructions(uint32_t subobjects);
    /* the array statement s destroys (an array_loop of its elements' destructions, or one destroy), 0:
       none */
    uint32_t destroyed_array(uint32_t s) const;
    uint32_t member_array_destruction(uint32_t s);
    bool destructor_may_throw(QualifiedType object) const;
    void unwind_function_nothrow(uint32_t f, EntityIndex destructor);
    uint32_t guarded_array_destruction(uint32_t lvalue, QualifiedType object,
                                       TokenIndex at);
    /* the try of body and the handlers of try_statement n; rethrown: each handler ends in a rethrow */
    uint32_t guarded_by_handlers(uint32_t body, const SemanticNode &n,
                                 bool rethrown);
    uint32_t unwind_function(EntityIndex destructor, QualifiedType object,
                             TokenIndex at, bool with_vtt = false);
    /* void f(void **g) { if (*g) __cxa_guard_abort(*g); }, 0 until made */
    uint32_t guard_abort_cleanup = 0;
    uint32_t abort_guard(uint32_t guard_address, OwnedArray<uint32_t> &out);
    uint32_t guard_base_with_vtt(uint32_t lvalue, QualifiedType object,
                                 EntityIndex destructor, uint32_t vtt,
                                 TokenIndex at, OwnedArray<uint32_t> &out);
    uint32_t guard_object(uint32_t symbol, QualifiedType object,
                          EntityIndex destructor, TokenIndex at,
                          OwnedArray<uint32_t> &out);
    void guard_element(uint32_t lvalue, QualifiedType element, TokenIndex at,
                       OwnedArray<uint32_t> &stmts,
                       OwnedArray<uint32_t> &aggregate_guards);
    uint32_t guard_subobject(uint32_t lvalue, QualifiedType object,
                             EntityIndex destructor, TokenIndex at,
                             OwnedArray<uint32_t> &out);
    /* [except.ctor]/3: the constructor's member initializations, each
       followed by the guard that destroys the base or member it made if
       the constructor is left by an exception; the guards' count */
    uint32_t member_initializations(uint32_t initializations,
                                    OwnedArray<uint32_t> &out);
    uint32_t guard_temporary(QualifiedType object, EntityIndex destructor,
                             TokenIndex at);
    uint32_t guard_set(uint32_t guard, uint32_t temporary,
                       cc::AstQualifiedType t);
    uint32_t guard_clear(uint32_t guard);
    uint32_t allocation_guard(const SemanticNode &n, uint32_t symbol,
                              cc::AstQualifiedType t,
                              OwnedArray<uint32_t> &out);
    uint32_t deallocation_guard(uint32_t deallocation, bool cookie,
                                uint32_t symbol, cc::AstQualifiedType t,
                                OwnedArray<uint32_t> &out);
    /* [expr.new]/28: a placement new-expression's arguments kept for its deallocation function, in a
       record of the frame (field 0 the allocated pointer, field 1 + i argument i: a glvalue's address,
       another's value) that the guard points to; while saved_arguments is not empty, expression()
       of one of them reads its field, through saved_frame_pointer (a local of the unwinding
       function) when that is not 0 */
    OwnedArray<uint32_t> saved_arguments;
    OwnedArray<cc::AstQualifiedType> saved_types;
    OwnedArray<uint8_t> saved_addresses;
    /* per saved argument: its guard in handed_guards' sense, or 0 */
    OwnedArray<uint32_t> saved_guards;
    /* [except.ctor]/1, [impl.clang] trivial_abi: the guards of the arguments lowered so far that
       the function called destroys, cleared by hand_over_arguments as it is called */
    OwnedArray<uint32_t> handed_guards;
    uint32_t hand_over_arguments(size_t first, OwnedArray<uint32_t> &arguments,
                                 uint32_t *callee);
    uint32_t saved_frame = 0, saved_frame_pointer = 0;
    cc::AstQualifiedType saved_frame_type = 0;
    bool placement_arguments_save(const SemanticNode &n, cc::AstQualifiedType t,
                                  OwnedArray<uint32_t> &out);
    uint32_t saved_argument(size_t i);
    /* the declaration lowered now: the owner of what it makes live */
    EntityIndex declaring = 0;
    /* [stmt.dcl]/2 for a goto: per label of the function lowered, the
       automatic variables in scope at it, as identifier, count, then the
       variables; made at the function's first goto */
    OwnedArray<uint32_t> label_paths;
    bool label_paths_made = false;
    uint32_t function_root = 0;
    void label_scopes(uint32_t s, OwnedArray<uint32_t> &path);
    bool contains_label(uint32_t s, bool ignore_cases) const;
    bool in_label_scope(uint32_t identifier, EntityIndex e) const;
    /* [class.temporary]/4: the flag of a temporary constructed where it
       may not be (in an operand of ?:, && or ||), 0 elsewhere; the
       construction made that sets it; a statement run only if it is set */
    uint32_t constructed_flag();
    uint32_t mark_constructed(uint32_t made, uint32_t flag);
    uint32_t if_constructed(uint32_t statement, uint32_t flag);
    /* [intro.execution]/5: the full-expression e as one C expression,
       its temporaries made and destroyed in it */
    uint32_t full_value(uint32_t e, bool discarded);
    /* an init-statement's statements, its variables made live */
    void init_statement(uint32_t n, OwnedArray<uint32_t> &out);
    /* for each element of the array in symbol s (type array, elements of
       type element), first to last or last to first: a call of special
       member e on its address (a construct's arguments, each element's
       own evaluation of them, [dcl.fct.default]/9) */
    uint32_t counted_loop(uint32_t i, cc::AstQualifiedType t, uint32_t count,
                          bool reverse, uint32_t body);
    uint32_t each_element(uint32_t s, cc::AstQualifiedType array,
                          cc::AstQualifiedType element, uint64_t bound,
                          bool reverse, EntityIndex e, TokenIndex at,
                          const SemanticNode *construct = nullptr,
                          QualifiedType built_type = QualifiedType());

    /* declaring every function's symbol, which uses none */
    bool declaring_symbols = false;
    OwnedArray<cc::AstQualifiedType, EntityIndex> debug_enums;
    OwnedArray<EntityIndex, EntityIndex> first_enumerator, next_enumerator;
    bool enumerators_gathered = false;
    void gather_enumerators();
    void qualified_entity_name(EntityIndex e, common::Buffer *out) const;
    void describe_entity(EntityIndex e, const char *lead,
                         const OwnedBuffer &why);
    uint32_t fail(const char *what, TokenIndex at)
    {
        if (!failure.what) {
            failure.what = what;
            failure.at = at;
        }
        return 0;
    }
    const struct Type &record(QualifiedType t) const
    {
        return analysis.type_table[t.unqualified()];
    }
    const SemanticNode &node(uint32_t n) const
    {
        return analysis.semantics[n];
    }
    bool is_glvalue(const SemanticNode &n) const
    {
        return n.category != ValueCategory::Prvalue;
    }

    /* types and symbols */
    cc::AstQualifiedType type(QualifiedType t, TokenIndex at);
    cc::AstQualifiedType fundamental(FundamentalType f, TokenIndex at);
    cc::AstQualifiedType class_type(EntityIndex e, TokenIndex at,
                                    bool data_only = false);
    /* [abi:pod]: a class without its tail padding, as a base whose tail
       padding the derived class reuses is held in it */
    cc::AstQualifiedType data_type(EntityIndex e, TokenIndex at);
    cc::AstQualifiedType class_tag(EntityIndex e);
    cc::AstQualifiedType pointee_type(QualifiedType t, TokenIndex at);
    cc::AstQualifiedType entity_type(EntityIndex e, TokenIndex at);
    bool is_reference(QualifiedType t) const;
    /* -g (debug-names.cpp) */
    void debug_scope(EntityIndex e, common::Buffer *out) const;
    void debug_virtual_bases(EntityIndex e, cc::AstQualifiedType made,
                             TokenIndex at);
    cc::AstQualifiedType debug_enum_type(sema::Enum enumeration, TokenIndex at);
    cc::AstQualifiedType debug_type(QualifiedType t, TokenIndex at);
    void debug_class_name(EntityIndex e, common::Buffer *out);
    void debug_type_name(QualifiedType t, common::Buffer *out);
    void debug_value_name(QualifiedType t, uint64_t value,
                          common::Buffer *out) const;
    /* -g: AST_DEBUG_REFERENCE or AST_DEBUG_RVALUE_REFERENCE */
    int reference_debug_kind(QualifiedType t) const;
    bool without_linkage(QualifiedType t) const;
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
    uint32_t symbol(EntityIndex e, TokenIndex at, int variant = 2);
    bool typeinfo_in_runtime(TypeIndex t) const;
    void symbol_linkage(EntityIndex e, int &storage, uint32_t &flags) const;
    void gnu_attributes(EntityIndex e, uint32_t s);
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
    void symbol_visibility(EntityIndex e, uint32_t s);
    /* class k's virtual table, VTT or type_info object s: the class's */
    void class_symbol_visibility(TypeIndex t, uint32_t s);
    void apply_visibility(Optional<SymbolVisibility> v, uint32_t s);
    void spelling(EntityIndex e, OwnedBuffer &out);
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
    bool with_virtual_bases(EntityIndex e) const;
    /* the complete object variant of e, a constructor or destructor of a
       class with virtual bases; of an inline one, made once called */
    bool complete_variant(EntityIndex e);
    OwnedArray<EntityIndex> inline_structors;
    bool complete_variants();
    /* the destructor calls of live[mark ..], last constructed first */
    void destroy(size_t mark, OwnedArray<uint32_t> &out, TokenIndex at);
    /* the live objects a break (switch_ too) or continue (not) leaves:
       live's index of the innermost loop or switch, 0 if none */
    size_t leaving(bool is_break) const;
    /* whether any object with a destructor is live */
    bool leaving_objects() const;
    uint32_t construct(const SemanticNode &n);
    /* the constructor n.b of the construct node n called on the object
       lvalue object, with n's arguments */
    uint32_t construct_at(const SemanticNode &n, uint32_t object, uint32_t vtt,
                          TokenIndex at);
    /* the object in symbol s, of type object_type (C type t) */
    /* (through: symbol s is a pointer to the object) */
    uint32_t initialize_into(uint32_t s, QualifiedType object_type,
                             cc::AstQualifiedType t, uint32_t n,
                             bool through = false);
    bool piecewise_initializer(uint32_t n) const;
    /* a zeroed class object, set with memset where it is */
    bool zeroed_in_place(const SemanticNode &x, QualifiedType object_type);
    uint32_t zero_in_place(const SemanticNode &x, QualifiedType object_type,
                           uint32_t object, cc::AstQualifiedType t);
    uint32_t aggregate_this(const SemanticNode &n);
    uint32_t initialize_list_into(uint32_t object, QualifiedType object_type,
                                  cc::AstQualifiedType t, uint32_t n);
    uint32_t scalar_zero(QualifiedType object, cc::AstQualifiedType u,
                         TokenIndex at);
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
    uint32_t temporary_object(uint32_t n);
    /* the class or array of classes type: its innermost element type in
       object, and that class's destructor (0 if none or not a class) */
    EntityIndex element_destructor(QualifiedType type,
                                   QualifiedType &object) const;
    /* the number of elements of type object in an array type (an array
       of arrays too), 0 if type is not an array */
    uint64_t element_count(QualifiedType type, QualifiedType object) const
    {
        if (type == object || !analysis.size_of_type(object))
            return 0;
        return analysis.size_of_type(type) / analysis.size_of_type(object);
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
    bool has_mutable_subobject(QualifiedType type) const;
    /* [expr.new], [expr.delete]: the pointer the enclosing new_object or
       delete_object holds (a variable of type allocated_type) */
    uint32_t allocated_symbol = 0;
    cc::AstQualifiedType allocated_type = {};
    /* [abi:array-cookies]: the element count array_count reads */
    uint32_t count_symbol = 0;
    /* the index (a long variable) of the innermost enclosing array_loop,
       which array_index reads */
    uint32_t array_index_symbol = 0;
    uint32_t array_loop(const SemanticNode &n);
    /* an array's elements, first to last or last to first: for (size_t i
       ...) { element = &first[i]; each } with allocated the element, as
       the node each of new_object or delete_object lowers */
    uint32_t element_loop(uint32_t first, cc::AstQualifiedType object,
                          cc::AstQualifiedType size, uint32_t count,
                          bool reverse, uint32_t each,
                          QualifiedType built_type = QualifiedType());
    uint32_t held_value(uint32_t value, cc::AstQualifiedType t,
                        OwnedArray<uint32_t> &items);
    uint32_t new_object(const SemanticNode &n);
    uint32_t new_array(const SemanticNode &n, cc::AstQualifiedType t);
    uint32_t delete_array(const SemanticNode &n);
    uint32_t array_size(const SemanticNode &n);
    uint32_t zero_elements(QualifiedType element, uint32_t first,
                           uint32_t count, cc::AstQualifiedType size,
                           TokenIndex at);
    uint32_t delete_object(const SemanticNode &n);
    bool passed_indirectly(QualifiedType t) const;
    void refuse_dropped_trivial_abi(QualifiedType t, TokenIndex at);
    bool nontrivial_object(QualifiedType t) const;
    bool result_in_memory(QualifiedType t) const;
    /* a parameter's C type: a class passed by address is a pointer */
    cc::AstQualifiedType parameter_type(QualifiedType t, TokenIndex at);
    bool indirect_parameter(EntityIndex e) const;
    /* [class.temporary]: the arguments' temporaries of the full-expression
       lowered now (collecting): their declarations, constructed where
       their argument is, and their destructor calls, run after it */
    bool collecting = false;
    /* [dcl.init]/17.6.1: the prvalue whose result object is the object
       being initialized (a declared variable, a returned value, an
       argument's temporary), and whether expression() is at it now */
    uint32_t result_object = 0;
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
    uint32_t result_node(cc::AstQualifiedType t);
    bool empty_object(QualifiedType t) const;
    bool built_in_place(QualifiedType t) const;
    bool holds_address(EntityIndex c_) const;
    /* object = value, a call's result written there (AST_NODE_CALL_INTO) */
    uint32_t store(cc::AstQualifiedType t, QualifiedType object_type,
                   uint32_t object, uint32_t value);
    uint32_t initializer(uint32_t n);
    /* a temporary of type t of the full-expression being collected: its
       symbol, declared in temporaries */
    uint32_t full_expression_temporary(cc::AstQualifiedType t);
    /* the temporary's destructor call, in destructions */
    /* [class.temporary]/6: the prvalue whose temporary lives as long as
       the reference it initializes (a declared variable's), not to the
       end of the full-expression */
    const SemanticNode *extended_temporary = nullptr;
    /* the same for the reference members an aggregate's braced list
       initializes */
    OwnedArray<const SemanticNode *> extended_members;
    bool take_extended(const SemanticNode &n);
    void extend_members(uint32_t list);
    /* the prvalue whose temporary a reference binds, through the members
       naming its subobjects */
    const SemanticNode *bound_temporary(uint32_t reference) const;
    /* [dcl.init.list]/6: the backing array of the std::initializer_list a
       variable is (or is bound to by reference): the array's initializer,
       0 if init makes none */
    const SemanticNode *backing_array(uint32_t init) const;
    /* ... of a variable of static storage being initialized: its array
       has static storage too */
    const SemanticNode *static_backing = nullptr;
    void declare_atexit(bool thread_local_var);
    uint32_t reference_temporary_symbol(cc::AstQualifiedType t, TokenIndex at);
    uint32_t static_array(uint32_t n);
    /* [basic.stc.static]: the namespace-scope variable whose dynamic
       initialization is being lowered and the initializer's root node: a
       prvalue bound to the reference initialized there has static storage
       ([class.temporary]/6), _ZGR<name>_ */
    EntityIndex static_owner = 0;
    uint32_t static_root = 0;
    /* the temporaries of static_owner named so far (the discriminator of
       the next one's symbol, itanium_reference_temporary_name) */
    uint32_t static_temporaries = 0;
    /* the glvalue of that reference is being lowered: a temporary under it
       would be automatic, not extended */
    bool static_glvalue = false;
    uint32_t static_temporary(const SemanticNode &n,
                              cc::AstQualifiedType pointer);
    uint32_t extended_temporary_data(EntityIndex e, uint32_t binding);
    uint32_t extended_member_data(EntityIndex e, uint32_t binding,
                                  uint32_t whole);
    uint32_t extended_temporary_object(EntityIndex e);
    uint32_t handed_on_argument(const SemanticNode &item,
                                QualifiedType parameter, TokenIndex at);
    /* the destruction of the temporary of the prvalue n: at the end of
       the full-expression, or with the block's variables */
    void destroyed_temporary(const SemanticNode &n, uint32_t temporary,
                             TokenIndex at, uint32_t flag = 0,
                             uint32_t guard = 0);
    uint32_t destruction(uint32_t s, QualifiedType object_type, TokenIndex at);
    unsigned conditional_depth = 0;
    OwnedArray<uint32_t> temporaries, destructions;
    uint32_t conditional(const SemanticNode &n);
    uint32_t conditional_omitted(const SemanticNode &n, cc::AstQualifiedType t);
    uint32_t class_argument(uint32_t argument, QualifiedType parameter,
                            TokenIndex at);
    uint32_t indirect_argument(uint32_t argument, QualifiedType parameter,
                               TokenIndex at);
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
    Collection collect(bool in_block = false);
    void collected(const Collection &k, OwnedArray<uint32_t> &before,
                   OwnedArray<uint32_t> &after);
    uint32_t full_expression(uint32_t e, bool discarded,
                             OwnedArray<uint32_t> &before,
                             OwnedArray<uint32_t> &after,
                             bool in_block = false);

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
    /* C types and nodes said once */
    cc::AstQualifiedType void_type =
        cc::ast_builder_type_basic(cc::AstTypeVoid);
    cc::AstQualifiedType pointer_to(cc::AstQualifiedType t)
    {
        return cc::ast_builder_type_pointer(c, t);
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
    uint32_t statement_expression_into(const SemanticNode &x,
                                       Initialize initialize);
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
        return block(items.data(), static_cast<uint32_t>(items.size()));
    }
    cc::AstQualifiedType type_of(uint32_t n);
    /* C23's <stdbit.h> functions and __builtin_bitreverseg at run time */
    uint32_t stdc_bits(const SemanticNode &n, cc::AstQualifiedType t,
                       uint32_t argument);
    /* x86-64: the instruction in place of a call of a function clang's
       headers only declare; 0 if the call is of another */
    const char *library_name(uint32_t function, size_t &length, bool &builtin);
    uint32_t abs_call(uint32_t function, const OwnedArray<uint32_t> &arguments);
    uint32_t math_call(uint32_t function, uint32_t call);
    uint32_t forwarded_call(uint32_t function, cc::AstQualifiedType result,
                            const OwnedArray<uint32_t> &arguments);
    uint32_t x86_header_call(uint32_t function,
                             const OwnedArray<uint32_t> &arguments);
    uint32_t special_builtin(BuiltinLowering lowering, const SemanticNode &n,
                             cc::AstQualifiedType t,
                             const OwnedArray<uint32_t> &arguments);
    uint32_t to_bool(uint32_t int_value);
    uint32_t truth(uint32_t value);
    uint32_t to_ptrdiff(uint32_t integer);
    uint32_t expression(uint32_t n);
    uint32_t read(uint32_t n);
    /* whether discard's operand is a discarded-value expression as written */
    bool materialize_discarded = false;
    uint32_t discard(uint32_t n);
    uint32_t discard_written(uint32_t n);
    uint32_t object(uint32_t n);
    uint32_t member_access(const SemanticNode &n, uint32_t object);
    uint32_t address_of(uint32_t lvalue, cc::AstQualifiedType pointer);
    /* a read of a variable usable in constant expressions, lowered to its
       value */
    uint32_t data_size_assignment(const SemanticNode &n, uint32_t a,
                                  uint32_t b);
    uint32_t constant(const SemanticNode &n);
    uint32_t string_literal(const SemanticNode &n);
    /* [ext:clang_source_location] __builtin_FILE() and the others, and the
       default argument whose are those of the call that uses it (the call,
       and the function it is in, while the argument is lowered) */
    uint32_t SourceLocation(const SemanticNode &n);
    /* -Wpsabi's places (lower/psabi.cpp): of a definition's result and
       parameters, and of a call */
    void psabi_definition(EntityIndex e, uint32_t s, const SemanticNode &body,
                          const OwnedArray<uint32_t> &parameters);
    void psabi_call(const SemanticNode &n, uint32_t call);
    void psabi_constructor_call(TokenIndex at, uint32_t call);
    bool psabi_call_wanted(uint32_t call) const;
    TokenIndex name_before(TokenIndex at) const;
    TokenIndex type_specifier_token(TokenIndex at) const;
    TokenIndex parameter_token(EntityIndex e, TokenIndex first,
                               TokenIndex end) const;
    /* [dcl.fct.def.general]/8 __func__ and clang's __FUNCTION__, __PRETTY_FUNCTION__ */
    uint32_t predefined_name(const SemanticNode &n);
    uint32_t default_argument(const SemanticNode &n);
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
    uint32_t conversion(const SemanticNode &n);
    /* pointers to members ([dcl.mptr], [abi:member-pointers]) */
    cc::AstQualifiedType member_function_pair = 0;
    cc::AstQualifiedType member_function_pointer_type();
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
    /* the C type of a member function of type function called on an
       object of type object: the object's address first ([class.this]) */
    cc::AstQualifiedType member_function_type(QualifiedType object,
                                              QualifiedType function,
                                              TokenIndex at);
    /* whether n is a member pointer constant (&C::m, a null member
       pointer) through conversions: the member (0: the null value) and
       the offset the conversions add */
    uint32_t member_pointer(uint32_t n);
    uint32_t member_pointer_constant(QualifiedType t, EntityIndex member,
                                     int64_t adjustment, TokenIndex at);
    uint32_t null_member_pointer(QualifiedType t, TokenIndex at);
    uint32_t member_function_pointer_of(uint32_t ptr, uint32_t adj,
                                        TokenIndex at);
    uint32_t member_pointer_conversion(const SemanticNode &n);
    uint32_t member_pointer_object(const SemanticNode &n);
    uint32_t member_pointer_test(uint32_t n, TokenIndex at);
    uint32_t member_pointer_equality(const SemanticNode &n, int op);
    uint32_t member_function_call(const SemanticNode &n,
                                  OwnedArray<uint32_t> &items, uint32_t &object,
                                  bool expressions);
    /* a value read more than once: lowered again when that has no effect,
       else held in a temporary of the full-expression */
    struct Reread {
        uint32_t node = 0, symbol = 0;
        cc::AstQualifiedType type = 0;
    };
    uint32_t read_first(uint32_t n, Reread &r, const char *what);
    uint32_t read_again(const Reread &r);
    bool rereadable_member_pointer(uint32_t n) const;
    uint32_t binary(const SemanticNode &n);
    uint32_t vector_lane(const SemanticNode &n);
    uint32_t assignment(const SemanticNode &n);
    uint32_t call(const SemanticNode &n);
    uint32_t trivial_assignment_call(const SemanticNode &n);
    /* whether n is a __builtin_constant_p whose operand would make
       temporaries to destroy */
    bool unevaluated_temporaries(const SemanticNode &n);
    uint32_t bind_reference(const SemanticNode &n);
    bool extends_to_static_owner(uint32_t root, const SemanticNode &n) const;
    uint32_t initializer_list(const SemanticNode &n);
    uint32_t compound_literal(uint32_t n);
    /* the array the initializer list n builds, as a temporary of the
       full-expression with its elements' destructors */
    uint32_t array_temporary(uint32_t n);
    uint32_t spaceship(const SemanticNode &n);
    uint32_t compound_literal_of(uint32_t value, cc::AstQualifiedType t);
    bool static_zero_initialization(const Entity &x, uint32_t s, TokenIndex at);
    void address_taken(uint32_t lvalue);

    /* statements */
    uint32_t statement(uint32_t n);
    /* detached: the record alone (its template, constraints and clobbers),
       for the direct builder's inlined copy of a body this lowering did not
       walk; the operands are the builder's own */
    uint32_t asm_statement(const SemanticNode &n, bool detached = false);
    /* each asm statement lowered, and the code generator's record of it */
    struct AsmRecord {
        const SemanticNode *node = nullptr;
        uint32_t index = 0;
    };
    OwnedArray<AsmRecord> asm_records;
    static bool direct_asm_statement(void *self, const SemanticNode &n,
                                     uint32_t *index);
    bool labels_declaration(uint32_t item) const;
    uint32_t empty_label(uint32_t item);
    void block_items(uint32_t first, uint32_t count, OwnedArray<uint32_t> &out);
    void initialized_declaration(const SemanticNode &n,
                                 OwnedArray<uint32_t> &out);
    void initialized_variable(const SemanticNode &n, OwnedArray<uint32_t> &out);
    void declaration_items(const SemanticNode &n, OwnedArray<uint32_t> &out);
    bool unreached_static(const SemanticNode &n);
    uint32_t scoped_block(const SemanticNode &n, uint32_t prefix);
    uint32_t loop_body(uint32_t n, bool is_switch);
    uint32_t loop(uint32_t cond_node, uint32_t step_node, uint32_t body_node,
                  TokenIndex at);
    /* the statements of a condition that does not declare: none */
    OwnedArray<uint32_t> no_statements;
    uint32_t block(const uint32_t *items, uint32_t count);
    uint32_t declaration(const SemanticNode &n);
    /* a condition's value; a condition that declares has its
       declaration's statements appended to out, its variable live */
    uint32_t condition(uint32_t n, OwnedArray<uint32_t> &out,
                       bool in_block = true);
    uint32_t label(uint32_t identifier);
    bool function_definition(EntityIndex e);
    /* an inline function, a static one of a system header, or a member of
       an implicit instantiation ([temp.inst]/4: instantiated where used),
       that cannot be lowered is dropped, and a use of it refused: clang
       emits none that nothing uses (<immintrin.h> defines hundreds over
       builtins vcc lacks); one a use already named is not */
    bool function_definition_or_drop(EntityIndex e);
    /* per entity: a use made its symbol (symbol(), not declaring) */
    OwnedArray<uint8_t, EntityIndex> used_symbols;
    struct DroppedFunction {
        EntityIndex entity;
        LoweringFailure failure;
    };
    OwnedArray<DroppedFunction> dropped_functions;
    /* [basic.def.odr]/11: the inline functions the analysis did not find
       needed, lowered at the end only if a lowered definition uses them
       (lower_waiting_functions); 0 for one lowered */
    OwnedArray<EntityIndex> waiting_functions;
    /* by entity: whether it is in waiting_functions now */
    OwnedArray<uint8_t, EntityIndex> is_waiting;
    bool lowering_waiting = false;
    bool lower_waiting_functions();
    bool variable_definition(EntityIndex e);
    bool raw_bit_field(uint32_t index, const Entity &m, uint64_t base,
                       OwnedArray<uint8_t> &bytes);
    bool raw_object(uint32_t s, QualifiedType object, uint32_t definition);
    bool raw_object_bytes(uint32_t index, QualifiedType object, uint64_t base,
                          EntityIndex complete, uint64_t at,
                          OwnedArray<uint8_t> &bytes,
                          OwnedArray<cc::RawRelocation> &relocations);
    bool calls_immediate_function(const SemanticNode &n) const;
    uint32_t wide_integer(QualifiedType t, unsigned __int128 v);
    bool nonnull_address(uint32_t n) const;
    bool null_pointer(uint32_t n) const;
    bool needs_run_time(uint32_t n) const;
};

/* the C token of an operator, and whether it is a comparison
   (operators-and-calls.cpp) */
int c_operator(PreprocessingOpOrPunc op);
bool is_comparison(int op);

} // namespace cplusplus::lowering

#endif
