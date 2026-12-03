/* exceptions.cpp: throw-expressions, try-blocks and handlers, the destruction of objects when an exception unwinds (lower-internal.h; doc/PLAN-vir-eh.md E8) */
#include "lower-internal.h"

namespace cplusplus::lowering
{

/*
 * [except.throw]/3, [abi:eh-2.4.3]: ({ T *p = (T *)__cxa_allocate_exception(sizeof (T)); the initialization
 * of *p; __cxa_throw(p, &_ZTI<T>, the destructor or null); }).  /4: without an operand,
 * __cxa_rethrow().
 */
uint32_t c_lowering::throw_expression(const semantic_node &n)
{
    if (!in_function || !cc::ast_builder_exceptions_enabled(c))
        return fail("a throw-expression without exceptions", n.at);
    cc::ast_qualified_type vp = pointer_to(void_type);
    if (!n.a)
        return runtime_call(cxa_rethrow, "__cxa_rethrow", void_type, nullptr,
                            nullptr, 0);
    qualified_type object = n.computation;
    cc::ast_qualified_type t = type(object, n.at), pointer = pointer_to(t);
    cc::ast_qualified_type size_type =
        cc::ast_builder_type_basic(cc::AST_TYPE_LONG);
    uint32_t info = typeinfo_address(object.unqualified(), n.at);
    if (!info)
        return 0;
    owned_array<uint32_t> items;
    uint32_t bytes = cc::ast_builder_integer(
        c, size_type, static_cast<int64_t>(analysis.size_of_type(object)));
    uint32_t memory =
        runtime_call(cxa_allocate_exception, "__cxa_allocate_exception", vp,
                     &size_type, &bytes, 1);
    if (!memory)
        return 0;
    uint32_t p = c_local(c, pointer);
    items.append(c_declare(c, p));
    items.append(c_statement(
        c, assign(pointer, c_variable(c, p, pointer),
                  cast(memory, pointer, cc::AST_CAST_POINTER_TO_POINTER))));
    {
        allocation bound(*this, p, pointer, count_symbol);
        uint32_t done = initialize_into(p, object, t, n.a, true);
        if (!done)
            return 0;
        items.append(c_statement(c, done));
    }
    cc::ast_qualified_type dt =
        cc::ast_builder_type_function(c, void_type, &vp, 1, false);
    qualified_type element;
    entity_index destructor = element_destructor(object, element);
    uint32_t function = cast(cc::ast_builder_integer(c, size_type, 0),
                             pointer_to(dt), cc::AST_CAST_INTEGER_TO_POINTER);
    if (destructor) {
        uint32_t d = special_callee(destructor, n.at);
        if (!d)
            return 0;
        cc::ast_builder_symbol_flags_add(c, d,
                                         cc::AST_SYMBOL_FLAG_ADDRESS_TAKEN);
        cc::ast_qualified_type f = entity_type(destructor, n.at);
        function = cast(make(cc::AST_NODE_VARIABLE, f, d, 0, 0, 0, 0),
                        pointer_to(f), cc::AST_CAST_FUNCTION_DECAY);
    }
    cc::ast_qualified_type parameters[3] = {vp, vp, pointer_to(dt)};
    uint32_t arguments[3] = {
        cast(c_variable(c, p, pointer), vp, cc::AST_CAST_POINTER_TO_POINTER),
        info, function};
    uint32_t thrown = runtime_call(cxa_throw, "__cxa_throw", void_type,
                                   parameters, arguments, 3);
    if (!thrown)
        return 0;
    items.append(c_statement(c, thrown));
    return statement_expression(void_type, block(items));
}

/* [except.handle]/10: the exception object a handler's variable is initialized from: *(T *)p, p what
   __cxa_begin_catch returned; a pointer is that value itself ([abi:eh-2.5.1]), so *(T *)&p */
uint32_t c_lowering::exception_object(const semantic_node &n)
{
    if (!exception_symbol)
        return fail("an exception object outside a handler", n.at);
    cc::ast_qualified_type vp = pointer_to(void_type), t = type(n.type, n.at);
    uint32_t held = c_variable(c, exception_symbol, vp);
    uint32_t pointer = held;
    if (record(n.type).kind == type_kind::pointer)
        pointer = address_of(held, pointer_to(vp));
    return dereference(
        cast(pointer, pointer_to(t), cc::AST_CAST_POINTER_TO_POINTER), t);
}

/*
 * [except.pre], [except.handle]: the try-block's statement and handlers as ast_builder_try builds them.  A
 * handler runs ex = __cxa_begin_catch(exception) first; a cleanup variable calls __cxa_end_catch on every
 * way out of it, also when an exception unwinds out of it ([except.handle]/7: "the exception is destroyed
 * when the handler exits").  The handler's variable is made as any block variable is, from the exception
 * object; "catch (...)" has none.
 */
uint32_t c_lowering::try_statement(const semantic_node &n)
{
    if (!in_function || !cc::ast_builder_exceptions_enabled(c))
        return fail("a try-block without exceptions", n.at);
    uint32_t body = statement(n.a);
    if (!body)
        return 0;
    return guarded_by_handlers(body, n, false);
}

/* [except.handle]/14: "The currently handled exception is rethrown if control reaches the end of a
   handler of the function-try-block of a constructor or destructor" (rethrown) */
uint32_t c_lowering::guarded_by_handlers(uint32_t body, const semantic_node &n,
                                         bool rethrown)
{
    if (!in_function || !cc::ast_builder_exceptions_enabled(c))
        return fail("a try-block without exceptions", n.at);
    cc::ast_qualified_type vp = pointer_to(void_type);
    cc::ast_qualified_type byte = cc::ast_builder_type_basic(cc::AST_TYPE_CHAR);
    uint32_t exception = c_local(c, vp);
    owned_array<cc::ast_builder_catch> handlers;
    checked_span<const uint32_t> items = analysis.semantics.items(n.first);
    for (uint32_t i = 0; i < n.count; i++) {
        const semantic_node &h = node(items[i]);
        cc::ast_builder_catch k = {};
        if (h.computation != qualified_type()) {
            k.type = typeinfo(h.computation.unqualified(), h.at);
            if (!k.type)
                return 0;
        }
        owned_array<uint32_t> out;
        uint32_t argument = c_variable(c, exception, vp);
        uint32_t begun = runtime_call(cxa_begin_catch, "__cxa_begin_catch", vp,
                                      &vp, &argument, 1);
        if (!begun)
            return 0;
        uint32_t held = c_local(c, vp);
        out.append(c_declare(c, held, begun));
        uint32_t end = c_local(c, byte);
        cc::ast_builder_symbol_cleanup(c, end,
                                       cc::ast_builder_end_catch_function(c));
        out.append(c_declare(c, end));
        uint32_t outer = exception_symbol;
        exception_symbol = held;
        size_t mark = live.size();
        if (h.a)
            declaration_items(node(h.a), out);
        uint32_t inner = statement(h.c);
        if (inner) {
            /* [except.handle]/15: the variable lives until the
               handler exits: its destruction follows the statement */
            out.append(inner);
            destroy(mark, out, h.at);
            if (rethrown) {
                uint32_t again = runtime_call(cxa_rethrow, "__cxa_rethrow",
                                              void_type, nullptr, nullptr, 0);
                if (!again)
                    return 0;
                out.append(c_statement(c, again));
            }
        }
        live.resize(mark);
        exception_symbol = outer;
        if (!inner)
            return 0;
        k.body = block(out);
        handlers.append(k);
    }
    return cc::ast_builder_try(c, body, exception, handlers.data(),
                               static_cast<uint32_t>(handlers.size()));
}

/*
 * [except.spec]/5: "Whenever an exception is thrown and the search for a
 * handler encounters the outermost block of a function with a non-throwing
 * exception specification, the function std::terminate is invoked": the
 * body in a try block whose catch (...) calls it.
 */
uint32_t c_lowering::terminating_body(uint32_t block_node, token_index at)
{
    cc::ast_builder_exceptions_ready(c, true);
    cc::ast_qualified_type vp = pointer_to(void_type);
    uint32_t exception = c_local(c, vp);
    uint32_t argument = c_variable(c, exception, vp);
    uint32_t begun = runtime_call(cxa_begin_catch, "__cxa_begin_catch", vp, &vp,
                                  &argument, 1);
    uint32_t terminate = runtime_call(terminate_function, "_ZSt9terminatev",
                                      void_type, nullptr, nullptr, 0);
    if (!begun || !terminate)
        return fail("a call of std::terminate", at);
    uint32_t handled[2] = {c_statement(c, begun), c_statement(c, terminate)};
    cc::ast_builder_catch all = {};
    all.body = block(handled, 2);
    uint32_t guarded = cc::ast_builder_try(c, block_node, exception, &all, 1);
    return block(&guarded, 1);
}

/*
 * C++14's [except.spec]/9: "Whenever an exception of type E is thrown and the search for a handler
 * encounters the outermost block of a function with an exception specification that does not allow
 * E, then, if the function definition has a dynamic-exception-specification, the function
 * std::unexpected() is called": the body in a try block whose handler for each type allowed
 * rethrows it and whose catch (...) calls std::unexpected() in a try block of its own.
 * C++14's 15.5.2/2: "If the std::unexpected() function exits by throwing an exception, ... if
 * the exception-specification does not allow the exception, then ... std::terminate()" (allowed:
 * rethrown; the std::bad_exception replacement of /3 is not made).
 */
uint32_t c_lowering::unexpected_filter(uint32_t block_node,
                                       const exception_specification &allowed,
                                       token_index at)
{
    cc::ast_qualified_type vp = pointer_to(void_type);
    cc::ast_qualified_type byte = cc::ast_builder_type_basic(cc::AST_TYPE_CHAR);
    /* the handlers: one rethrowing each type allowed, then catch (...) running otherwise */
    auto filter = [&](uint32_t body, uint32_t otherwise) -> uint32_t {
        uint32_t exception = c_local(c, vp);
        owned_array<cc::ast_builder_catch> handlers;
        for (uint32_t i = 0; i < allowed.type_count; i++) {
            qualified_type t = qualified_type::make(
                analysis.exception_type(allowed, i), cv_none);
            /* ([except.handle]/3: a handler of T& matches as one of T) */
            const struct type &r = record(t);
            if (r.kind == type_kind::lvalue_reference ||
                r.kind == type_kind::rvalue_reference)
                t = r.operand;
            cc::ast_builder_catch k = {};
            k.type = typeinfo(t.unqualified(), at);
            if (!k.type)
                return 0;
            uint32_t argument = c_variable(c, exception, vp);
            uint32_t begun = runtime_call(cxa_begin_catch, "__cxa_begin_catch",
                                          vp, &vp, &argument, 1);
            uint32_t again = runtime_call(cxa_rethrow, "__cxa_rethrow",
                                          void_type, nullptr, nullptr, 0);
            if (!begun || !again)
                return 0;
            uint32_t end = c_local(c, byte);
            cc::ast_builder_symbol_cleanup(
                c, end, cc::ast_builder_end_catch_function(c));
            uint32_t items[3] = {c_statement(c, begun), c_declare(c, end),
                                 c_statement(c, again)};
            k.body = block(items, 3);
            handlers.append(k);
        }
        uint32_t argument = c_variable(c, exception, vp);
        uint32_t begun = runtime_call(cxa_begin_catch, "__cxa_begin_catch", vp,
                                      &vp, &argument, 1);
        if (!begun)
            return 0;
        uint32_t end = c_local(c, byte);
        cc::ast_builder_symbol_cleanup(c, end,
                                       cc::ast_builder_end_catch_function(c));
        cc::ast_builder_catch all = {};
        uint32_t items[3] = {c_statement(c, begun), c_declare(c, end),
                             otherwise};
        all.body = block(items, 3);
        handlers.append(all);
        uint32_t guarded =
            cc::ast_builder_try(c, body, exception, handlers.data(),
                                static_cast<uint32_t>(handlers.size()));
        return block(&guarded, 1);
    };
    uint32_t unexpected = runtime_call(unexpected_function, "_ZSt10unexpectedv",
                                       void_type, nullptr, nullptr, 0);
    uint32_t terminate = runtime_call(terminate_function, "_ZSt9terminatev",
                                      void_type, nullptr, nullptr, 0);
    if (!unexpected || !terminate)
        return fail("a call of std::unexpected", at);
    uint32_t called = c_statement(c, unexpected);
    uint32_t replaced = filter(block(&called, 1), c_statement(c, terminate));
    if (!replaced)
        return 0;
    return filter(block_node, replaced);
}

/* [stmt.dcl]/3: "If the initialization exits by throwing an exception, the initialization is not
   complete, so it will be tried again": while unwinding, __cxa_guard_abort ([abi:once-ctor]) on the
   guard; the cleanup variable, which out declares holding the guard's address (the caller clears it once
   __cxa_guard_release ran) */
uint32_t c_lowering::abort_guard(uint32_t guard_address,
                                 owned_array<uint32_t> &out)
{
    cc::ast_qualified_type vp = pointer_to(void_type), vpp = pointer_to(vp);
    if (!guard_abort_cleanup) {
        cc::ast_qualified_type ft =
            cc::ast_builder_type_function(c, void_type, &vpp, 1, false);
        owned_buffer name;
        common::buffer_string_append(name.get(), ".Lcxx_guard_abort");
        uint32_t f = cc::ast_builder_symbol(c, cc::AST_SYMBOL_FUNCTION,
                                            name.data(), name.size(), ft,
                                            cc::AST_STORAGE_STATIC, 0, 0);
        cc::ast_builder_toplevel(c, f);
        uint32_t g = c_local(c, vpp);
        cc::ast_builder_symbol_flags_add(c, g, cc::AST_SYMBOL_FLAG_PARAMETER);
        uint32_t argument = dereference(c_variable(c, g, vpp), vp);
        uint32_t abort = 0;
        uint32_t call = runtime_call(abort, "__cxa_guard_abort", void_type, &vp,
                                     &argument, 1);
        if (!call)
            return 0;
        uint32_t guarded =
            if_statement(truth(dereference(c_variable(c, g, vpp), vp)),
                         c_statement(c, call), 0);
        uint32_t body = block(&guarded, 1);
        struct cc::node &b = cc::ast_builder_ast(c)->nodes[body];
        b.a = cc::ast_builder_list(c, &g, 1);
        b.aux = 1;
        cc::ast_builder_symbol_body(c, f, body);
        cc::ast_builder_symbol_flags_add(c, f, cc::AST_SYMBOL_FLAG_DEFINED);
        guard_abort_cleanup = f;
    }
    uint32_t held = c_local(c, vp);
    cc::ast_builder_symbol_cleanup(c, held, guard_abort_cleanup);
    out.append(c_declare(
        c, held, cast(guard_address, vp, cc::AST_CAST_POINTER_TO_POINTER)));
    return held;
}

/* the function that destroys what a guard points to: void f(void **g) { if (*g) ~T(*g); }; with_vtt,
   *g points to the pair of the object and the sub-VTT its base object destructor takes */
uint32_t c_lowering::unwind_function(entity_index destructor,
                                     qualified_type object, token_index at,
                                     bool with_vtt)
{
    qualified_type element;
    element_destructor(object, element);
    uint64_t count = element_count(object, element);
    for (size_t i = 0; i < unwind_destructors.size(); i++)
        if (unwind_destructors[i] == destructor &&
            (unwind_with_vtt[i] != 0) == with_vtt && unwind_counts[i] == count)
            return unwind_functions[i];
    cc::ast_qualified_type vp = pointer_to(void_type), vpp = pointer_to(vp);
    cc::ast_qualified_type t = type(object, at), pointer = pointer_to(t);
    cc::ast_qualified_type ft =
        cc::ast_builder_type_function(c, void_type, &vpp, 1, false);
    owned_buffer name;
    common::buffer_string_append(name.get(), ".Lcxx_unwind");
    if (!unwind_functions.empty())
        common::buffer_format_append(
            name.get(), ".%u", static_cast<unsigned>(unwind_functions.size()));
    uint32_t f =
        cc::ast_builder_symbol(c, cc::AST_SYMBOL_FUNCTION, name.data(),
                               name.size(), ft, cc::AST_STORAGE_STATIC, 0, 0);
    cc::ast_builder_toplevel(c, f);
    uint32_t g = c_local(c, vpp);
    cc::ast_builder_symbol_flags_add(c, g, cc::AST_SYMBOL_FLAG_PARAMETER);
    uint32_t held = dereference(c_variable(c, g, vpp), vp);
    uint32_t self = held, vtt = 0;
    if (with_vtt) {
        uint32_t pair = cast(held, vpp, cc::AST_CAST_POINTER_TO_POINTER);
        self = dereference(pair, vp);
        uint32_t second = dereference(c_variable(c, g, vpp), vp);
        uint32_t table =
            make(cc::AST_NODE_INDEX, vp,
                 cast(second, vpp, cc::AST_CAST_POINTER_TO_POINTER),
                 to_ptrdiff(cc::ast_builder_integer(
                     c, cc::ast_builder_type_basic(cc::AST_TYPE_INT), 1)),
                 0, 0, cc::AST_NODE_FLAG_LVALUE);
        vtt = cast(table, vpp, cc::AST_CAST_POINTER_TO_POINTER);
    }
    uint32_t destroyed = 0;
    if (count) {
        /* [class.dtor]/13: an array's elements, last first */
        cc::ast_qualified_type index_type =
            cc::ast_builder_type_basic(cc::AST_TYPE_LONG);
        cc::ast_qualified_type et = type(element, at), ep = pointer_to(et);
        uint32_t i = c_local(c, index_type);
        uint32_t one =
            make(cc::AST_NODE_INDEX, et,
                 cast(self, ep, cc::AST_CAST_POINTER_TO_POINTER),
                 c_variable(c, i, index_type), 0, 0, cc::AST_NODE_FLAG_LVALUE);
        uint32_t call = special_call(destructor, address_of(one, ep), {}, at);
        if (!call)
            return 0;
        uint32_t items[2] = {
            c_declare(c, i),
            counted_loop(i, index_type,
                         cc::ast_builder_integer(c, index_type,
                                                 static_cast<int64_t>(count)),
                         true, c_statement(c, call))};
        destroyed = block(items, 2);
    } else {
        uint32_t call = special_call(
            destructor, cast(self, pointer, cc::AST_CAST_POINTER_TO_POINTER),
            {}, at, vtt);
        if (!call)
            return 0;
        destroyed = c_statement(c, call);
    }
    cleanup_body(f, g, destroyed);
    unwind_destructors.append(destructor);
    unwind_functions.append(f);
    unwind_with_vtt.append(static_cast<uint8_t>(with_vtt));
    unwind_counts.append(count);
    return f;
}

/* the body of the cleanup function f (void **g): if (*g) statement */
uint32_t c_lowering::cleanup_body(uint32_t f, uint32_t g, uint32_t statement)
{
    cc::ast_qualified_type vp = pointer_to(void_type), vpp = pointer_to(vp);
    uint32_t guarded = if_statement(
        truth(dereference(c_variable(c, g, vpp), vp)), statement, 0);
    uint32_t body = block(&guarded, 1);
    struct cc::node &b = cc::ast_builder_ast(c)->nodes[body];
    b.a = cc::ast_builder_list(c, &g, 1);
    b.aux = 1;
    cc::ast_builder_symbol_body(c, f, body);
    cc::ast_builder_symbol_flags_add(c, f, cc::AST_SYMBOL_FLAG_DEFINED);
    return f;
}

/* void f(void **g): *g is the pair {first element, elements built}, which
   are destroyed last first */
uint32_t c_lowering::partial_unwind_function(entity_index destructor,
                                             qualified_type element,
                                             token_index at)
{
    for (size_t i = 0; i < unwind_destructors.size(); i++)
        if (unwind_destructors[i] == destructor &&
            unwind_counts[i] == counted_at_run_time)
            return unwind_functions[i];
    cc::ast_qualified_type vp = pointer_to(void_type), vpp = pointer_to(vp);
    cc::ast_qualified_type et = type(element, at), ep = pointer_to(et);
    cc::ast_qualified_type index_type =
        cc::ast_builder_type_basic(cc::AST_TYPE_LONG);
    cc::ast_qualified_type ft =
        cc::ast_builder_type_function(c, void_type, &vpp, 1, false);
    owned_buffer name;
    common::buffer_string_append(name.get(), ".Lcxx_unwind");
    if (!unwind_functions.empty())
        common::buffer_format_append(
            name.get(), ".%u", static_cast<unsigned>(unwind_functions.size()));
    uint32_t f =
        cc::ast_builder_symbol(c, cc::AST_SYMBOL_FUNCTION, name.data(),
                               name.size(), ft, cc::AST_STORAGE_STATIC, 0, 0);
    cc::ast_builder_toplevel(c, f);
    uint32_t g = c_local(c, vpp);
    cc::ast_builder_symbol_flags_add(c, g, cc::AST_SYMBOL_FLAG_PARAMETER);
    auto member = [&](int index) {
        uint32_t pair = cast(dereference(c_variable(c, g, vpp), vp), vpp,
                             cc::AST_CAST_POINTER_TO_POINTER);
        uint32_t offset = cc::ast_builder_integer(c, index_type, index);
        return make(cc::AST_NODE_INDEX, vp, pair, offset, 0, 0,
                    cc::AST_NODE_FLAG_LVALUE);
    };
    uint32_t i = c_local(c, index_type);
    uint32_t one =
        make(cc::AST_NODE_INDEX, et,
             cast(member(0), ep, cc::AST_CAST_POINTER_TO_POINTER),
             c_variable(c, i, index_type), 0, 0, cc::AST_NODE_FLAG_LVALUE);
    uint32_t call = special_call(destructor, address_of(one, ep), {}, at);
    if (!call)
        return 0;
    uint32_t items[2] = {c_declare(c, i),
                         counted_loop(i, index_type,
                                      cast(member(1), index_type,
                                           cc::AST_CAST_POINTER_TO_INTEGER),
                                      true, c_statement(c, call))};
    cleanup_body(f, g, block(items, 2));
    unwind_destructors.append(destructor);
    unwind_functions.append(f);
    unwind_with_vtt.append(0);
    unwind_counts.append(counted_at_run_time);
    return f;
}

c_lowering::partial_array
c_lowering::partial_array_cleanup(qualified_type element, token_index at,
                                  owned_array<uint32_t> &declarations)
{
    partial_array p;
    qualified_type object;
    entity_index destructor = element_destructor(element, object);
    if (!destructor || !cc::ast_builder_exceptions_enabled(c) || !in_function)
        return p;
    uint32_t f = partial_unwind_function(destructor, object, at);
    if (!f)
        return p;
    cc::ast_qualified_type vp = pointer_to(void_type);
    p.array = cc::ast_builder_type_array(c, vp, 2, true);
    p.pair = c_local(c, p.array);
    declarations.append(c_declare(c, p.pair));
    p.guard = c_local(c, vp);
    cc::ast_builder_symbol_cleanup(c, p.guard, f);
    declarations.append(
        c_declare(c, p.guard,
                  cast(cc::ast_builder_integer(
                           c, cc::ast_builder_type_basic(cc::AST_TYPE_LONG), 0),
                       vp, cc::AST_CAST_INTEGER_TO_POINTER)));
    return p;
}

uint32_t c_lowering::partial_array_set(const partial_array &p, uint32_t first,
                                       uint32_t count)
{
    cc::ast_qualified_type vp = pointer_to(void_type);
    uint32_t set_first =
        assign(vp, dereference(element_address(p.pair, p.array, 0), vp),
               cast(first, vp, cc::AST_CAST_POINTER_TO_POINTER));
    uint32_t set_count =
        assign(vp, dereference(element_address(p.pair, p.array, 1), vp),
               cast(count, vp, cc::AST_CAST_INTEGER_TO_POINTER));
    uint32_t armed = assign(vp, c_variable(c, p.guard, vp),
                            cast(element_address(p.pair, p.array, 0), vp,
                                 cc::AST_CAST_POINTER_TO_POINTER));
    return comma(vp, comma(vp, set_first, set_count), armed);
}

/* [except.ctor]/1: "As control passes from the point where an exception is thrown to a handler, destructors
   are invoked for all automatic objects constructed since the try block was entered": the guard of the
   object in symbol s, declared (with the address as its value) in out after the object's construction */
uint32_t c_lowering::guard_object(uint32_t s, qualified_type object,
                                  entity_index destructor, token_index at,
                                  owned_array<uint32_t> &out)
{
    return guard_subobject(c_variable(c, s, type(object, at)), object,
                           destructor, at, out);
}

/* the guard of the object the glvalue names, declared (with the address as its value) in out after the
   object's construction */
uint32_t c_lowering::guard_subobject(uint32_t lvalue, qualified_type object,
                                     entity_index destructor, token_index at,
                                     owned_array<uint32_t> &out)
{
    if (!cc::ast_builder_exceptions_enabled(c) || !in_function)
        return 0;
    uint32_t f = unwind_function(destructor, object, at);
    if (!f)
        return 0;
    cc::ast_qualified_type vp = pointer_to(void_type), t = type(object, at);
    uint32_t address = cast(address_of(lvalue, pointer_to(t)), vp,
                            cc::AST_CAST_POINTER_TO_POINTER);
    uint32_t guard = c_local(c, vp);
    cc::ast_builder_symbol_cleanup(c, guard, f);
    out.append(c_declare(c, guard, address));
    return guard;
}

/* [except.ctor]/3 for a base class subobject with virtual bases: its base object destructor takes the
   sub-VTT the constructor gave its constructor ([abi:vtable-ctor-vtt]) */
uint32_t c_lowering::guard_base_with_vtt(uint32_t lvalue, qualified_type object,
                                         entity_index destructor, uint32_t vtt,
                                         token_index at,
                                         owned_array<uint32_t> &out)
{
    if (!cc::ast_builder_exceptions_enabled(c) || !in_function)
        return 0;
    uint32_t f = unwind_function(destructor, object, at, true);
    if (!f)
        return 0;
    cc::ast_qualified_type vp = pointer_to(void_type);
    cc::ast_qualified_type t = type(object, at);
    cc::ast_qualified_type array = cc::ast_builder_type_array(c, vp, 2, true);
    uint32_t pair = c_local(c, array);
    out.append(c_declare(c, pair));
    uint32_t values[2] = {cast(address_of(lvalue, pointer_to(t)), vp,
                               cc::AST_CAST_POINTER_TO_POINTER),
                          cast(vtt, vp, cc::AST_CAST_POINTER_TO_POINTER)};
    for (uint32_t i = 0; i < 2; i++)
        out.append(c_statement(
            c, assign(vp, dereference(element_address(pair, array, i), vp),
                      values[i])));
    uint32_t guard = c_local(c, vp);
    cc::ast_builder_symbol_cleanup(c, guard, f);
    out.append(c_declare(c, guard,
                         cast(element_address(pair, array, 0), vp,
                              cc::AST_CAST_POINTER_TO_POINTER)));
    return guard;
}

/* [except.ctor]/3: "If the compound-statement of the function-body of a constructor exits via an exception,
   ... the destructors for the fully constructed base classes and non-variant members ... are invoked"; the
   statements of block ([class.base.init]), a guard after each one that constructs a class-type base or
   member with a destructor.  A member array a loop constructs has one guard for the elements built so
   far, and then for all of them. */
uint32_t c_lowering::member_initializations(uint32_t initializations,
                                            owned_array<uint32_t> &out)
{
    uint32_t guarded = 0;
    /* a block of the statements, or the one statement */
    const semantic_node &group = node(initializations);
    uint32_t count = 1;
    uint32_t single[1] = {initializations};
    checked_span<const uint32_t> items(single, 1);
    if (group.kind == semantic_kind::block ||
        group.kind == semantic_kind::declarations) {
        items = analysis.semantics.items(group.first);
        count = group.count;
    }
    for (uint32_t i = 0; i < count; i++) {
        const semantic_node &s = node(items[i]);
        partial_array elements;
        if (s.kind == semantic_kind::array_loop && !s.b) {
            const semantic_node &each = node(s.a);
            if (each.kind == semantic_kind::expression_statement && each.a &&
                node(each.a).kind == semantic_kind::construct && node(each.a).a)
                elements = partial_array_cleanup(node(each.a).type,
                                                 node(each.a).at, out);
        }
        member_array = elements;
        uint32_t lowered = statement(items[i]);
        member_array = partial_array();
        if (failure.what)
            return 0;
        out.append(lowered);
        if (elements.guard) {
            cc::ast_qualified_type vp = pointer_to(void_type);
            uint32_t all = cc::ast_builder_integer(
                c, cc::ast_builder_type_basic(cc::AST_TYPE_LONG),
                static_cast<int64_t>(s.value));
            out.append(c_statement(
                c, assign(vp,
                          dereference(
                              element_address(elements.pair, elements.array, 1),
                              vp),
                          cast(all, vp, cc::AST_CAST_INTEGER_TO_POINTER))));
            scope_record r;
            r.kind = scope_record::constructed;
            r.guard = elements.guard;
            live.append(r);
            guarded++;
            continue;
        }
        if (s.kind != semantic_kind::expression_statement || !s.a ||
            (s.d == semantic_analysis::complete_object_only &&
             structor_variant == 2) ||
            (s.d != semantic_analysis::complete_object_only &&
             structor_variant == 3))
            continue;
        const semantic_node &x = node(s.a);
        /* a constructor's call on the subobject, or a member's store of
           its initialization (subobject_store) */
        if (!(x.kind == semantic_kind::construct && x.a) &&
            !(x.kind == semantic_kind::assignment && x.d))
            continue;
        qualified_type object;
        entity_index destructor = element_destructor(x.type, object);
        if (!destructor)
            continue;
        uint32_t lvalue = expression(x.a);
        if (!lvalue)
            return 0;
        /* (a base with virtual bases is destroyed by its base object
           destructor; a member is a complete object) */
        uint32_t vtt = 0;
        if (entity_index b = base_subobject_of(x.a))
            vtt = vtt_argument(b, x.at);
        if (failure.what)
            return 0;
        uint32_t guard = 0;
        if (vtt)
            guard =
                guard_base_with_vtt(lvalue, x.type, destructor, vtt, x.at, out);
        else
            guard = guard_subobject(lvalue, x.type, destructor, x.at, out);
        if (!guard)
            continue;
        scope_record r;
        r.kind = scope_record::constructed;
        r.guard = guard;
        live.append(r);
        guarded++;
    }
    return guarded;
}

/* the statements of a block of semantic statements (or the one statement) */
static checked_span<const uint32_t>
statements_of(const semantic_analysis &analysis, const uint32_t &single)
{
    const semantic_node &group = analysis.semantics[single];
    if (group.kind == semantic_kind::block ||
        group.kind == semantic_kind::declarations)
        return checked_span<const uint32_t>(
            analysis.semantics.items(group.first).data(), group.count);
    return checked_span<const uint32_t>(&single, 1);
}

/* [except.ctor]/3: "If the initialization or destruction of an object other than by delegating constructor
   is terminated by an exception, the destructor is invoked for each of the object's direct subobjects
   and, for a complete object, virtual base class subobjects, whose initialization has completed and whose
   destructor has not yet begun execution": a destructor's guard of each subobject the destructions
   (the function_body's c, in the order of destruction) destroy, declared in out in the order of
   construction (destruction_guards) */
void c_lowering::guard_subobjects(uint32_t subobjects,
                                  owned_array<uint32_t> &out)
{
    if (!cc::ast_builder_exceptions_enabled(c) || !in_function)
        return;
    checked_span<const uint32_t> items = statements_of(analysis, subobjects);
    for (size_t i = 0; i < items.size(); i++)
        destruction_guards.append(0);
    for (size_t i = items.size(); i-- > 0;) {
        const semantic_node &s = node(items[i]);
        if (s.kind != semantic_kind::expression_statement || !s.a ||
            (s.d == semantic_analysis::complete_object_only &&
             structor_variant == 2) ||
            (s.d != semantic_analysis::complete_object_only &&
             structor_variant == 3))
            continue;
        const semantic_node &x = node(s.a);
        if (x.kind != semantic_kind::destroy || !x.a)
            continue;
        qualified_type object = node(x.a).type, element;
        entity_index destructor = element_destructor(object, element);
        if (!destructor)
            continue;
        uint32_t lvalue = expression(x.a);
        if (!lvalue)
            return;
        uint32_t vtt = 0;
        if (entity_index b = base_subobject_of(x.a))
            vtt = vtt_argument(b, x.at);
        if (failure.what)
            return;
        if (vtt)
            destruction_guards[i] =
                guard_base_with_vtt(lvalue, object, destructor, vtt, x.at, out);
        else
            destruction_guards[i] =
                guard_subobject(lvalue, object, destructor, x.at, out);
    }
}

/* [class.dtor]/13: the destructions of a destructor's subobjects, each guard cleared as its
   destruction begins */
uint32_t c_lowering::subobject_destructions(uint32_t subobjects)
{
    if (destruction_guards.empty())
        return statement(subobjects);
    checked_span<const uint32_t> items = statements_of(analysis, subobjects);
    owned_array<uint32_t> out;
    for (size_t i = 0; i < items.size(); i++) {
        if (i < destruction_guards.size() && destruction_guards[i])
            out.append(c_statement(c, guard_clear(destruction_guards[i])));
        uint32_t lowered = statement(items[i]);
        if (!lowered)
            return 0;
        out.append(lowered);
    }
    return block(out);
}

/* [except.ctor]/1 for a temporary of a full-expression: its guard, declared before the
   full-expression (null: nothing to destroy while unwinding), set by guard_set once the
   temporary is constructed and cleared by guard_clear before the lowering destroys it
   ([class.temporary]/4: "destroyed as the last step in evaluating the full-expression") */
uint32_t c_lowering::guard_temporary(qualified_type object,
                                     entity_index destructor, token_index at)
{
    if (!cc::ast_builder_exceptions_enabled(c) || !in_function ||
        !temporaries_in_block)
        return 0;
    uint32_t f = unwind_function(destructor, object, at);
    if (!f)
        return 0;
    cc::ast_qualified_type vp = pointer_to(void_type);
    uint32_t guard = c_local(c, vp);
    cc::ast_builder_symbol_cleanup(c, guard, f);
    temporaries.append(
        c_declare(c, guard,
                  cast(cc::ast_builder_integer(
                           c, cc::ast_builder_type_basic(cc::AST_TYPE_LONG), 0),
                       vp, cc::AST_CAST_INTEGER_TO_POINTER)));
    return guard;
}

/* [expr.new]/25: "If any part of the object initialization described above terminates by throwing an
   exception, storage has been obtained for the object, and a suitable deallocation function can be
   found, the deallocation function is called to free the storage": the guard of the pointer in symbol
   (of type t), declared before the full-expression, set in out to the pointer; its function void f(void **g) { T *p =
   *g; if (p) deallocation (p); } holds the node's deallocation call, lowered with the pointer bound.
   The new-expression clears the guard once the object is initialized. */
uint32_t c_lowering::allocation_guard(const semantic_node &n, uint32_t symbol,
                                      cc::ast_qualified_type t,
                                      owned_array<uint32_t> &out)
{
    if (!cc::ast_builder_exceptions_enabled(c) || !in_function || !n.first ||
        !temporaries_in_block)
        return 0;
    cc::ast_qualified_type vp = pointer_to(void_type), vpp = pointer_to(vp);
    cc::ast_qualified_type ft =
        cc::ast_builder_type_function(c, void_type, &vpp, 1, false);
    owned_buffer name;
    common::buffer_string_append(name.get(), ".Lcxx_unwind");
    if (!unwind_functions.empty())
        common::buffer_format_append(
            name.get(), ".%u", static_cast<unsigned>(unwind_functions.size()));
    uint32_t f =
        cc::ast_builder_symbol(c, cc::AST_SYMBOL_FUNCTION, name.data(),
                               name.size(), ft, cc::AST_STORAGE_STATIC, 0, 0);
    cc::ast_builder_toplevel(c, f);
    uint32_t g = c_local(c, vpp);
    cc::ast_builder_symbol_flags_add(c, g, cc::AST_SYMBOL_FLAG_PARAMETER);
    uint32_t p = c_local(c, t);
    owned_array<uint32_t> items;
    items.append(c_declare(c, p,
                           cast(dereference(c_variable(c, g, vpp), vp), t,
                                cc::AST_CAST_POINTER_TO_POINTER)));
    uint32_t count = count_symbol;
    if (n.d && n.value) {
        /* [abi:array-cookies]: the elements' count, "stored immediately
           before the first element", here at the start of the storage */
        cc::ast_qualified_type size =
            cc::ast_builder_type_basic(cc::AST_TYPE_UNSIGNED_LONG);
        count = c_local(c, size);
        uint32_t stored =
            dereference(cast(c_variable(c, p, t), pointer_to(size),
                             cc::AST_CAST_POINTER_TO_POINTER),
                        size);
        items.append(c_declare(c, count));
        items.append(if_statement(
            truth(c_variable(c, p, t)),
            c_statement(c, assign(size, c_variable(c, count, size), stored)),
            0));
    }
    uint32_t call = 0;
    {
        allocation bound(*this, p, t, count);
        call = expression(n.first);
    }
    if (!call)
        return 0;
    items.append(
        if_statement(truth(c_variable(c, p, t)), c_statement(c, call), 0));
    uint32_t body = block(items);
    struct cc::node &b = cc::ast_builder_ast(c)->nodes[body];
    b.a = cc::ast_builder_list(c, &g, 1);
    b.aux = 1;
    cc::ast_builder_symbol_body(c, f, body);
    cc::ast_builder_symbol_flags_add(c, f, cc::AST_SYMBOL_FLAG_DEFINED);
    unwind_destructors.append(entity_index());
    unwind_functions.append(f);
    unwind_with_vtt.append(0);
    unwind_counts.append(0);
    /* (declared before the full-expression, as a temporary's: a cleanup variable inside a statement
       expression is no landing pad) */
    uint32_t guard = c_local(c, vp);
    cc::ast_builder_symbol_cleanup(c, guard, f);
    temporaries.append(
        c_declare(c, guard,
                  cast(cc::ast_builder_integer(
                           c, cc::ast_builder_type_basic(cc::AST_TYPE_LONG), 0),
                       vp, cc::AST_CAST_INTEGER_TO_POINTER)));
    out.append(c_statement(c, assign(vp, c_variable(c, guard, vp),
                                     cast(c_variable(c, symbol, t), vp,
                                          cc::AST_CAST_POINTER_TO_POINTER))));
    return guard;
}

uint32_t c_lowering::guard_set(uint32_t guard, uint32_t temporary,
                               cc::ast_qualified_type t)
{
    cc::ast_qualified_type vp = pointer_to(void_type);
    return assign(vp, c_variable(c, guard, vp),
                  cast(address_of(c_variable(c, temporary, t), pointer_to(t)),
                       vp, cc::AST_CAST_POINTER_TO_POINTER));
}

uint32_t c_lowering::guard_clear(uint32_t guard)
{
    cc::ast_qualified_type vp = pointer_to(void_type);
    return assign(vp, c_variable(c, guard, vp),
                  cast(cc::ast_builder_integer(
                           c, cc::ast_builder_type_basic(cc::AST_TYPE_LONG), 0),
                       vp, cc::AST_CAST_INTEGER_TO_POINTER));
}

} // namespace cplusplus::lowering
