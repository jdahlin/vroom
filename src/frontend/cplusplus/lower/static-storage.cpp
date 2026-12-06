/* static-storage.cpp: static storage: zero, dynamic and guarded initialization, destruction at exit (lower-internal.h) */
#include <array>
#include "lower-internal.h"

namespace cplusplus::lowering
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
bool c_lowering::static_zero_initialization(const entity &x, uint32_t s,
                                            token_index at)
{
    if (!holds_data_member_pointer(x.type))
        return true;
    if (x.definition && constant_initializer(x.definition))
        return true;
    if (!x.definition && record(x.type).kind == type::Kind::pointer_to_member) {
        cc::ast_builder_symbol_body(c, s, null_member_pointer(x.type, at));
        return true;
    }
    fail("a pointer to data member zero-initialized as part of an object", at);
    return false;
}

/* a function void name(void) of internal linkage, named as written (its
   body to come) */
uint32_t c_lowering::generated_function(const char *base)
{
    bool used = false;
    for (const char *n : generated_names)
        used = used || !strcmp(n, base);
    owned_buffer name;
    common::buffer_string_append(name.get(), base);
    if (used)
        common::buffer_format_append(name.get(), ".%u", ++generated_suffix);
    else
        generated_names.append(base);
    return local_function(name.data(), name.size());
}

uint32_t c_lowering::local_function(const char *name, size_t length)
{
    cc::ast_qualified_type f =
        cc::ast_builder_type_function(c, void_type, nullptr, 0, false);
    uint32_t s =
        cc::ast_builder_symbol(c, cc::AST_SYMBOL_FUNCTION, name, length, f,
                               cc::AST_STORAGE_STATIC, 0, 0);
    owned_buffer written;
    if (target_id == pp::PP_DARWIN)
        common::buffer_string_append(written.get(), "_");
    common::buffer_append(written.get(), name, length);
    cc::ast_builder_symbol_assembler_name(c, s, written.data(), written.size());
    cc::ast_builder_toplevel(c, s);
    return s;
}

/* the initialization of variable e of static storage duration by
   initializer init, as an expression: a constructor's call or an
   assignment */
uint32_t c_lowering::initialization(entity_index e, uint32_t init,
                                    token_index at)
{
    uint32_t s = symbol(e, at);
    if (!s)
        return 0;
    qualified_type t = analysis.entity_table[e].type;
    cc::ast_qualified_type u = type(t, at);
    /* [dcl.init.aggr]/4: an array's elements, some not constant, are each
       initialized in order in the zeroed object ([basic.start.static]/2):
       an array is not assigned */
    if (node(init).kind == semantic_node::Kind::initializer_list &&
        record(t).kind == type::Kind::array)
        return initialize_list_into(c_variable(c, s, u), t,
                                    ast_unqualified_type(u), init);
    return initialize_into(s, t, u, init);
}

/* [intro.execution]/5.3: the initialization of a static variable, a
   full-expression whose temporaries are made and destroyed with it */
void c_lowering::static_initialization(entity_index e, uint32_t init,
                                       owned_array<uint32_t> &out,
                                       token_index at)
{
    /* (in a function's block, where [except.ctor]/3's guards go) */
    collection k = collect(in_function);
    owned_array<uint32_t> after;
    uint32_t list = init;
    if (list && node(list).kind == semantic_node::Kind::bind_reference)
        list = node(list).a;
    static_backing = nullptr;
    if (list)
        static_backing = backing_array(list);
    /* [class.temporary]/6: a local static reference's temporary has static
       storage as a namespace-scope one's does */
    bool local = !static_owner && init &&
                 (node(init).kind == semantic_node::Kind::bind_reference ||
                  static_backing);
    if (local) {
        static_owner = e;
        static_temporaries = 0;
        if (node(init).kind == semantic_node::Kind::bind_reference)
            static_root = init;
    }
    uint32_t done = initialization(e, init, at);
    if (local) {
        static_owner = 0;
        static_root = 0;
    }
    static_backing = nullptr;
    collected(k, out, after);
    if (!done)
        return;
    out.append(c_statement(c, done));
    for (uint32_t a : after)
        out.append(a);
}

/* a call of the run time's function name (declared on first use, in
   slot) */
