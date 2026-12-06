/* definitions.cpp: definitions: functions, variables, the translation unit (lower-internal.h) */
#include "lower-internal.h"

namespace cplusplus::lowering
{

bool c_lowering::definition_body(entity_index e, uint32_t s, int variant)
{
    const entity &x = analysis.entity_table[e];
    const semantic_node &body = node(x.definition);
    if (x.details().target_features) {
        const char *features =
            analysis.target_strings.data() + x.details().target_features - 1;
        cc::ast_builder_symbol_target(c, s, features, strlen(features));
    }
    labels.clear();
    label_paths.clear();
    label_paths_made = false;
    function_root = body.a;
    in_function = true;
    defining_symbol = s;
    body_may_throw = false;
    throwing_callees.clear();
    /* every parameter has a symbol, an unnamed one too */
    owned_array<uint32_t> parameters;
    const struct type &f = record(x.type);
    checked_span<const qualified_type> types =
        analysis.type_table.parameters(x.type.unqualified());
    checked_span<const uint32_t> items = analysis.semantics.items(body.first);
    /* a member function's this comes first */
    uint32_t implicit = 0;
    if (body.count > f.parameter_count)
        implicit = body.count - f.parameter_count;
    for (uint32_t i = 0; i < body.count; i++) {
        uint32_t p = 0;
        if (items[i])
            p = symbol(entity_index_in(items[i]), body.at);
        else if (i >= implicit)
            p = c_local(c, parameter_type(types[i - implicit], body.at));
        if (!p)
            return fail("a parameter", body.at);
        cc::ast_builder_symbol_flags_add(c, p, cc::AST_SYMBOL_FLAG_PARAMETER);
        /* -g: a member function's object parameter */
        if (i < implicit)
            cc::ast_builder_symbol_debug_name(c, p, "this", 4);
        parameters.append(p);
    }
    structor_variant = variant;
    structor_class = 0;
    structor_this = 0;
    vtt_parameter = 0;
    if (variant) {
        structor_class = x.enclosing;
        structor_this = entity_index_in(items[0]);
    }
    if (variant == 2) {
        /* the VTT parameter after this */
        vtt_parameter =
            c_local(c, pointer_to(cc::ast_builder_type_pointer(c, void_type)));
        cc::ast_builder_symbol_flags_add(c, vtt_parameter,
                                         cc::AST_SYMBOL_FLAG_PARAMETER);
        owned_array<uint32_t> with_vtt;
        for (uint32_t i = 0; i < parameters.size(); i++) {
            with_vtt.append(parameters[i]);
            if (!i)
                with_vtt.append(vtt_parameter);
        }
        parameters.clear();
        for (uint32_t p : with_vtt)
            parameters.append(p);
    }
    live.clear();
    named_return = 0;
    returned_in_place = qualified_type();
    result_local = 0;
    /* declarations the whole body is inside */
    owned_array<uint32_t> opening;
    if (built_in_place(f.operand)) {
        returned_in_place = f.operand;
        if (result_in_memory(f.operand)) {
            /* (the inliners do not follow the result object) */
            cc::ast_builder_symbol_flags_add(c, s,
                                             cc::AST_SYMBOL_FLAG_NOINLINE);
        } else {
            result_local = c_local(c, type(f.operand, body.at));
            opening.append(c_declare(c, result_local));
        }
        bool mixed = false;
        entity_index found = 0;
        find_named_return(body.a, found, mixed);
        if (!mixed)
            named_return = found;
    }
    /* [impl.clang] the parameters destroyed here, not by the caller: after
       the body, last declared first.  An inheriting constructor hands its
       own on to the constructor it inherits, which destroys them */
    if (!x.details().inherited_constructor)
        for (uint32_t i = implicit; i < body.count; i++) {
            qualified_type t = types[i - implicit];
            if (!analysis.destroyed_by_callee(t))
                continue;
            qualified_type element;
            entity_index destructor = analysis.element_destructor(t, element);
            /* (the VTT parameter is after this) */
            uint32_t at = i;
            if (variant == 2 && i)
                at++;
            scope_record r;
            r.kind = scope_record::Kind::object;
            r.symbol = parameters[at];
            r.object_type = t;
            if (items[i])
                r.owner = entity_index_in(items[i]);
            cc::ast_builder_symbol_flags_add(c, r.symbol,
                                             cc::AST_SYMBOL_FLAG_ADDRESS_TAKEN);
            if (destructor)
                r.guard =
                    guard_object(r.symbol, t, destructor, body.at, opening);
            live.append(r);
        }
    size_t parameter_objects = live.size();
    if (body.c) {
        scope_record r;
        r.kind = scope_record::Kind::subobjects;
        r.symbol = body.c;
        live.append(r);
    }
    owned_array<uint32_t> initializations, ending;
    destruction_guards.clear();
    if (body.c) {
        /* (in the scope the destructions are in) */
        guard_subobjects(body.c, ending);
        if (failure.what)
            return false;
    }
    if (body.b) {
        member_initializations(body.b, initializations);
        if (failure.what)
            return false;
    }
    uint32_t block_node = scoped_block(node(body.a), 0);
    if (!initializations.empty()) {
        /* the member initializations, then the body; the guards are
           cleared where the constructor is left normally */
        initializations.append(block_node);
        for (size_t i = live.size(); i-- > 0;)
            if (live[i].kind == scope_record::Kind::constructed)
                initializations.append(
                    c_statement(c, guard_clear(live[i].guard)));
        block_node = block(initializations);
    }
    if (body.c) {
        /* [class.dtor]/13: after the body, the members and bases */
        ending.append(block_node);
        ending.append(subobject_destructions(body.c));
        block_node = block(ending);
    }
    destruction_guards.clear();
    if (body.d && !failure.what) {
        /* [except.pre]/1: a function-try-block's handlers around the member initializations, the body and
           a destructor's destruction of the subobjects; [except.handle]/11: in the parameters' scope.
           [except.ctor]/3: the subobjects constructed are destroyed while unwinding, before the handler
           is entered (their guards are inside the try) */
        live.resize(parameter_objects);
        block_node = guarded_by_handlers(
            block_node, node(body.d),
            x.special == entity::SpecialMember::constructor ||
                x.special == entity::SpecialMember::destructor);
        if (!block_node)
            return false;
        block_node = block(&block_node, 1);
    }
    if (parameter_objects || !opening.empty()) {
        live.resize(parameter_objects);
        owned_array<uint32_t> whole;
        for (uint32_t o : opening)
            whole.append(o);
        whole.append(block_node);
        destroy(0, whole, body.at);
        live.clear();
        block_node = block(whole);
    }
    ThrowRecord made;
    made.function = e;
    made.direct = body_may_throw;
    made.symbol = defining_symbol;
    made.first = static_cast<uint32_t>(throw_record_callees.size());
    made.count = static_cast<uint32_t>(throwing_callees.size());
    for (entity_index callee : throwing_callees)
        throw_record_callees.append(callee);
    if (!failure.what && (body_may_throw || !throwing_callees.empty()) &&
        cc::ast_builder_exceptions_enabled(c) &&
        (x.exceptions.allows == exception_specification::Allowance::types ||
         x.exceptions.unexpected_on_violation)) {
        block_node = unexpected_filter(block_node, x.exceptions, body.at);
        if (!block_node)
            return false;
    }
    if (!failure.what && (body_may_throw || !throwing_callees.empty()) &&
        cc::ast_builder_exceptions_enabled(c) && record(x.type).non_throwing &&
        !x.exceptions.unexpected_on_violation) {
        made.guarded = block_node;
        block_node = terminating_body(block_node, body.at);
        made.wrapper = block_node;
    }
    throw_records.append(made);
    result_local = 0;
    in_function = false;
    defining_symbol = 0;
    structor_variant = 0;
    structor_class = 0;
    structor_this = 0;
    vtt_parameter = 0;
    if (failure.what)
        return false;
    /* -g: the function's own line is its body's '{' */
    cc::ast_builder_node_location(c, block_node,
                                  tokens.location(node(body.a).at));
    struct cc::node &b = cc::ast_builder_ast(c)->nodes[block_node];
    auto count = static_cast<uint32_t>(parameters.size());
    b.a = cc::ast_builder_list(c, parameters.data(), count);
    b.aux = static_cast<uint16_t>(count);
    cc::ast_builder_symbol_body(c, s, block_node);
    cc::ast_builder_symbol_flags_add(c, s, cc::AST_SYMBOL_FLAG_DEFINED);
    psabi_definition(e, s, body, parameters);
    return true;
}

bool c_lowering::function_definition_or_drop(entity_index e)
{
    const entity &x = analysis.entity_table[e];
    /* [dcl.constexpr]/2, [expr.const]/13: an immediate function has no code,
       its calls are its values: a member template's specialization is not
       lowered though used, nor are the immediate calls in its body, which
       are none of them immediate invocations.  (A virtual one's table entry
       would name it.) */
    if (x.kind == entity::Kind::function && x.immediate && !x.virtual_)
        return true;
    bool instantiated_member =
        x.enclosing &&
        analysis.entity_table[x.enclosing].kind == entity::Kind::class_type &&
        analysis.entity_table[x.enclosing].instantiation;
    /* ([abi:vague-inline]: an inline function is emitted where used, so
       one that nothing uses has no code, as clang makes none; an
       implicitly declared special member is inline, [class.default.ctor]/1,
       [class.copy.ctor]/10, [class.dtor]/8) */
    /* ([temp.explicit]/10: an explicit instantiation definition is
       emitted whether used or not: never dropped) */
    /* [ext:gnu_attributes] used, constructor and destructor: emitted
       though nothing refers to it */
    bool droppable = x.kind == entity::Kind::function && x.definition &&
                     !(x.gnu_flags & (GnuFlag::used | GnuFlag::constructor |
                                      GnuFlag::destructor)) &&
                     analysis.explicitly_instantiated(e) !=
                         entity_details::InstantiationKind::definition &&
                     (x.inline_ || x.implicit || instantiated_member ||
                      (x.linkage_of_name == entity::Linkage::internal &&
                       analysis.token_in_system_header(node(x.definition).at)));
    if (!droppable)
        return function_definition(e);
    /* (a use lowered before this definition: its symbol is called) */
    bool used = used_symbols[e];
    /* [basic.def.odr]/11: an inline function nothing odr-uses (the
       analysis found no need of it, emitted_functions_needed) has no code,
       as clang emits none; lowered after all only if a definition lowered
       since calls it */
    /* (a call of a trivial assignment operator copies the bytes where it
       is: only its address needs the function) */
    /* a prefix's droppable function waits for a use too: "needed" is the
       prefix's need, not this translation unit's */
    bool of_prefix = analysis.prefix_lazy &&
                     e.index() < analysis.prefix_entities &&
                     /* (defined in the prefix, not only declared there) */
                     node(x.definition).at.index() < analysis.prefix_tokens;
    if (!used && !lowering_waiting && (x.inline_ || of_prefix) &&
        (of_prefix || !x.member_definition_needed || x.trivial_assignment ||
         trivial_default_constructor_entity(e))) {
        while (is_waiting.size() <= e.index())
            is_waiting.append(0);
        if (is_waiting[e])
            return true;
        is_waiting[e] = 1;
        waiting_functions.append(e);
        return true;
    }
    if (function_definition(e))
        return true;
    if (!failure.what || used)
        return false;
    dropped_function d;
    d.entity = e;
    d.failure = failure;
    dropped_functions.append(d);
    failure = lowering_failure();
    in_function = false;
    defining_symbol = 0;
    return true;
}

bool c_lowering::function_definition(entity_index e)
{
    const entity &x = analysis.entity_table[e];
    const semantic_node &body = node(x.definition);
    if (with_virtual_bases(e)) {
        /* [abi:mangling-special-ctor-dtor]: the base object variant (the
           VTT after this, no virtual base), then the complete object one,
           each from the body; the second lowering makes its own symbols
           of the automatic variables */
        uint32_t base = symbol(e, body.at, 2);
        if (!base)
            return false;
        owned_array<entity_index> before;
        for (entity_index i; i.index() < symbols.size(); i++)
            if (!symbols[i])
                before.append(i);
        if (!definition_body(e, base, 2))
            return false;
        for (entity_index i : before)
            if (analysis.entity_table[i].kind == entity::Kind::variable &&
                analysis.entity_table[i].automatic)
                symbols[i] = 0;
        /* ([temp.explicit]/10: an explicit instantiation definition's
           is emitted whether used or not) */
        if (x.inline_ && !complete_symbols[e] &&
            analysis.explicitly_instantiated(e) !=
                entity_details::InstantiationKind::definition) {
            /* [abi:vague-inline]: made where called (complete_variants) */
            inline_structors.append(e);
        } else if (!complete_variant(e)) {
            return false;
        }
        if (x.virtual_ && !thunk_definitions(e, body.at))
            return false;
        return !(x.virtual_ && x.special == entity::SpecialMember::destructor &&
                 !deleting_destructor(e, body.at, true));
    }
    uint32_t s = symbol(e, body.at);
    if (!s || !definition_body(e, s, 0))
        return false;
    const struct type &f = record(x.type);
    checked_span<const qualified_type> types =
        analysis.type_table.parameters(x.type.unqualified());
    if (x.virtual_ && !thunk_definitions(e, body.at))
        return false;
    if (x.virtual_ && x.special == entity::SpecialMember::destructor &&
        !deleting_destructor(e, body.at, true))
        return false;
    /* (an explicit instantiation's is called from other units, as one not
       inline) */
    if (x.special == entity::SpecialMember::none ||
        (x.inline_ && analysis.explicitly_instantiated(e) !=
                          entity_details::InstantiationKind::definition))
        return true;
    /* [abi:mangling-special-ctor-dtor]: the complete object variant, which
       for a class without virtual bases does what the base object one does
       (clang makes it an alias): a call of it */
    uint32_t complete = symbol(e, body.at, 1);
    if (!complete)
        return false;
    /* (internal linkage: the base object variant is the complete one too,
       symbol) */
    if (complete == s)
        return true;
    /* [impl.clang] (-mconstructor-aliases, every ELF target): the complete
       object variant is an alias of the base object one; when weak
       (an explicit instantiation definition), both are in one COMDAT
       group named by the C5/D5 variant */
    if (target_id != pp::PP_DARWIN && target_id != pp::PP_WIN64 &&
        !PP_IS_WASM(target_id)) {
        owned_buffer base_name, group_name, why;
        if (itanium_symbol_name(analysis, tokens.pp, e, base_name.get(), 2,
                                why.get()) &&
            itanium_symbol_name(analysis, tokens.pp, e, group_name.get(), 5,
                                why.get())) {
            cc::ast_builder_symbol_alias(c, complete, base_name.data(),
                                         base_name.size());
            if (analysis.explicitly_instantiated(e) ==
                entity_details::InstantiationKind::definition)
                cc::ast_builder_symbol_comdat(c, s, group_name.data(),
                                              group_name.size());
            cc::ast_builder_symbol_flags_add(c, s, cc::AST_SYMBOL_FLAG_USED);
            return true;
        }
    }
    owned_array<uint32_t> forwarded, arguments;
    owned_array<cc::ast_qualified_type> parameter_types;
    parameter_types.append(
        pointer_to(type(analysis.entity_table[x.enclosing].type, body.at)));
    for (uint32_t i = 0; i < f.parameter_count; i++)
        parameter_types.append(parameter_type(types[i], body.at));
    for (uint32_t i = 0; i < body.count; i++) {
        cc::ast_qualified_type t = parameter_types[i];
        uint32_t p = c_local(c, t);
        cc::ast_builder_symbol_flags_add(c, p, cc::AST_SYMBOL_FLAG_PARAMETER);
        forwarded.append(p);
        arguments.append(c_variable(c, p, t));
    }
    cc::ast_qualified_type function = entity_type(e, body.at);
    uint32_t callee = cast(make(cc::AST_NODE_VARIABLE, function, s, 0, 0, 0, 0),
                           pointer_to(function), cc::AST_CAST_FUNCTION_DECAY);
    cc::ast_builder_symbol_flags_add(c, s, cc::AST_SYMBOL_FLAG_USED);
    uint32_t call = make(cc::AST_NODE_CALL, void_type, callee,
                         cc::ast_builder_list(c, arguments.data(), body.count),
                         body.count, 0, 0);
    uint32_t statement_node = c_statement(c, call);
    uint32_t thunk = block(&statement_node, 1);
    struct cc::node &t = cc::ast_builder_ast(c)->nodes[thunk];
    t.a = cc::ast_builder_list(c, forwarded.data(), body.count);
    t.aux = static_cast<uint16_t>(body.count);
    cc::ast_builder_symbol_body(c, complete, thunk);
    cc::ast_builder_symbol_flags_add(c, complete, cc::AST_SYMBOL_FLAG_DEFINED);
    return true;
}

/* a value of a 128-bit integer type t: ((unsigned __int128)high << 64) |
   low, converted to t, which C folds */
uint32_t c_lowering::wide_integer(qualified_type t, unsigned __int128 v)
{
    cc::ast_qualified_type u = cc::ast_builder_type_basic(cc::AST_TYPE_UINT128);
    cc::ast_qualified_type ull =
        cc::ast_builder_type_basic(cc::AST_TYPE_UNSIGNED_LONG_LONG);
    uint32_t high =
        cast(cc::ast_builder_integer(c, ull, static_cast<int64_t>(v >> 64)), u,
             cc::AST_CAST_INTEGER);
    uint32_t low =
        cast(cc::ast_builder_integer(c, ull, static_cast<int64_t>(v)), u,
             cc::AST_CAST_INTEGER);
    uint32_t shifted =
        make(cc::AST_NODE_BINARY, u, high,
             cc::ast_builder_integer(
                 c, cc::ast_builder_type_basic(cc::AST_TYPE_INT), 64),
             0, lex::LEX_TOKEN_LESS_LESS, 0);
    uint32_t value =
        make(cc::AST_NODE_BINARY, u, shifted, low, 0, lex::LEX_TOKEN_PIPE, 0);
    return cast(value, type(t, 0), cc::AST_CAST_INTEGER);
}

bool c_lowering::variable_definition(entity_index e)
{
    const entity &x = analysis.entity_table[e];
    uint32_t s = symbol(e, 0);
    if (!s)
        return false;
    if (!static_zero_initialization(x, s, 0))
        return false;
    qualified_type object;
    entity_index destructor = element_destructor(x.type, object);
    /* a thread's object is made and destroyed by no code yet, whether or
       not it has an initializer */
    if (x.c11_thread_local && !x.cxx_thread_local && destructor) {
        token_index at;
        if (x.definition)
            at = node(x.definition).at;
        return fail("a _Thread_local variable initialized or destroyed "
                    "at run time",
                    at);
    }
    if (x.wide_value) {
        /* [basic.start.static]/2: constant-initialized with a 128-bit
           value the evaluator found (semantic_analysis::wide_variables) */
        cc::ast_builder_symbol_body(
            c, s, wide_integer(x.type, analysis.wide_variable_value(e)));
        cc::ast_builder_symbol_flags_add(c, s, cc::AST_SYMBOL_FLAG_DEFINED);
        return true;
    }
    if (x.definition && !x.c11_thread_local &&
        constant_extended_temporary(x.definition)) {
        uint32_t address = extended_temporary_data(e, x.definition);
        if (!address)
            return false;
        cc::ast_builder_symbol_body(c, s, address);
        cc::ast_builder_symbol_flags_add(c, s, cc::AST_SYMBOL_FLAG_DEFINED);
        return true;
    }
    if (x.definition) {
        /* [basic.start.static]/2: constant initialization; anything else is
           dynamic initialization, which needs code before main */
        if (!constant_initializer(x.definition) &&
            !needs_run_time(x.definition))
            return fail("a constant whose value analysis does not know",
                        node(x.definition).at);
        bool constant = constant_initializer(x.definition);
        /* clang: "initializer for thread-local variable must be a constant
           expression", "type of thread-local variable has non-trivial
           destruction" */
        if (x.c11_thread_local && !x.cxx_thread_local && !constant)
            return fail("a _Thread_local variable initialized or destroyed "
                        "at run time",
                        node(x.definition).at);
        /* [dcl.constinit]/2: never code before main for its value */
        if (!constant && x.constinit_)
            return fail("a constinit variable whose initialization is not "
                        "emitted as data",
                        node(x.definition).at);
        if (!constant) {
            /* [basic.start.static]/2: zero-initialized, then initialized
               by dynamic_initialization */
            cc::ast_builder_symbol_flags_add(c, s, cc::AST_SYMBOL_FLAG_DEFINED);
            if (needs_thread_wrapper(e))
                return thread_initializer(e);
            return global_initializer(e, false);
        }
        uint32_t init = expression(x.definition);
        if (!init)
            return false;
        cc::ast_builder_symbol_body(c, s, init);
        if (destructor && !needs_thread_wrapper(e)) {
            /* [basic.start.term]/1: constant-initialized, its destructor
               registered at start-up */
            if (!global_initializer(e, true))
                return false;
        }
    } else {
        if (destructor && !needs_thread_wrapper(e)) {
            /* [basic.start.term]/1: zero-initialized (no non-trivial
               default constructor), its destructor registered */
            if (!global_initializer(e, true))
                return false;
        }
    }
    cc::ast_builder_symbol_flags_add(c, s, cc::AST_SYMBOL_FLAG_DEFINED);
    if (needs_thread_wrapper(e))
        return thread_initializer(e);
    return true;
}

/* [temp.explicit]/10: an explicit instantiation definition defines the
   members it names, whether used or not: one whose body the analysis could
   not follow (left undefined, instantiated_member_body) is this unit's
   refusal, never a definition silently missing from it */
bool c_lowering::explicit_instantiations_complete()
{
    for (entity_index f{1}; f.index() < analysis.entity_table.size(); f++) {
        const entity &x = analysis.entity_table[f];
        if (x.kind != entity::Kind::function || !x.details().unsupported_body ||
            x.deleted ||
            analysis.explicitly_instantiated(f) !=
                entity_details::InstantiationKind::definition)
            continue;
        /* (the refusal a use of it would report) */
        if (!symbol(f, token_index{}))
            return false;
    }
    return true;
}

/* whether function type t returns or takes by value, reference or pointer
   a specialization the analysis never defined or declared as a class */
bool c_lowering::names_unanalysed_class(qualified_type t) const
{
    const struct type &f = analysis.type_table[t.unqualified()];
    if (f.kind != type::Kind::function)
        return false;
    for (uint32_t i = 0; i <= f.parameter_count; i++) {
        qualified_type p = f.operand;
        if (i < f.parameter_count)
            p = analysis.type_table.parameters(t.unqualified())[i];
        while (analysis.type_table[p.unqualified()].kind ==
                   type::Kind::pointer ||
               analysis.type_table[p.unqualified()].kind ==
                   type::Kind::lvalue_reference ||
               analysis.type_table[p.unqualified()].kind ==
                   type::Kind::rvalue_reference)
            p = analysis.type_table[p.unqualified()].operand;
        const struct type &r = analysis.type_table[p.unqualified()];
        if (r.kind == type::Kind::class_type &&
            analysis.entity_table[r.entity].kind != entity::Kind::class_type)
            return true;
    }
    return false;
}

bool c_lowering::translation_unit()
{
    if (!cplusplus::analysis_complete(analysis, failure))
        return false;
    if (!explicit_instantiations_complete())
        return false;
    for (token_index t : analysis.file_asms) {
        owned_buffer text;
        gnu_asm_string_value(tokens, t, text);
        cc::ast_builder_asm_text asm_text;
        asm_text.text = text.data();
        asm_text.length = text.size();
        cc::ast_builder_file_asm(c, asm_text);
    }
    /* the namespace-scope functions and variables, in the order they are
       first declared */
    for (const declared_name &d : analysis.declared_names) {
        if (!d.entity)
            continue;
        const entity &x = analysis.entity_table[d.entity];
        if (x.kind != entity::Kind::function &&
            x.kind != entity::Kind::variable)
            continue;
        if (x.automatic || enclosing_function(d.entity))
            continue;
        /* with a prefix: a prefix's declaration with no
           definition gets its symbol where it is used, not in every
           translation unit */
        if (d.entity.index() < analysis.prefix_entities && analysis.prefix_lazy)
            continue;
        if (x.enclosing &&
            analysis.entity_table[x.enclosing].kind == entity::Kind::none)
            continue;
        /* a function with a placeholder return type never defined: its
           name is in no expression ([dcl.spec.auto]/11), so it needs no
           symbol (clang emits none).  Likewise one whose body is not
           analysed and left the placeholder undeduced: a use of it
           reports why (symbol) */
        if (x.kind == entity::Kind::function &&
            (!x.defined || x.details().unsupported_body)) {
            bool undeduced = !x.defined && x.placeholder_return;
            qualified_type rt =
                analysis.type_table[x.type.unqualified()].operand;
            while (!undeduced && rt.unqualified()) {
                const struct type &r = analysis.type_table[rt.unqualified()];
                if (r.kind == type::Kind::placeholder)
                    undeduced = true;
                else if (r.kind == type::Kind::pointer ||
                         r.kind == type::Kind::lvalue_reference ||
                         r.kind == type::Kind::rvalue_reference)
                    rt = r.operand;
                else
                    break;
            }
            if (undeduced)
                continue;
        }
        /* a deleted function: no symbol ([dcl.fct.def.delete]) */
        if (x.kind == entity::Kind::function && x.deleted)
            continue;
        /* a function declared, not defined, whose symbol is not mangled
           yet (a specialization of a template whose signature names a
           dependent decltype): a use of it fails where it is.
           [impl.clang] a specialization for a closure unique to the
           translation unit: its symbol made at its first use, which
           numbers the closure (itanium_mangler) */
        if (!x.defined || x.instantiation) {
            owned_buffer probe;
            analysis.number_closures = false;
            bool mangled = itanium_symbol_name(analysis, tokens.pp, d.entity,
                                               probe.get(), 0);
            analysis.number_closures = true;
            if (!mangled)
                continue;
        }
        /* [temp.inst]/2: a specialization is instantiated only where it
           must be complete: a function template's specialization that only
           names one in its signature (its use is where it is reported) is
           declared at that use */
        if (x.kind == entity::Kind::function && x.instantiation &&
            names_unanalysed_class(x.type))
            continue;
        declaring_symbols = true;
        bool made = symbol(d.entity, 0);
        declaring_symbols = false;
        if (!made)
            return false;
    }
    /* [basic.start.dynamic]/3.1: a variable is initialized in the order
       of its definition, not of a declaration before it (llvm-pdbutil.h's
       extern cl::opt, defined after the cl::SubCommand it registers in):
       the declared name that is its definition, the last one not after
       the definition's initializer */
    owned_array<uint32_t, entity_index> defining_name;
    for (uint32_t i = 0; i < analysis.declared_names.size(); i++) {
        const declared_name &d = analysis.declared_names[i];
        if (!d.entity || d.kind != entity::Kind::variable)
            continue;
        const entity &x = analysis.entity_table[d.entity];
        /* (an instantiated or inline one's initialization is unordered
           or partially ordered, [basic.start.dynamic]/1: kept where it
           was) */
        if (!x.definition || x.instantiation || x.inline_ ||
            node(x.definition).at < d.id)
            continue;
        while (defining_name.size() <= d.entity.index())
            defining_name.append(UINT32_MAX);
        defining_name[d.entity] = i;
    }
    /* by entity: those of declared_names seen */
    owned_array<uint8_t, entity_index> done;
    for (uint32_t i = 0; i < analysis.declared_names.size(); i++) {
        const declared_name &d = analysis.declared_names[i];
        if (!d.entity)
            continue;
        if (d.entity.index() < defining_name.size() &&
            defining_name[d.entity] != UINT32_MAX &&
            defining_name[d.entity] != i)
            continue;
        const entity &x = analysis.entity_table[d.entity];
        /* a deleted function has no code ([dcl.fct.def.delete]) */
        if (!x.defined || x.automatic || enclosing_function(d.entity) ||
            x.deleted)
            continue;
        if (x.enclosing &&
            analysis.entity_table[x.enclosing].kind == entity::Kind::none)
            continue;
        /* [temp.explicit]/11: an explicit instantiation declaration's
           specialization is defined in another translation unit (clang
           emits none, not even an inline one) */
        if (analysis.explicitly_instantiated(d.entity) ==
            entity_details::InstantiationKind::declaration)
            continue;
        while (done.size() <= d.entity.index())
            done.append(0);
        if (done[d.entity])
            continue;
        done[d.entity] = 1;
        if (x.kind == entity::Kind::function) {
            if (!function_definition_or_drop(d.entity))
                return false;
        } else if (x.kind == entity::Kind::variable) {
            if (!variable_definition(d.entity))
                return false;
        }
    }
    if (!(initializers.empty() && constant_initializers.empty() &&
          constant_member_initializers.empty() &&
          prioritized_initializers.empty()) &&
        !dynamic_initialization())
        return false;
    /* (after every definition, whose initializers it calls) */
    thread_initialization();
    /* [abi:vague-vtable]: the virtual table of each class whose key
       function this translation unit defines */
    for (entity_index k{1}; k.index() < analysis.entity_table.size(); k++) {
        const dynamic_class *d = analysis.dynamic_of(k);
        if (d && d->key_function &&
            analysis.entity_table[d->key_function].defined && !vtable(k, 0))
            return false;
        /* [temp.explicit]/10, [impl.clang]: an explicit instantiation
           definition of a polymorphic class emits its virtual table, though
           none of the members it defines (all excluded from explicit
           instantiation, libc++'s _LIBCPP_HIDE_FROM_ABI ones) uses it */
        if (d && analysis.entity_table[k].details().explicitly_instantiated ==
                     entity_details::InstantiationKind::definition) {
            uint32_t table = vtable(k, 0);
            if (!table)
                return false;
            cc::ast_builder_symbol_keep(c, table);
        }
        if (d && d->key_function &&
            analysis.entity_table[d->key_function].defined) {
            /* [impl.clang]: the key function of the run-time library's
               class of the fundamental types' type_info objects */
            owned_buffer qualified;
            qualified_entity_name(k, qualified.get());
            if (qualified.size() == 35 &&
                !memcmp(qualified.data(), "__cxxabiv1::__fundamental_type_info",
                        35) &&
                !fundamental_typeinfos())
                return false;
        }
    }
    /* the member functions defined, in the order of their definitions,
       and the functions friend declarations define ([class.friend]/6) */
    for (const semantic_analysis::definition_record &d : analysis.definitions) {
        const entity &x = analysis.entity_table[d.entity];
        bool friend_ = analysis.defined_by_friend(d.entity);
        if (!x.defined && !friend_)
            continue;
        if (x.kind != entity::Kind::function ||
            (!friend_ &&
             (!x.enclosing || analysis.entity_table[x.enclosing].kind !=
                                  entity::Kind::class_type)))
            continue;
        if (analysis.explicitly_instantiated(d.entity) ==
            entity_details::InstantiationKind::declaration)
            continue;
        if (!function_definition_or_drop(d.entity))
            return false;
    }
    /* a complete object variant uses virtual tables, and so functions that
       wait for a use, which may use further variants */
    for (bool again = true; again;) {
        if (!lower_waiting_functions() || !complete_variants())
            return false;
        again = false;
        for (entity_index e : waiting_functions)
            if (e && used_symbols[e])
                again = true;
    }
    if (!failure.what)
        non_throwing_inference();
    return !failure.what;
}

void c_lowering::note_call_may_throw(entity_index callee,
                                     qualified_type function_type)
{
    if (record(function_type).non_throwing)
        return;
    if (callee && analysis.entity_table[callee].kind == entity::Kind::function)
        throwing_callees.append(callee);
    else
        body_may_throw = true;
}

void c_lowering::non_throwing_inference()
{
    /* by entity: 1 for a function defined here whose body throws only
       through its callees (assumed not to throw until one is found to:
       mutually recursive functions without a throw cannot throw either) */
    owned_array<uint8_t, entity_index> may_throw;
    owned_array<uint8_t, entity_index> candidate;
    for (size_t i = 0; i < analysis.entity_table.size(); i++) {
        may_throw.append(0);
        candidate.append(0);
    }
    for (const ThrowRecord &r : throw_records) {
        candidate[r.function] = 1;
        if (r.direct)
            may_throw[r.function] = 1;
    }
    /* a callee without a definition here may throw */
    for (bool changed = true; changed;) {
        changed = false;
        for (const ThrowRecord &r : throw_records) {
            if (may_throw[r.function])
                continue;
            for (uint32_t i = 0; i < r.count; i++) {
                entity_index callee = throw_record_callees[r.first + i];
                if (!candidate[callee] || may_throw[callee]) {
                    may_throw[r.function] = 1;
                    changed = true;
                    break;
                }
            }
        }
    }
    /* (a function lowered twice, as its base and complete object
       variants, has a record of each: the same body) */
    ::ast *a = cc::ast_builder_ast(c);
    for (const ThrowRecord &r : throw_records) {
        /* a call to it needs no landing pad, as clang's to a function it found nounwind */
        if (!may_throw[r.function] && r.symbol)
            cc::ast_builder_symbol_flags_add(c, r.symbol,
                                             cc::AST_SYMBOL_FLAG_NOTHROW);
        if (!r.wrapper || may_throw[r.function])
            continue;
        const cc::node &wrapper = a->nodes[r.wrapper];
        a->lists[wrapper.b] = r.guarded;
    }
}

/* the waiting functions a lowered definition uses, until none is left
   that one uses; the others have no code */
bool c_lowering::lower_waiting_functions()
{
    scoped_value<bool> waiting(lowering_waiting, true);
    for (bool progress = true; progress;) {
        progress = false;
        /* by index: a function's lowering appends to waiting_functions */
        for (size_t i = 0; i < waiting_functions.size(); i++) {
            entity_index e = waiting_functions[i];
            if (!e || !used_symbols[e])
                continue;
            waiting_functions[i] = 0;
            is_waiting[e] = 0;
            progress = true;
            if (!function_definition_or_drop(e))
                return false;
        }
    }
    return true;
}

} // namespace cplusplus::lowering

