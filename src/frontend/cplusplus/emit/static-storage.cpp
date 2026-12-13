/* static-storage.cpp: static storage: zero, dynamic and guarded initialization, destruction at exit (emit-internal.h) */
#include <array>
#include "emit-internal.h"
#include "frontend/cplusplus/print.h"

namespace cplusplus::emission
{

/*
 * [basic.start.static]/2: "If constant initialization is not performed, a
 * variable with static storage duration ... is zero-initialized", which
 * for "a scalar type" is "the value obtained by converting the integer
 * literal 0 to T" ([dcl.init]/6.1): the null member pointer value, which
 * [abi:data-member-pointers] represents as -1, not C's zero bits.  A
 * pointer to data member without an initializer gets it; one inside a
 * class or array that is not constant-initialized is not lowered.
 */
bool CEmitter::static_zero_initialization(const Entity &x, uint32_t s,
                                          TokenIndex at)
{
    if (!analysis.holds_data_member_pointer(x.type))
        return true;
    if (x.definition && constants.constant_initializer(x.definition))
        return true;
    /* (the zero value; a dynamic initializer overwrites it) */
    uint32_t zero = zero_with_null_members(x.type, at);
    if (!zero)
        return false;
    cc::ast_builder_symbol_body(c, s, zero);
    return true;
}

/*
 * The initializer of a zero-initialized object of type t whose pointers to
 * data members are -1: all of a bound array's elements, and a class's
 * members that hold one (the rest zero bits).  A union, a class with
 * virtual bases or a base holding one is not lowered.
 */
uint32_t CEmitter::zero_with_null_members(QualifiedType t, TokenIndex at)
{
    const struct Type &r = record(t);
    if (r.kind == Type::Kind::PointerToMember)
        return null_member_pointer(t, at);
    OwnedArray<uint32_t> values;
    cc::AstQualifiedType made = type(t, at);
    if (r.kind == Type::Kind::Array && r.bound_known && r.bound) {
        uint32_t element = zero_with_null_members(r.operand, at);
        if (!element)
            return 0;
        values.append(0);
        values.append(static_cast<uint32_t>(r.bound - 1));
        values.append(element);
        return make(cc::AstNodeInitializer, made, 0,
                    cc::ast_builder_list(c, values.data(), values.size()), 1, 1,
                    0);
    }
    /* (a virtual base is no member of members_of: its pointers would be
       missed) */
    if (r.kind != Type::Kind::ClassType ||
        analysis.entity_table[r.entity].union_ ||
        analysis.entity_table[r.entity].details().virtual_base_count) {
        fail("a pointer to data member zero-initialized as part of an object",
             at);
        return 0;
    }
    for (EntityIndex member :
         analysis.members_of(analysis.entity_table[r.entity])) {
        const Entity &m = analysis.entity_table[member];
        if (!analysis.initializer_member(member) ||
            !analysis.holds_data_member_pointer(m.type))
            continue;
        if (m.base_subobject || tail_reused[member]) {
            fail("a pointer to data member zero-initialized in a base", at);
            return 0;
        }
        uint32_t value = zero_with_null_members(m.type, at);
        if (!value)
            return 0;
        while (values.size() <= c_fields[member])
            values.append(0);
        values[c_fields[member]] = value;
    }
    return make(cc::AstNodeInitializer, made, 0,
                cc::ast_builder_list(c, values.data(), values.size()),
                values.size(), 0, 0);
}

/* a function void name(void) of internal linkage, named as written (its
   body to come) */
uint32_t CEmitter::generated_function(const char *base)
{
    bool used = false;
    for (const char *n : generated_names)
        used = used || !strcmp(n, base);
    OwnedBuffer name;
    common::buffer_string_append(name.get(), base);
    if (used)
        print(name.get(), ".", ++generated_suffix);
    else
        generated_names.append(base);
    return local_function(name.data(), name.size());
}

uint32_t CEmitter::local_function(const char *name, size_t length)
{
    cc::AstQualifiedType f = cc::ast_builder_type_function(c, void_type);
    uint32_t s = cc::ast_builder_symbol(c, cc::AstSymbolFunction, name, length,
                                        f, cc::AstStorageStatic, 0, 0);
    OwnedBuffer written;
    if (target_id == pp::PpDarwin)
        common::buffer_string_append(written.get(), "_");
    common::buffer_append(written.get(), name, length);
    cc::ast_builder_symbol_assembler_name(c, s, written.data(), written.size());
    cc::ast_builder_toplevel(c, s);
    return s;
}

/* the run time's function name, declared on first use, in slot */
void CEmitter::runtime_symbol(
    uint32_t &slot, const char *name, cc::AstQualifiedType result,
    CheckedSpan<const cc::AstQualifiedType> parameters)
{
    cc::AstQualifiedType ft = cc::ast_builder_type_function(
        c, result, parameters.data(), static_cast<uint32_t>(parameters.size()),
        false);
    if (!slot) {
        slot = cc::ast_builder_symbol(c, cc::AstSymbolFunction, name,
                                      strlen(name), ft, cc::AstStorageNone,
                                      cc::AstSymbolFlagGlobal, 0);
        cc::ast_builder_toplevel(c, slot);
    }
    cc::ast_builder_symbol_flags_add(c, slot, cc::AstSymbolFlagUsed);
    if (!strcmp(name, "__cxa_throw") || !strcmp(name, "__cxa_rethrow") ||
        !strncmp(name, "__cxa_bad_", 10))
        body_may_throw = true;
}

/* the registration function and __dso_handle, declared before a call of
   them is built (the direct builder makes the call) */
void CEmitter::declare_atexit(bool thread_local_var)
{
    cc::AstQualifiedType pointer = pointer_to(void_type);
    cc::AstQualifiedType dt =
        cc::ast_builder_type_function(c, void_type, &pointer, 1, false);
    cc::AstQualifiedType byte = cc::ast_builder_type_basic(cc::AstTypeChar);
    if (!dso_handle) {
        dso_handle = cc::ast_builder_symbol(
            c, cc::AstSymbolVariable, "__dso_handle", 12, byte,
            cc::AstStorageExtern, cc::AstSymbolFlagGlobal, 0);
        cc::ast_builder_toplevel(c, dso_handle);
    }
    cc::ast_builder_symbol_flags_add(c, dso_handle, cc::AstSymbolFlagUsed);
    std::array<cc::AstQualifiedType, 3> parameters = {pointer_to(dt), pointer,
                                                      pointer};
    uint32_t *registration = &cxa_atexit;
    const char *name = "__cxa_atexit";
    if (thread_local_var) {
        registration = &cxa_thread_atexit;
        name = "__cxa_thread_atexit";
    }
    uint32_t &slot = *registration;
    if (!slot) {
        cc::AstQualifiedType ft = cc::ast_builder_type_function(
            c, cc::ast_builder_type_basic(cc::AstTypeInt), parameters.data(), 3,
            false);
        slot = cc::ast_builder_symbol(c, cc::AstSymbolFunction, name,
                                      strlen(name), ft, cc::AstStorageNone,
                                      cc::AstSymbolFlagGlobal, 0);
        cc::ast_builder_toplevel(c, slot);
    }
    cc::ast_builder_symbol_flags_add(c, slot, cc::AstSymbolFlagUsed);
}

/* [basic.start.term]/3, [abi:dso-dtor]: "__cxa_atexit(f, p, d) ... f(p)
   is called when the shared object d is unloaded": the complete object
   destructor of the object at address object, registered for
   __dso_handle's module, as clang does */
void CEmitter::static_destruction(EntityIndex e, TokenIndex at)
{
    const Entity &x = analysis.entity_table[e];
    QualifiedType object;
    EntityIndex destructor = element_destructor(x.type, object);
    if (!destructor)
        return;
    uint32_t s = symbol(e, at);
    if (!s)
        return;
    uint32_t d = special_callee(destructor, at);
    if (!d)
        return;
    declare_atexit(x.c11_thread_local);
    if (!element_count(x.type, object)) {
        cc::ast_builder_symbol_flags_add(c, d, cc::AstSymbolFlagAddressTaken);
        return;
    }
    /* [class.dtor]/13, [impl.clang]: __cxx_global_array_dtor (then
       .1, ...), destroying the elements in reverse order */
    uint32_t f = generated_function("__cxx_global_array_dtor");
    cc::ast_builder_symbol_body(c, f, block());
    cc::ast_builder_symbol_flags_add(c, f,
                                     cc::AstSymbolFlagDefined |
                                         cc::AstSymbolFlagUsed |
                                         cc::AstSymbolFlagAddressTaken);
    static_storage.append({.owner = e, .temporary = 0, .destroyer = f});
    direct_destroy_array(f, s, x.type, at, x.c11_thread_local);
}

/* [abi:guards]: the guard variable of local static e (in function), made
   once; 0 after a failure */
uint32_t CEmitter::guard_symbol(EntityIndex e, EntityIndex function,
                                TokenIndex at)
{
    bool weak_guard = analysis.entity_table[function].inline_ &&
                      analysis.entity_table[function].linkage_of_name !=
                          Entity::Linkage::Internal &&
                      !analysis.unit_local(function);
    OwnedBuffer guard_name;
    if (!itanium_guard_variable_name(analysis, tokens.pp, e,
                                     guard_name.get())) {
        fail("an entity whose symbol is not mangled", at);
        return 0;
    }
    OwnedBuffer written;
    if (target_id == pp::PpDarwin)
        common::buffer_string_append(written.get(), "_");
    common::buffer_append(written.get(), guard_name.data(), guard_name.size());
    cc::AstQualifiedType i64 =
        cc::ast_builder_type_basic(cc::AstTypeUnsignedLongLong);
    uint32_t guard = 0;
    uint32_t per_thread = 0;
    if (analysis.entity_table[e].c11_thread_local)
        per_thread = cc::AstSymbolFlagThread;
    for (size_t i = 0; i < guarded_entities.size(); i++)
        if (guarded_entities[i] == e)
            guard = guards[i];
    bool made = guard != 0;
    if (!made && weak_guard) {
        guard = cc::ast_builder_symbol(
            c, cc::AstSymbolVariable, guard_name.data(), guard_name.size(), i64,
            cc::AstStorageNone,
            cc::AstSymbolFlagGlobal | cc::AstSymbolFlagWeak |
                cc::AstSymbolFlagComdat | cc::AstSymbolFlagDefined |
                cc::AstSymbolFlagUsed | per_thread,
            0);
        cc::ast_builder_toplevel(c, guard);
    } else if (!made) {
        guard = cc::ast_builder_symbol(
            c, cc::AstSymbolVariable, guard_name.data(), guard_name.size(), i64,
            cc::AstStorageStatic, per_thread, 1);
        cc::ast_builder_symbol_flags_add(c, guard, cc::AstSymbolFlagDefined);
    }
    if (!made) {
        guarded_entities.append(e);
        guards.append(guard);
    }
    if (!made) {
        cc::ast_builder_symbol_assembler_name(c, guard, written.data(),
                                              written.size());
        cc::ast_builder_symbol_keep(c, guard);
    }
    return guard;
}

/* the symbols a guarded static's code calls, for the direct builder when
   the lowering did not reach the declaration (it stopped at a construct of
   its own it does not handle): what guarded_initialization declares as it
   goes */
bool CEmitter::guarded_static_symbols(EntityIndex e)
{
    EntityIndex function = enclosing_function(e);
    if (!function)
        return false;
    uint32_t s = symbol(e, TokenIndex());
    if (!s)
        return false;
    cc::ast_builder_symbol_flags_add(c, s, cc::AstSymbolFlagDefined);
    cc::ast_builder_symbol_keep(c, s);
    uint32_t guard = guard_symbol(e, function, TokenIndex());
    if (!guard)
        return false;
    cc::AstQualifiedType i64 =
        cc::ast_builder_type_basic(cc::AstTypeUnsignedLongLong);
    cc::AstQualifiedType i64p = pointer_to(i64);
    cc::AstQualifiedType int_type = cc::ast_builder_type_basic(cc::AstTypeInt);
    runtime_symbol(guard_release, "__cxa_guard_release", void_type, {&i64p, 1});
    runtime_symbol(guard_acquire, "__cxa_guard_acquire", int_type, {&i64p, 1});
    cc::AstQualifiedType vp = pointer_to(void_type);
    if (cc::ast_builder_exceptions_enabled(c))
        runtime_symbol(guard_abort, "__cxa_guard_abort", void_type, {&vp, 1});
    QualifiedType element;
    if (element_destructor(analysis.entity_table[e].type, element))
        declare_atexit(analysis.entity_table[e].c11_thread_local);
    return true;
}

/*
 * [basic.start.dynamic]/2: "Dynamic initialization of non-block variables
 * ... Within a single translation unit, the initialization of ... variables
 * with ordered initialization is sequenced before ... initialization of
 * the variables defined later in the translation unit."  [impl.clang]: one
 * internal function per variable, __cxx_global_var_init (then .1, .2,
 * ...), called in order by _GLOBAL__sub_I_<the source file's name>, which
 * .init_array runs before main ([basic.start.dynamic]/5 lets it).
 */
/* the function initializing the static variable e (or, only_destroy,
   registering its destruction), its call appended to initializers */
bool CEmitter::global_initializer(EntityIndex e, bool only_destroy)
{
    const Entity &x = analysis.entity_table[e];
    const SemanticNode &init = node(x.definition);
    uint32_t f = generated_function("__cxx_global_var_init");
    in_function = true;
    labels.clear();
    live.clear();
    /* [basic.start.term]/3: registered with __cxa_atexit once
       constructed ([abi:dso-dtor]) */
    if (!*failure.what)
        static_destruction(e, init.at);
    in_function = false;
    if (*failure.what)
        return false;
    uint32_t guarded_by = 0;
    if (x.inline_ && x.linkage_of_name != Entity::Linkage::Internal &&
        !analysis.unit_local(e)) {
        /* [basic.start.dynamic]/1, [abi:guards]: guard an inline variable's
           dynamic initialization with a weak guard variable */
        OwnedBuffer guard_name;
        if (!itanium_guard_variable_name(analysis, tokens.pp, e,
                                         guard_name.get()))
            return fail("an entity whose symbol is not mangled", init.at);
        cc::AstQualifiedType guard_type =
            cc::ast_builder_type_basic(cc::AstTypeLongLong);
        uint32_t guard = cc::ast_builder_symbol(
            c, cc::AstSymbolVariable, guard_name.data(), guard_name.size(),
            guard_type, cc::AstStorageNone,
            cc::AstSymbolFlagGlobal | cc::AstSymbolFlagWeak |
                cc::AstSymbolFlagComdat | cc::AstSymbolFlagDefined |
                cc::AstSymbolFlagUsed,
            0);
        cc::ast_builder_symbol_keep(c, guard);
        cc::ast_builder_toplevel(c, guard);
        guarded_by = guard;
    }
    cc::ast_builder_symbol_body(c, f, block());
    cc::ast_builder_symbol_flags_add(
        c, f, cc::AstSymbolFlagDefined | cc::AstSymbolFlagUsed);
    /* [basic.start.static]/2: a constexpr variable is constant-initialized,
       so it holds its value before any dynamic initialization.  Where vcc
       has no constant data for it, its code runs first: a template's static
       members, then the other constexpr variables (copies of those), then
       the rest */
    bool member_of_specialization =
        x.instantiation ||
        (x.enclosing && analysis.entity_table[x.enclosing].instantiation);
    if (x.details().gnu_priority) {
        /* [ext:gnu_attributes] init_priority(N): [impl.clang] the
           variable's function is called by the function of its priority
           (dynamic_initialization) */
        PrioritizedInitializer p;
        p.priority = x.details().gnu_priority;
        p.call = f;
        prioritized_initializers.append(p);
    } else if (!x.constexpr_ || only_destroy)
        initializers.append(f);
    else if (member_of_specialization)
        constant_member_initializers.append(f);
    else
        constant_initializers.append(f);
    return direct_function(e, f, init.at, 0,
                           {.kind = codegen::Synthesis::Kind::Initialize,
                            .guard = guarded_by,
                            .constant = only_destroy});
}

bool CEmitter::needs_thread_wrapper(EntityIndex e) const
{
    /* (Microsoft ABI) no _ZTH/_ZTW: a thread-local another translation unit
       defines is reached directly, through the TLS directory */
    if (tokens.files.behavior.microsoft_abi &&
        !analysis.entity_table[e].defined)
        return false;
    return constants.needs_thread_wrapper(e);
}

/* the symbol prefix + the encoding of variable e's name ([abi:mangling]
   special names: TH, TW), of type f, with the variable's linkage */
uint32_t CEmitter::thread_symbol(EntityIndex e, const char *prefix,
                                 cc::AstQualifiedType f, TokenIndex at)
{
    OwnedBuffer symbol_name;
    if (!itanium_symbol_name(analysis, tokens.pp, e, symbol_name.get(), 0)) {
        fail("an entity whose symbol is not mangled", at);
        return 0;
    }
    OwnedBuffer name;
    common::buffer_string_append(name.get(), prefix);
    if (symbol_name.size() > 2 && !memcmp(symbol_name.data(), "_Z", 2)) {
        common::buffer_append(name.get(), symbol_name.data() + 2,
                              symbol_name.size() - 2);
    } else {
        print(name.get(), symbol_name.size());
        common::buffer_append(name.get(), symbol_name.data(),
                              symbol_name.size());
    }
    int storage = cc::AstStorageNone;
    uint32_t flags = cc::AstSymbolFlagGlobal;
    symbol_linkage(e, storage, flags);
    const Entity &x = analysis.entity_table[e];
    if (!x.defined) {
        storage = cc::AstStorageExtern;
        flags = cc::AstSymbolFlagGlobal;
        if (prefix[3] == 'H')
            flags |= cc::AstSymbolFlagWeak;
        else
            flags |= cc::AstSymbolFlagWeak | cc::AstSymbolFlagComdat;
        if (prefix[3] == 'W')
            storage = cc::AstStorageNone;
    }
    if (prefix[3] == 'W' && x.defined && storage != cc::AstStorageStatic)
        /* [impl.clang] weak_odr whatever the variable's binding: every
           translation unit that names it has a wrapper of its own */
        flags = cc::AstSymbolFlagGlobal | cc::AstSymbolFlagWeak |
                cc::AstSymbolFlagComdat;
    uint32_t s = cc::ast_builder_symbol(c, cc::AstSymbolFunction, name.data(),
                                        name.size(), f, storage, flags, 0);
    OwnedBuffer written;
    if (target_id == pp::PpDarwin)
        common::buffer_string_append(written.get(), "_");
    common::buffer_append(written.get(), name.data(), name.size());
    cc::ast_builder_symbol_assembler_name(c, s, written.data(), written.size());
    cc::ast_builder_toplevel(c, s);
    return s;
}

/* the body of a function of calls: a call statement of each callee.  The
   direct builder makes the code; the call graph (which function runs once, so
   inlines) reads these */
uint32_t CEmitter::calls_body(const OwnedArray<uint32_t> &callees)
{
    cc::AstQualifiedType ft = cc::ast_builder_type_function(c, void_type);
    OwnedArray<uint32_t> statements;
    for (uint32_t f : callees) {
        cc::ast_builder_symbol_flags_add(c, f, cc::AstSymbolFlagUsed);
        uint32_t callee = cast(make(cc::AstNodeVariable, ft, f, 0, 0, 0, 0),
                               pointer_to(ft), cc::AstCastFunctionDecay);
        statements.append(c_statement(
            c, make(cc::AstNodeCall, void_type, callee, 0, 0, 0, 0)));
    }
    return block(statements);
}

/* [impl.clang] a definition with constant initialization other translation
   units may name through _ZTW: its wrapper only returns the object.  Not an
   inline variable's (clang emits none; an implicit instantiation's it
   does), nor on Darwin */
bool CEmitter::exports_thread_wrapper(EntityIndex e) const
{
    return constants.exports_thread_wrapper(e, target_id == pp::PpDarwin);
}

/* the index in thread_variables of e's, its _ZTW and _ZTH declared and the
   wrapper defined: run the initialization (an _ZTH another translation
   unit may not define; none where there is nothing to run), return the
   thread's object, or what a reference refers to */
size_t CEmitter::thread_entry(EntityIndex e, TokenIndex at)
{
    for (size_t i = 0; i < thread_variables.size(); i++)
        if (thread_variables[i].variable == e)
            return i;
    const Entity &x = analysis.entity_table[e];
    uint32_t s = symbol(e, at);
    cc::AstQualifiedType t = type(x.type, at);
    cc::AstQualifiedType result = thread_result(e, t);
    cc::AstQualifiedType ft = cc::ast_builder_type_function(c, void_type);
    bool initialized = !x.defined || needs_thread_wrapper(e);
    ThreadSymbols made;
    made.variable = e;
    made.init = 0;
    if (initialized)
        made.init = thread_symbol(e, "_ZTH", ft, at);
    made.wrapper =
        thread_symbol(e, "_ZTW", cc::ast_builder_type_function(c, result), at);
    if (!s || (initialized && !made.init) || !made.wrapper)
        return SIZE_MAX;
    cc::ast_builder_symbol_flags_add(c, s, cc::AstSymbolFlagUsed);
    cc::ast_builder_symbol_visibility(c, made.wrapper, "hidden", 6);
    if (!x.defined)
        cc::ast_builder_symbol_flags_add(c, made.init,
                                         cc::AstSymbolFlagAddressTaken);
    else if (initialized)
        cc::ast_builder_symbol_flags_add(c, made.init, cc::AstSymbolFlagUsed);
    cc::ast_builder_symbol_body(c, made.wrapper, block());
    cc::ast_builder_symbol_flags_add(c, made.wrapper, cc::AstSymbolFlagDefined);
    if (!direct_function(
            EntityIndex(), made.wrapper, at, 0,
            {.kind = codegen::Synthesis::Kind::ThreadWrapper,
             .target = made.init,
             .object = s,
             .model = thread_model(x.defined || x.linkage_of_name ==
                                                    Entity::Linkage::Internal),
             .weak = !x.defined,
             .reference = is_reference(x.type)}))
        return SIZE_MAX;
    thread_variables.append(made);
    return thread_variables.size() - 1;
}

/* what _ZTW of variable e, lowered to type t, returns: a reference is
   already the pointer to what it refers to */
cc::AstQualifiedType CEmitter::thread_result(EntityIndex e,
                                             cc::AstQualifiedType t)
{
    if (is_reference(analysis.entity_table[e].type))
        return t;
    return pointer_to(t);
}

/* the definition of thread_local variable e that code initializes or
   destroys: its function, and what _ZTH does */
bool CEmitter::thread_initializer(EntityIndex e)
{
    const Entity &x = analysis.entity_table[e];
    TokenIndex at = {};
    if (x.definition)
        at = node(x.definition).at;
    size_t entry = thread_entry(e, at);
    if (entry == SIZE_MAX)
        return false;
    uint32_t init = thread_variables[entry].init;
    uint32_t f = generated_function("__cxx_global_var_init");
    in_function = true;
    labels.clear();
    live.clear();
    if (!*failure.what)
        static_destruction(e, at);
    in_function = false;
    if (*failure.what)
        return false;
    cc::ast_builder_symbol_body(c, f, block());
    cc::ast_builder_symbol_flags_add(
        c, f, cc::AstSymbolFlagDefined | cc::AstSymbolFlagUsed);
    int storage = cc::AstStorageNone;
    uint32_t flags = cc::AstSymbolFlagGlobal;
    symbol_linkage(e, storage, flags);
    if (!direct_function(
            e, f, at, 0,
            {.kind = codegen::Synthesis::Kind::Initialize,
             .constant =
                 !x.definition || constants.constant_initializer(x.definition),
             .model = thread_model(true),
             .per_thread = true}))
        return false;
    uint32_t guarded_by = 0;
    OwnedArray<uint32_t> inner;
    if (flags & cc::AstSymbolFlagWeak) {
        /* unordered or partially ordered ([basic.start.dynamic]/1): its
           own guard, shared by the copies */
        OwnedBuffer guard_name;
        if (!itanium_guard_variable_name(analysis, tokens.pp, e,
                                         guard_name.get()))
            return fail("an entity whose symbol is not mangled", at);
        cc::AstQualifiedType byte = cc::ast_builder_type_basic(cc::AstTypeChar);
        uint32_t guard = cc::ast_builder_symbol(
            c, cc::AstSymbolVariable, guard_name.data(), guard_name.size(),
            byte, cc::AstStorageNone,
            cc::AstSymbolFlagGlobal | cc::AstSymbolFlagWeak |
                cc::AstSymbolFlagComdat | cc::AstSymbolFlagDefined |
                cc::AstSymbolFlagUsed | cc::AstSymbolFlagThread,
            0);
        cc::ast_builder_symbol_keep(c, guard);
        cc::ast_builder_toplevel(c, guard);
        guarded_by = guard;
        cc::ast_builder_symbol_flags_add(c, f, cc::AstSymbolFlagUsed);
        inner.append(f);
    } else {
        cc::ast_builder_symbol_flags_add(c, f, cc::AstSymbolFlagUsed);
        tls_calls.append(f);
        if (!tls_init)
            tls_init = local_function("__tls_init", 10);
        cc::ast_builder_symbol_flags_add(c, tls_init, cc::AstSymbolFlagUsed);
        inner.append(tls_init);
    }
    cc::ast_builder_symbol_body(c, init, calls_body(inner));
    cc::ast_builder_symbol_flags_add(
        c, init, cc::AstSymbolFlagDefined | cc::AstSymbolFlagUsed);
    cc::ast_builder_symbol_keep(c, init);
    return direct_thread_calls(init, guarded_by, inner);
}

bool CEmitter::thread_initialization()
{
    if (!tls_init)
        return true;
    uint32_t guard = cc::ast_builder_symbol(
        c, cc::AstSymbolVariable, "__tls_guard", 11,
        cc::ast_builder_type_basic(cc::AstTypeChar), cc::AstStorageStatic,
        cc::AstSymbolFlagThread | cc::AstSymbolFlagDefined, 0);
    cc::ast_builder_toplevel(c, guard);
    cc::ast_builder_symbol_body(c, tls_init, calls_body(tls_calls));
    cc::ast_builder_symbol_flags_add(c, tls_init, cc::AstSymbolFlagDefined);
    return direct_thread_calls(tls_init, guard, tls_calls);
}

bool CEmitter::dynamic_initialization()
{
    /* [ext:gnu_attributes] init_priority: [impl.clang] one function per
       priority, _GLOBAL__I_ and the priority in six digits, an entry of
       .init_array.<priority>, before the file's own; those of a smaller
       priority first, a priority's variables in the order of their
       definitions */
    OwnedArray<uint32_t> priorities;
    for (const PrioritizedInitializer &p : prioritized_initializers) {
        bool seen = false;
        for (uint32_t q : priorities)
            if (q == p.priority)
                seen = true;
        if (!seen)
            priorities.append(p.priority);
    }
    for (size_t i = 1; i < priorities.size(); i++)
        for (size_t k = i; k && priorities[k - 1] > priorities[k]; k--) {
            uint32_t swap = priorities[k];
            priorities[k] = priorities[k - 1];
            priorities[k - 1] = swap;
        }
    for (uint32_t priority : priorities) {
        OwnedBuffer prioritized_name;
        common::buffer_string_append(prioritized_name.get(), "_GLOBAL__I_");
        std::array<char, 6> digits;
        uint32_t rest = priority;
        for (int d = 5; d >= 0; d--) {
            digits[static_cast<size_t>(d)] = static_cast<char>('0' + rest % 10);
            rest /= 10;
        }
        common::buffer_append(prioritized_name.get(), digits.data(), 6);
        uint32_t function =
            local_function(prioritized_name.data(), prioritized_name.size());
        OwnedArray<uint32_t> calls;
        for (const PrioritizedInitializer &p : prioritized_initializers)
            if (p.priority == priority)
                calls.append(p.call);
        cc::ast_builder_symbol_body(c, function, calls_body(calls));
        cc::ast_builder_symbol_flags_add(c, function, cc::AstSymbolFlagDefined);
        cc::ast_builder_symbol_constructor(c, function);
        cc::ast_builder_symbol_priority(c, function, priority);
        if (!direct_calls(function, calls))
            return false;
    }
    if (initializers.empty() && constant_initializers.empty() &&
        constant_member_initializers.empty())
        return true;
    OwnedBuffer name;
    common::buffer_string_append(name.get(), "_GLOBAL__sub_I_");
    const char *base = main_path;
    if (!base)
        base = "";
    for (const char *p = base; *p; p++)
        if (*p == '/')
            base = p + 1;
    /* [impl.clang]: the file's name with each character that cannot
       continue a pp-number ([lex.ppnumber]: a letter, a digit, _ or .)
       replaced by _ */
    for (const char *p = base; *p; p++) {
        char k = *p;
        if (!((k >= 'a' && k <= 'z') || (k >= 'A' && k <= 'Z') ||
              (k >= '0' && k <= '9') || k == '_' || k == '.'))
            k = '_';
        common::buffer_append(name.get(), &k, 1);
    }
    uint32_t start = local_function(name.data(), name.size());
    OwnedArray<uint32_t> ordered;
    for (uint32_t one : constant_member_initializers)
        ordered.append(one);
    for (uint32_t one : constant_initializers)
        ordered.append(one);
    for (uint32_t one : initializers)
        ordered.append(one);
    cc::ast_builder_symbol_body(c, start, calls_body(ordered));
    cc::ast_builder_symbol_flags_add(c, start, cc::AstSymbolFlagDefined);
    cc::ast_builder_symbol_constructor(c, start);
    return direct_calls(start, ordered);
}

} // namespace cplusplus::emission