uint32_t c_lowering::runtime_call(uint32_t &slot, const char *name,
                                  cc::ast_qualified_type result,
                                  const cc::ast_qualified_type *parameters,
                                  const uint32_t *arguments, uint32_t count)
{
    cc::ast_qualified_type ft =
        cc::ast_builder_type_function(c, result, parameters, count, false);
    if (!slot) {
        slot = cc::ast_builder_symbol(c, cc::AST_SYMBOL_FUNCTION, name,
                                      strlen(name), ft, cc::AST_STORAGE_NONE,
                                      cc::AST_SYMBOL_FLAG_GLOBAL, 0);
        cc::ast_builder_toplevel(c, slot);
    }
    cc::ast_builder_symbol_flags_add(c, slot, cc::AST_SYMBOL_FLAG_USED);
    if (!strcmp(name, "__cxa_throw") || !strcmp(name, "__cxa_rethrow") ||
        !strncmp(name, "__cxa_bad_", 10))
        body_may_throw = true;
    uint32_t callee = cast(make(cc::AST_NODE_VARIABLE, ft, slot, 0, 0, 0, 0),
                           pointer_to(ft), cc::AST_CAST_FUNCTION_DECAY);
    owned_array<uint32_t> all;
    for (uint32_t i = 0; i < count; i++) {
        if (!arguments[i])
            return 0;
        cc::ast_qualified_type a = type_of(arguments[i]);
        if (a == parameters[i])
            all.append(arguments[i]);
        else
            all.append(cast(arguments[i], parameters[i],
                            cc::AST_CAST_POINTER_TO_POINTER));
    }
    return make(cc::AST_NODE_CALL, result, callee,
                cc::ast_builder_list(c, all.data(), count), count, 0, 0);
}

/* [basic.start.term]/3, [abi:dso-dtor]: "__cxa_atexit(f, p, d) ... f(p)
   is called when the shared object d is unloaded": the complete object
   destructor of the object at address object, registered for
   __dso_handle's module, as clang does */
void c_lowering::static_destruction(entity_index e, owned_array<uint32_t> &out,
                                    token_index at)
{
    const entity &x = analysis.entity_table[e];
    qualified_type object;
    entity_index destructor = element_destructor(x.type, object);
    if (!destructor)
        return;
    uint32_t s = symbol(e, at);
    if (!s)
        return;
    cc::ast_qualified_type t = type(x.type, at);
    uint64_t count = element_count(x.type, object);
    uint32_t registered = 0;
    if (!count) {
        registered = destructor_registration(
            special_callee(destructor, at), entity_type(destructor, at),
            address_of(c_variable(c, s, t), pointer_to(t)), x.c11_thread_local);
    } else {
        /* [class.dtor]/13, [impl.clang]: __cxx_global_array_dtor (then
           .1, ...), destroying the elements in reverse order */
        uint32_t f = generated_function("__cxx_global_array_dtor");
        uint32_t loop = destruction(s, x.type, at);
        if (!loop)
            return;
        cc::ast_builder_symbol_body(c, f, block(&loop, 1));
        cc::ast_builder_symbol_flags_add(c, f, cc::AST_SYMBOL_FLAG_DEFINED);
        registered = destructor_registration(
            f, cc::ast_builder_type_function(c, void_type, nullptr, 0, false),
            cast(cc::ast_builder_integer(
                     c, cc::ast_builder_type_basic(cc::AST_TYPE_LONG), 0),
                 pointer_to(void_type), cc::AST_CAST_INTEGER_TO_POINTER),
            x.c11_thread_local);
    }
    if (registered)
        out.append(c_statement(c, registered));
}