namespace cplusplus
{

using lowering::c_lowering;

/* the first refusal of the declaration holder, 0 if there is none */
static const unsupported_construct *
refusal_of_holder(const semantic_analysis &analysis, SyntaxRef holder)
{
    for (const analysed_declaration &d : analysis.declarations)
        if (d.has_unsupported && d.node.first_token() == holder.first_token() &&
            d.node.end_token() == holder.end_token())
            return &analysis.unsupported[d.first_unsupported];
    for (size_t i = 1; i < analysis.unsupported.size(); i++) {
        const unsupported_construct &u = analysis.unsupported[i];
        if (u.node.first_token() >= holder.first_token() &&
            u.node.first_token() < holder.end_token())
            return &u;
    }
    return nullptr;
}

/* follows the holders from u to the refusal the others come from */
static void root_cause(const semantic_analysis &analysis,
                       const unsupported_construct &u, lowering_failure &why)
{
    const unsupported_construct *root = &u;
    /* (a bound: holders could name each other) */
    for (unsigned step = 0; step < 8 && root->holder; step++) {
        const unsupported_construct *next =
            refusal_of_holder(analysis, root->holder);
        if (!next || next == root)
            break;
        root = next;
    }
    if (root == &u)
        return;
    why.cause_at = root->node.first_token();
    why.cause_subclause = root->subclause;
    why.cause_detail = root->detail;
    why.cause_file = root->file;
    why.cause_line = root->line;
}

bool analysis_complete(const semantic_analysis &analysis, lowering_failure &why)
{
    for (const analysed_declaration &d : analysis.declarations)
        if (d.result != analysis_result::well_formed) {
            why.at = d.node.first_token();
            if (d.result == analysis_result::unsupported && d.has_unsupported) {
                const unsupported_construct &u =
                    analysis.unsupported[d.first_unsupported];
                why.subclause = u.subclause;
                why.file = u.file;
                why.line = u.line;
                why.function = u.function;
                why.detail = u.detail;
                why.at = u.node.first_token();
                root_cause(analysis, u, why);
            }
            why.what = "a declaration that is not well-formed";
            why.front_end = true;
            if (d.result == analysis_result::not_parsed) {
                why.what = "a declaration the parser kept as tokens";
                /* the first part of it the parser kept, and why */
                auto node = d.node;
                for (const parser::unparsed_reason &r :
                     analysis.parsed().unparsed_reasons)
                    if (r.first >= node.first_token() &&
                        r.first < node.end_token() && r.expected) {
                        why.parse_at = r.at;
                        why.expected = r.expected;
                        why.parse_subclause = r.subclause;
                        why.later_step = r.later_step;
                        break;
                    }
            }
            return false;
        }
    return true;
}

bool lower_translation_unit(const semantic_analysis &analysis,
                            token_stream &tokens, cc::Context *c, int target,
                            lowering_failure &why, const char *main_path,
                            bool rtti, bool inlines_hidden,
                            int default_visibility)
{
    c_lowering lowering(analysis, tokens, c, target, main_path, rtti,
                        inlines_hidden, default_visibility);
    /* [impl.clang]: the closures unique to the translation unit numbered
       in the order their symbols are made (itanium_mangler) */
    analysis.unnumbered_closures.clear();
    analysis.number_closures = true;
    bool lowered = lowering.translation_unit();
    why = lowering.failure;
    return lowered;
}

} // namespace cplusplus