uint32_t c_lowering::destructor_registration(uint32_t d,
                                             cc::ast_qualified_type f,
                                             uint32_t object,
                                             bool thread_local_var)
{
    if (!d || !object)
        return 0;
    cc::ast_builder_symbol_flags_add(c, d, cc::AST_SYMBOL_FLAG_ADDRESS_TAKEN);
    cc::ast_qualified_type pointer = pointer_to(void_type);
    cc::ast_qualified_type dt =
        cc::ast_builder_type_function(c, void_type, &pointer, 1, false);
    cc::ast_qualified_type byte = cc::ast_builder_type_basic(cc::AST_TYPE_CHAR);
    if (!dso_handle) {
        dso_handle = cc::ast_builder_symbol(
            c, cc::AST_SYMBOL_VARIABLE, "__dso_handle", 12, byte,
            cc::AST_STORAGE_EXTERN, cc::AST_SYMBOL_FLAG_GLOBAL, 0);
        cc::ast_builder_toplevel(c, dso_handle);
    }
    cc::ast_builder_symbol_flags_add(c, dso_handle, cc::AST_SYMBOL_FLAG_USED);
    uint32_t function = cast(make(cc::AST_NODE_VARIABLE, f, d, 0, 0, 0, 0),
                             pointer_to(f), cc::AST_CAST_FUNCTION_DECAY);
    uint32_t handle =
        address_of(c_variable(c, dso_handle, byte), pointer_to(byte));
    std::array<cc::ast_qualified_type, 3> parameters = {pointer_to(dt), pointer,
                                                        pointer};
    std::array<uint32_t, 3> arguments = {function, object, handle};
    if (thread_local_var)
        return runtime_call(cxa_thread_atexit, "__cxa_thread_atexit",
                            cc::ast_builder_type_basic(cc::AST_TYPE_INT),
                            parameters.data(), arguments.data(), 3);
    return runtime_call(cxa_atexit, "__cxa_atexit",
                        cc::ast_builder_type_basic(cc::AST_TYPE_INT),
                        parameters.data(), arguments.data(), 3);
}

/*
 * [stmt.dcl]/4: "Dynamic initialization of a block-scope variable with
 * static storage duration ... is performed the first time control passes
 * through its declaration ... If control enters the declaration
 * concurrently while the variable is being initialized, the concurrent
 * execution shall wait for completion of the initialization."
 * [abi:guards]: a 64-bit guard variable (itanium_guard_variable_name), its
 * first byte read with acquire semantics, then
 * __cxa_guard_acquire, the initialization, the destructor's registration
 * and __cxa_guard_release, as clang does at -O0.  A constant-initialized
 * object with a destructor is guarded for its registration alone.
 */
void c_lowering::guarded_initialization(const semantic_node &n,
                                        entity_index destructor,
                                        owned_array<uint32_t> &out)
{
    entity_index e = n.entity_a();
    entity_index function = enclosing_function(e);
    if (!function) {
        fail("a guarded local static outside a function", n.at);
        return;
    }
    bool weak_guard = analysis.entity_table[function].inline_ &&
                      analysis.entity_table[function].linkage_of_name !=
                          entity::Linkage::internal &&
                      !analysis.unit_local(function);
    bool constant = !n.b || constant_initializer(n.b);
    uint32_t s = symbol(e, n.at);
    if (!s)
        return;
    uint32_t data = 0;
    if (n.b && constant) {
        data = initializer(n.b);
        if (!data)
            return;
    }
    cc::ast_builder_symbol_flags_add(c, s, cc::AST_SYMBOL_FLAG_DEFINED);
    cc::ast_builder_symbol_keep(c, s);
    if (data)
        cc::ast_builder_symbol_body(c, s, data);
    owned_buffer guard_name;
    if (!itanium_guard_variable_name(analysis, tokens.pp, e,
                                     guard_name.get())) {
        fail("an entity whose symbol is not mangled", n.at);
        return;
    }
    owned_buffer written;
    if (target_id == pp::PP_DARWIN)
        common::buffer_string_append(written.get(), "_");
    common::buffer_append(written.get(), guard_name.data(), guard_name.size());
    cc::ast_qualified_type i64 =
        cc::ast_builder_type_basic(cc::AST_TYPE_UNSIGNED_LONG_LONG);
    cc::ast_qualified_type i64p = pointer_to(i64);
    cc::ast_qualified_type int_type =
        cc::ast_builder_type_basic(cc::AST_TYPE_INT);
    uint32_t guard = 0;
    uint32_t per_thread = 0;
    if (analysis.entity_table[e].c11_thread_local)
        per_thread = cc::AST_SYMBOL_FLAG_THREAD;
    for (size_t i = 0; i < guarded_entities.size(); i++)
        if (guarded_entities[i] == e)
            guard = guards[i];
    bool made = guard != 0;
    if (!made && weak_guard) {
        guard = cc::ast_builder_symbol(
            c, cc::AST_SYMBOL_VARIABLE, guard_name.data(), guard_name.size(),
            i64, cc::AST_STORAGE_NONE,
            cc::AST_SYMBOL_FLAG_GLOBAL | cc::AST_SYMBOL_FLAG_WEAK |
                cc::AST_SYMBOL_FLAG_COMDAT | cc::AST_SYMBOL_FLAG_DEFINED |
                cc::AST_SYMBOL_FLAG_USED | per_thread,
            0);
        cc::ast_builder_toplevel(c, guard);
    } else if (!made) {
        guard = cc::ast_builder_symbol(
            c, cc::AST_SYMBOL_VARIABLE, guard_name.data(), guard_name.size(),
            i64, cc::AST_STORAGE_STATIC, per_thread, 1);
        cc::ast_builder_symbol_flags_add(c, guard, cc::AST_SYMBOL_FLAG_DEFINED);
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
    auto guard_address = [&]() {
        return address_of(c_variable(c, guard, i64), i64p);
    };
    owned_array<uint32_t> inner;
    if (analysis.entity_table[e].c11_thread_local) {
        /* [stmt.dcl]/3, [impl.clang]: one thread's object, so no
           concurrent initialization: a thread-local guard byte, set once
           the object is made */
        if (!constant)
            static_initialization(e, n.b, inner, n.at);
        if (destructor)
            static_destruction(e, inner, n.at);
        if (failure.what)
            return;
        inner.append(
            c_statement(c, assign(i64, c_variable(c, guard, i64),
                                  cc::ast_builder_integer(c, i64, 1))));
        uint32_t unmade =
            make(cc::AST_NODE_BINARY, int_type, c_variable(c, guard, i64),
                 cc::ast_builder_integer(c, i64, 0), 0,
                 lex::LEX_TOKEN_EQUAL_EQUAL, 0);
        out.append(if_statement(unmade, block(inner), 0));
        return;
    }
    uint32_t aborting = 0;
    if (!constant && cc::ast_builder_exceptions_enabled(c)) {
        aborting = abort_guard(guard_address(), inner);
        if (!aborting)
            return;
    }
    if (!constant)
        static_initialization(e, n.b, inner, n.at);
    if (destructor)
        static_destruction(e, inner, n.at);
    if (failure.what)
        return;
    if (aborting) {
        inner.append(c_statement(c, guard_clear(aborting)));
    }
    uint32_t argument = guard_address();
    uint32_t release = runtime_call(guard_release, "__cxa_guard_release",
                                    void_type, &i64p, &argument, 1);
    inner.append(c_statement(c, release));
    argument = guard_address();
    uint32_t acquire = runtime_call(guard_acquire, "__cxa_guard_acquire",
                                    int_type, &i64p, &argument, 1);
    uint32_t acquired =
        if_statement(make(cc::AST_NODE_BINARY, int_type, acquire,
                          cc::ast_builder_integer(c, int_type, 0), 0,
                          lex::LEX_TOKEN_EXCLAMATION_EQUAL, 0),
                     block(inner), 0);
    /* the guard's first byte, read with acquire semantics
       (__atomic_load_n(p, __ATOMIC_ACQUIRE)) */
    cc::ast_qualified_type byte =
        cc::ast_builder_type_basic(cc::AST_TYPE_UNSIGNED_CHAR);
    uint32_t loaded =
        cc::ast_builder_atomic_load(c, byte,
                                    cast(guard_address(), pointer_to(byte),
                                         cc::AST_CAST_POINTER_TO_POINTER),
                                    cc::ast_builder_integer(c, int_type, 2));
    uint32_t test = make(cc::AST_NODE_BINARY, int_type,
                         cast(loaded, int_type, cc::AST_CAST_INTEGER),
                         cc::ast_builder_integer(c, int_type, 0), 0,
                         lex::LEX_TOKEN_EQUAL_EQUAL, 0);
    out.append(if_statement(test, acquired, 0));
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
bool c_lowering::global_initializer(entity_index e, bool only_destroy)
{
    const entity &x = analysis.entity_table[e];
    const semantic_node &init = node(x.definition);
    uint32_t f = generated_function("__cxx_global_var_init");
    in_function = true;
    labels.clear();
    live.clear();
    owned_array<uint32_t> statements;
    if (!only_destroy) {
        static_owner = e;
        static_root = x.definition;
        static_temporaries = 0;
        static_initialization(e, x.definition, statements, init.at);
        static_owner = 0;
        static_root = 0;
    }
    /* [basic.start.term]/3: registered with __cxa_atexit once
       constructed ([abi:dso-dtor]) */
    if (!failure.what)
        static_destruction(e, statements, init.at);
    in_function = false;
    if (failure.what || statements.empty())
        return false;
    if (x.inline_ && x.linkage_of_name != entity::Linkage::internal &&
        !analysis.unit_local(e)) {
        /* [basic.start.dynamic]/1, [abi:guards]: guard an inline variable's
           dynamic initialization with a weak guard variable */
        owned_buffer guard_name;
        if (!itanium_guard_variable_name(analysis, tokens.pp, e,
                                         guard_name.get()))
            return fail("an entity whose symbol is not mangled", init.at);
        cc::ast_qualified_type guard_type =
            cc::ast_builder_type_basic(cc::AST_TYPE_LONG_LONG);
        uint32_t guard = cc::ast_builder_symbol(
            c, cc::AST_SYMBOL_VARIABLE, guard_name.data(), guard_name.size(),
            guard_type, cc::AST_STORAGE_NONE,
            cc::AST_SYMBOL_FLAG_GLOBAL | cc::AST_SYMBOL_FLAG_WEAK |
                cc::AST_SYMBOL_FLAG_COMDAT | cc::AST_SYMBOL_FLAG_DEFINED |
                cc::AST_SYMBOL_FLAG_USED,
            0);
        cc::ast_builder_symbol_keep(c, guard);
        cc::ast_builder_toplevel(c, guard);
        owned_array<uint32_t> guarded;
        guarded.append(
            c_statement(c, assign(guard_type, c_variable(c, guard, guard_type),
                                  cc::ast_builder_integer(c, guard_type, 1))));
        for (uint32_t st : statements)
            guarded.append(st);
        uint32_t test = make(cc::AST_NODE_BINARY,
                             cc::ast_builder_type_basic(cc::AST_TYPE_INT),
                             c_variable(c, guard, guard_type),
                             cc::ast_builder_integer(c, guard_type, 0), 0,
                             lex::LEX_TOKEN_EQUAL_EQUAL, 0);
        uint32_t body = if_statement(test, block(guarded), 0);
        statements.clear();
        statements.append(body);
    }
    cc::ast_builder_symbol_body(c, f, block(statements));
    cc::ast_builder_symbol_flags_add(
        c, f, cc::AST_SYMBOL_FLAG_DEFINED | cc::AST_SYMBOL_FLAG_USED);
    cc::ast_qualified_type ft =
        cc::ast_builder_type_function(c, void_type, nullptr, 0, false);
    uint32_t callee = cast(make(cc::AST_NODE_VARIABLE, ft, f, 0, 0, 0, 0),
                           pointer_to(ft), cc::AST_CAST_FUNCTION_DECAY);
    /* [basic.start.static]/2: a constexpr variable is constant-initialized,
       so it holds its value before any dynamic initialization.  Where vcc
       has no constant data for it, its code runs first: a template's static
       members, then the other constexpr variables (copies of those), then
       the rest */
    uint32_t called =
        c_statement(c, make(cc::AST_NODE_CALL, void_type, callee, 0, 0, 0, 0));
    bool member_of_specialization =
        x.instantiation ||
        (x.enclosing && analysis.entity_table[x.enclosing].instantiation);
    if (x.details().gnu_priority) {
        /* [ext:gnu_attributes] init_priority(N): [impl.clang] the
           variable's function is called by the function of its priority
           (dynamic_initialization) */
        prioritized_initializer p;
        p.priority = x.details().gnu_priority;
        p.call = called;
        prioritized_initializers.append(p);
    } else if (!x.constexpr_ || only_destroy)
        initializers.append(called);
    else if (member_of_specialization)
        constant_member_initializers.append(called);
    else
        constant_initializers.append(called);
    return true;
}

bool c_lowering::needs_thread_wrapper(entity_index e) const
{
    const entity &x = analysis.entity_table[e];
    if (x.kind != entity::Kind::variable || !x.cxx_thread_local ||
        x.automatic || enclosing_function(e))
        return false;
    qualified_type object;
    bool destroyed = element_destructor(x.type, object) != 0;
    if (!x.defined)
        /* another translation unit's: [dcl.constinit]/1 says it needs no
           code, unless it is destroyed */
        return destroyed || !x.constinit_;
    return destroyed || (x.definition && !constant_initializer(x.definition));
}

/* the symbol prefix + the encoding of variable e's name ([abi:mangling]
   special names: TH, TW), of type f, with the variable's linkage */
uint32_t c_lowering::thread_symbol(entity_index e, const char *prefix,
                                   cc::ast_qualified_type f, token_index at)
{
    owned_buffer symbol_name;
    if (!itanium_symbol_name(analysis, tokens.pp, e, symbol_name.get(), 0)) {
        fail("an entity whose symbol is not mangled", at);
        return 0;
    }
    owned_buffer name;
    common::buffer_string_append(name.get(), prefix);
    if (symbol_name.size() > 2 && !memcmp(symbol_name.data(), "_Z", 2)) {
        common::buffer_append(name.get(), symbol_name.data() + 2,
                              symbol_name.size() - 2);
    } else {
        common::buffer_format_append(name.get(), "%zu", symbol_name.size());
        common::buffer_append(name.get(), symbol_name.data(),
                              symbol_name.size());
    }
    int storage = cc::AST_STORAGE_NONE;
    uint32_t flags = cc::AST_SYMBOL_FLAG_GLOBAL;
    symbol_linkage(e, storage, flags);
    const entity &x = analysis.entity_table[e];
    if (!x.defined) {
        storage = cc::AST_STORAGE_EXTERN;
        flags = cc::AST_SYMBOL_FLAG_GLOBAL;
        if (prefix[3] == 'H')
            flags |= cc::AST_SYMBOL_FLAG_WEAK;
        else
            flags |= cc::AST_SYMBOL_FLAG_WEAK | cc::AST_SYMBOL_FLAG_COMDAT;
        if (prefix[3] == 'W')
            storage = cc::AST_STORAGE_NONE;
    }
    uint32_t s = cc::ast_builder_symbol(c, cc::AST_SYMBOL_FUNCTION, name.data(),
                                        name.size(), f, storage, flags, 0);
    owned_buffer written;
    if (target_id == pp::PP_DARWIN)
        common::buffer_string_append(written.get(), "_");
    common::buffer_append(written.get(), name.data(), name.size());
    cc::ast_builder_symbol_assembler_name(c, s, written.data(), written.size());
    cc::ast_builder_toplevel(c, s);
    return s;
}

uint32_t c_lowering::call_void(uint32_t f)
{
    cc::ast_qualified_type ft =
        cc::ast_builder_type_function(c, void_type, nullptr, 0, false);
    cc::ast_builder_symbol_flags_add(c, f, cc::AST_SYMBOL_FLAG_USED);
    uint32_t callee = cast(make(cc::AST_NODE_VARIABLE, ft, f, 0, 0, 0, 0),
                           pointer_to(ft), cc::AST_CAST_FUNCTION_DECAY);
    return c_statement(c,
                       make(cc::AST_NODE_CALL, void_type, callee, 0, 0, 0, 0));
}

/* the index in thread_variables of e's, its _ZTW and _ZTH declared and the
   wrapper defined: run the initialization (an _ZTH another translation
   unit may not define), return the thread's object */
size_t c_lowering::thread_entry(entity_index e, token_index at)
{
    for (size_t i = 0; i < thread_variables.size(); i++)
        if (thread_variables[i].variable == e)
            return i;
    const entity &x = analysis.entity_table[e];
    uint32_t s = symbol(e, at);
    cc::ast_qualified_type t = type(x.type, at);
    cc::ast_qualified_type result = pointer_to(t);
    cc::ast_qualified_type ft =
        cc::ast_builder_type_function(c, void_type, nullptr, 0, false);
    thread_symbols made;
    made.variable = e;
    made.init = thread_symbol(e, "_ZTH", ft, at);
    made.wrapper = thread_symbol(
        e, "_ZTW", cc::ast_builder_type_function(c, result, nullptr, 0, false),
        at);
    if (!s || !made.init || !made.wrapper)
        return SIZE_MAX;
    cc::ast_builder_symbol_flags_add(c, s, cc::AST_SYMBOL_FLAG_USED);
    cc::ast_builder_symbol_visibility(c, made.wrapper, "hidden", 6);
    owned_array<uint32_t> statements;
    if (x.defined) {
        statements.append(call_void(made.init));
    } else {
        cc::ast_builder_symbol_flags_add(c, made.init,
                                         cc::AST_SYMBOL_FLAG_ADDRESS_TAKEN);
        uint32_t address =
            cast(make(cc::AST_NODE_VARIABLE, ft, made.init, 0, 0, 0, 0),
                 pointer_to(ft), cc::AST_CAST_FUNCTION_DECAY);
        uint32_t null =
            cast(cc::ast_builder_integer(
                     c, cc::ast_builder_type_basic(cc::AST_TYPE_INT), 0),
                 pointer_to(ft), cc::AST_CAST_NULL_POINTER);
        uint32_t there = make(
            cc::AST_NODE_BINARY, cc::ast_builder_type_basic(cc::AST_TYPE_INT),
            address, null, 0, lex::LEX_TOKEN_EXCLAMATION_EQUAL, 0);
        uint32_t call = call_void(made.init);
        statements.append(if_statement(there, call, 0));
    }
    statements.append(cc::ast_builder_node(
        c, cc::AST_NODE_RETURN, void_type,
        address_of(c_variable(c, s, t), result), 0, 0, 0, 0));
    cc::ast_builder_symbol_body(c, made.wrapper, block(statements));
    cc::ast_builder_symbol_flags_add(c, made.wrapper,
                                     cc::AST_SYMBOL_FLAG_DEFINED);
    thread_variables.append(made);
    return thread_variables.size() - 1;
}

/* the address of this thread's object e: _ZTW's call */
uint32_t c_lowering::thread_wrapper(entity_index e, token_index at)
{
    size_t i = thread_entry(e, at);
    if (i == SIZE_MAX)
        return 0;
    uint32_t f = thread_variables[i].wrapper;
    cc::ast_qualified_type result =
        pointer_to(type(analysis.entity_table[e].type, at));
    cc::ast_qualified_type ft =
        cc::ast_builder_type_function(c, result, nullptr, 0, false);
    cc::ast_builder_symbol_flags_add(c, f, cc::AST_SYMBOL_FLAG_USED);
    uint32_t callee = cast(make(cc::AST_NODE_VARIABLE, ft, f, 0, 0, 0, 0),
                           pointer_to(ft), cc::AST_CAST_FUNCTION_DECAY);
    return make(cc::AST_NODE_CALL, result, callee, 0, 0, 0, 0);
}

/* if (!guard) { guard = 1; calls } of a thread-local guard byte */
uint32_t c_lowering::guarded_by_thread(uint32_t guard,
                                       const owned_array<uint32_t> &calls)
{
    cc::ast_qualified_type byte = cc::ast_builder_type_basic(cc::AST_TYPE_CHAR);
    cc::ast_qualified_type int_type =
        cc::ast_builder_type_basic(cc::AST_TYPE_INT);
    owned_array<uint32_t> inner;
    inner.append(c_statement(c, assign(byte, c_variable(c, guard, byte),
                                       cc::ast_builder_integer(c, byte, 1))));
    for (uint32_t call : calls)
        inner.append(call);
    uint32_t unmade =
        make(cc::AST_NODE_BINARY, int_type,
             cast(c_variable(c, guard, byte), int_type, cc::AST_CAST_INTEGER),
             cc::ast_builder_integer(c, int_type, 0), 0,
             lex::LEX_TOKEN_EQUAL_EQUAL, 0);
    return if_statement(unmade, block(inner), 0);
}

/* the definition of thread_local variable e that code initializes or
   destroys: its function, and what _ZTH does */
bool c_lowering::thread_initializer(entity_index e)
{
    const entity &x = analysis.entity_table[e];
    token_index at = 0;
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
    owned_array<uint32_t> statements;
    if (x.definition && !constant_initializer(x.definition)) {
        static_owner = e;
        static_root = x.definition;
        static_temporaries = 0;
        static_initialization(e, x.definition, statements, at);
        static_owner = 0;
        static_root = 0;
        if (static_temporaries)
            fail("a temporary bound to a thread_local reference", at);
    }
    if (!failure.what)
        static_destruction(e, statements, at);
    in_function = false;
    if (failure.what)
        return false;
    cc::ast_builder_symbol_body(c, f, block(statements));
    cc::ast_builder_symbol_flags_add(
        c, f, cc::AST_SYMBOL_FLAG_DEFINED | cc::AST_SYMBOL_FLAG_USED);
    int storage = cc::AST_STORAGE_NONE;
    uint32_t flags = cc::AST_SYMBOL_FLAG_GLOBAL;
    symbol_linkage(e, storage, flags);
    uint32_t body = 0;
    if (flags & cc::AST_SYMBOL_FLAG_WEAK) {
        /* unordered or partially ordered ([basic.start.dynamic]/1): its
           own guard, shared by the copies */
        owned_buffer guard_name;
        if (!itanium_guard_variable_name(analysis, tokens.pp, e,
                                         guard_name.get()))
            return fail("an entity whose symbol is not mangled", at);
        cc::ast_qualified_type byte =
            cc::ast_builder_type_basic(cc::AST_TYPE_CHAR);
        uint32_t guard = cc::ast_builder_symbol(
            c, cc::AST_SYMBOL_VARIABLE, guard_name.data(), guard_name.size(),
            byte, cc::AST_STORAGE_NONE,
            cc::AST_SYMBOL_FLAG_GLOBAL | cc::AST_SYMBOL_FLAG_WEAK |
                cc::AST_SYMBOL_FLAG_COMDAT | cc::AST_SYMBOL_FLAG_DEFINED |
                cc::AST_SYMBOL_FLAG_USED | cc::AST_SYMBOL_FLAG_THREAD,
            0);
        cc::ast_builder_symbol_keep(c, guard);
        cc::ast_builder_toplevel(c, guard);
        owned_array<uint32_t> call;
        call.append(call_void(f));
        body = guarded_by_thread(guard, call);
    } else {
        tls_calls.append(call_void(f));
        if (!tls_init)
            tls_init = local_function("__tls_init", 10);
        body = call_void(tls_init);
    }
    cc::ast_builder_symbol_body(c, init, block(&body, 1));
    cc::ast_builder_symbol_flags_add(
        c, init, cc::AST_SYMBOL_FLAG_DEFINED | cc::AST_SYMBOL_FLAG_USED);
    cc::ast_builder_symbol_keep(c, init);
    return true;
}

void c_lowering::thread_initialization()
{
    if (!tls_init)
        return;
    uint32_t guard = cc::ast_builder_symbol(
        c, cc::AST_SYMBOL_VARIABLE, "__tls_guard", 11,
        cc::ast_builder_type_basic(cc::AST_TYPE_CHAR), cc::AST_STORAGE_STATIC,
        cc::AST_SYMBOL_FLAG_THREAD | cc::AST_SYMBOL_FLAG_DEFINED, 0);
    cc::ast_builder_toplevel(c, guard);
    uint32_t body = guarded_by_thread(guard, tls_calls);
    cc::ast_builder_symbol_body(c, tls_init, block(&body, 1));
    cc::ast_builder_symbol_flags_add(c, tls_init, cc::AST_SYMBOL_FLAG_DEFINED);
}

bool c_lowering::dynamic_initialization()
{
    /* [ext:gnu_attributes] init_priority: [impl.clang] one function per
       priority, _GLOBAL__I_ and the priority in six digits, an entry of
       .init_array.<priority>, before the file's own; those of a smaller
       priority first, a priority's variables in the order of their
       definitions */
    owned_array<uint32_t> priorities;
    for (const prioritized_initializer &p : prioritized_initializers) {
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
        owned_buffer prioritized_name;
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
        owned_array<uint32_t> calls;
        for (const prioritized_initializer &p : prioritized_initializers)
            if (p.priority == priority)
                calls.append(p.call);
        cc::ast_builder_symbol_body(c, function, block(calls));
        cc::ast_builder_symbol_flags_add(c, function,
                                         cc::AST_SYMBOL_FLAG_DEFINED);
        cc::ast_builder_symbol_constructor(c, function);
        cc::ast_builder_symbol_priority(c, function, priority);
    }
    if (initializers.empty() && constant_initializers.empty() &&
        constant_member_initializers.empty())
        return true;
    owned_buffer name;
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
    owned_array<uint32_t> ordered;
    for (uint32_t one : constant_member_initializers)
        ordered.append(one);
    for (uint32_t one : constant_initializers)
        ordered.append(one);
    for (uint32_t one : initializers)
        ordered.append(one);
    cc::ast_builder_symbol_body(c, start, block(ordered));
    cc::ast_builder_symbol_flags_add(c, start, cc::AST_SYMBOL_FLAG_DEFINED);
    cc::ast_builder_symbol_constructor(c, start);
    return true;
}

} // namespace cplusplus::lowering
