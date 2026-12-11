/* exceptions.cpp: throw-expressions, try-blocks and handlers, the destruction of objects when an exception unwinds (lower-internal.h; doc/PLAN-vir-eh.md E8) */
#include <array>
#include "lower-internal.h"
#include "frontend/cplusplus/print.h"

namespace cplusplus::lowering
{

/*
 * [except.throw]/3, [abi:eh-2.4.3]: ({ T *p = (T *)__cxa_allocate_exception(sizeof (T)); the initialization
 * of *p; __cxa_throw(p, &_ZTI<T>, the destructor or null); }).  /4: without an operand,
 * __cxa_rethrow().
 */
uint32_t CLowering::throw_expression(const SemanticNode &n)
{
    auto throw_exception_node = n.as<SemanticNode::Kind::ThrowException>();
    if (!in_function || !cc::ast_builder_exceptions_enabled(c))
        return fail("a throw-expression without exceptions", n.at);
    cc::AstQualifiedType vp = pointer_to(void_type);
    if (!throw_exception_node.initialization())
        return runtime_call(cxa_rethrow, "__cxa_rethrow", void_type, nullptr,
                            nullptr, 0);
    QualifiedType object = throw_exception_node.thrown();
    cc::AstQualifiedType t = type(object, n.at), pointer = pointer_to(t);
    cc::AstQualifiedType size_type =
        cc::ast_builder_type_basic(cc::AstTypeLong);
    uint32_t info = typeinfo_address(object.unqualified(), n.at);
    if (!info)
        return 0;
    OwnedArray<uint32_t> items;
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
                  cast(memory, pointer, cc::AstCastPointerToPointer))));
    {
        Allocation bound(*this, p, pointer, count_symbol);
        uint32_t done = initialize_into(
            p, object, t, throw_exception_node.initialization(), true);
        if (!done)
            return 0;
        items.append(c_statement(c, done));
    }
    cc::AstQualifiedType dt =
        cc::ast_builder_type_function(c, void_type, &vp, 1, false);
    QualifiedType element;
    EntityIndex destructor = element_destructor(object, element);
    uint32_t function = cast(cc::ast_builder_integer(c, size_type, 0),
                             pointer_to(dt), cc::AstCastIntegerToPointer);
    if (destructor) {
        uint32_t d = special_callee(destructor, n.at);
        if (!d)
            return 0;
        cc::ast_builder_symbol_flags_add(c, d, cc::AstSymbolFlagAddressTaken);
        cc::AstQualifiedType f = entity_type(destructor, n.at);
        function = cast(make(cc::AstNodeVariable, f, d, 0, 0, 0, 0),
                        pointer_to(f), cc::AstCastFunctionDecay);
    }
    std::array<cc::AstQualifiedType, 3> parameters = {vp, vp, pointer_to(dt)};
    std::array<uint32_t, 3> arguments = {
        cast(c_variable(c, p, pointer), vp, cc::AstCastPointerToPointer), info,
        function};
    uint32_t thrown = runtime_call(cxa_throw, "__cxa_throw", void_type,
                                   parameters.data(), arguments.data(), 3);
    if (!thrown)
        return 0;
    items.append(c_statement(c, thrown));
    return statement_expression(void_type, block(items));
}

/* [except.handle]/10: the exception object a handler's variable is initialized from: *(T *)p, p what
   __cxa_begin_catch returned; a pointer is that value itself ([abi:eh-2.5.1]), so *(T *)&p */
uint32_t CLowering::exception_object(const SemanticNode &n)
{
    if (!exception_symbol)
        return fail("an exception object outside a handler", n.at);
    cc::AstQualifiedType vp = pointer_to(void_type), t = type(n.type, n.at);
    uint32_t held = c_variable(c, exception_symbol, vp);
    uint32_t pointer = held;
    if (record(n.type).kind == Type::Kind::Pointer)
        pointer = address_of(held, pointer_to(vp));
    return dereference(
        cast(pointer, pointer_to(t), cc::AstCastPointerToPointer), t);
}

/*
 * [except.pre], [except.handle]: the try-block's statement and handlers as ast_builder_try builds them.  A
 * handler runs ex = __cxa_begin_catch(exception) first; a cleanup variable calls __cxa_end_catch on every
 * way out of it, also when an exception unwinds out of it ([except.handle]/7: "the exception is destroyed
 * when the handler exits").  The handler's variable is made as any block variable is, from the exception
 * object; "catch (...)" has none.
 */
uint32_t CLowering::try_statement(const SemanticNode &n)
{
    if (!in_function || !cc::ast_builder_exceptions_enabled(c))
        return fail("a try-block without exceptions", n.at);
    uint32_t body = statement(n.as<SemanticNode::Kind::TryStatement>().block());
    if (!body)
        return 0;
    return guarded_by_handlers(body, n, false);
}

/* [except.handle]/14: "The currently handled exception is rethrown if control reaches the end of a
   handler of the function-try-block of a constructor or destructor" (rethrown) */
uint32_t CLowering::guarded_by_handlers(uint32_t body, const SemanticNode &n,
                                        bool rethrown)
{
    if (!in_function || !cc::ast_builder_exceptions_enabled(c))
        return fail("a try-block without exceptions", n.at);
    cc::AstQualifiedType vp = pointer_to(void_type);
    cc::AstQualifiedType byte = cc::ast_builder_type_basic(cc::AstTypeChar);
    uint32_t exception = c_local(c, vp);
    OwnedArray<cc::AstBuilderCatch> handlers;
    NodeList items = analysis.semantics.nodes(
        n.as<SemanticNode::Kind::TryStatement>().handlers_first());
    for (uint32_t i = 0;
         i < n.as<SemanticNode::Kind::TryStatement>().handlers_count(); i++) {
        const SemanticNode &h = node(items[i]);
        cc::AstBuilderCatch k = {};
        if (h.as<SemanticNode::Kind::Handler>().caught() != QualifiedType()) {
            k.type = typeinfo(
                h.as<SemanticNode::Kind::Handler>().caught().unqualified(),
                h.at);
            if (!k.type)
                return 0;
        }
        OwnedArray<uint32_t> out;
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
        if (h.as<SemanticNode::Kind::Handler>().declaration())
            declaration_items(
                node(h.as<SemanticNode::Kind::Handler>().declaration()), out);
        uint32_t inner = statement(h.as<SemanticNode::Kind::Handler>().block());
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
                               handlers.size());
}

/*
 * [except.spec]/5: "Whenever an exception is thrown and the search for a
 * handler encounters the outermost block of a function with a non-throwing
 * exception specification, the function std::terminate is invoked": the
 * body in a try block whose catch (...) calls it.
 */
uint32_t CLowering::terminating_body(uint32_t block_node, TokenIndex at)
{
    cc::ast_builder_exceptions_ready(c, true);
    cc::AstQualifiedType vp = pointer_to(void_type);
    uint32_t exception = c_local(c, vp);
    uint32_t argument = c_variable(c, exception, vp);
    uint32_t begun = runtime_call(cxa_begin_catch, "__cxa_begin_catch", vp, &vp,
                                  &argument, 1);
    uint32_t terminate = runtime_call(terminate_function, "_ZSt9terminatev",
                                      void_type, nullptr, nullptr, 0);
    if (!begun || !terminate)
        return fail("a call of std::terminate", at);
    std::array<uint32_t, 2> handled = {c_statement(c, begun),
                                       c_statement(c, terminate)};
    cc::AstBuilderCatch all = {};
    all.body = block(handled.data(), 2);
    uint32_t guarded = cc::ast_builder_try(c, block_node, exception, &all, 1);
    return block(&guarded, 1);
}

/*
 * C++14's [except.spec]/9: "Whenever an exception of type E is thrown and the search for a handler
 * encounters the outermost block of a function with an exception specification that does not allow
 * E, then, if the function definition has a dynamic-exception-specification, the function
 * std::unexpected() is called": as clang, the body in a try block whose one handler is a filter of
 * the types allowed (an LSDA filter: the search stops at the function only for a type it does not
 * allow, so one it allows that nothing catches terminates before any unwinding, [except.handle]/9),
 * entered with the exception the unwinder delivered and calling __cxa_call_unexpected with it.  The
 * run-time library calls std::unexpected() and checks what it throws against the same filter: an
 * exception allowed is thrown on, another is replaced by std::bad_exception when the specification
 * allows that (C++14 15.5.2 except.unexpected, paragraphs 2-3), else std::terminate().
 */
uint32_t CLowering::filter_type(const ExceptionSpecification &allowed,
                                uint32_t i, TokenIndex at)
{
    QualifiedType t =
        QualifiedType::make(analysis.exception_type(allowed, i), cv_none);
    /* ([except.handle]/3: a type T& matches as one of T) */
    const struct Type &r = record(t);
    if (r.kind == Type::Kind::LvalueReference ||
        r.kind == Type::Kind::RvalueReference)
        t = r.operand;
    return typeinfo(t.unqualified(), at);
}

uint32_t CLowering::unexpected_filter(uint32_t block_node,
                                      const ExceptionSpecification &allowed,
                                      TokenIndex at)
{
    cc::AstQualifiedType vp = pointer_to(void_type);
    OwnedArray<uint32_t> types;
    for (uint32_t i = 0; i < allowed.type_count; i++) {
        uint32_t info = filter_type(allowed, i, at);
        if (!info)
            return 0;
        types.append(info);
    }
    uint32_t exception = c_local(c, vp);
    uint32_t argument = c_variable(c, exception, vp);
    uint32_t unexpected =
        runtime_call(call_unexpected_function, "__cxa_call_unexpected",
                     void_type, &vp, &argument, 1);
    if (!unexpected)
        return fail("a call of __cxa_call_unexpected", at);
    cc::AstBuilderCatch filter = {};
    filter.type = cc::ast_builder_catch_filter(c, types.data(), types.size());
    if (!filter.type)
        return fail("a dynamic exception specification of over 64 types", at);
    uint32_t called = c_statement(c, unexpected);
    filter.body = block(&called, 1);
    uint32_t guarded =
        cc::ast_builder_try(c, block_node, exception, &filter, 1);
    return block(&guarded, 1);
}

/* [stmt.dcl]/3: "If the initialization exits by throwing an exception, the initialization is not
   complete, so it will be tried again": while unwinding, __cxa_guard_abort ([abi:once-ctor]) on the
   guard; the cleanup variable, which out declares holding the guard's address (the caller clears it once
   __cxa_guard_release ran) */
uint32_t CLowering::abort_guard(uint32_t guard_address,
                                OwnedArray<uint32_t> &out)
{
    cc::AstQualifiedType vp = pointer_to(void_type), vpp = pointer_to(vp);
    if (!guard_abort_cleanup) {
        cc::AstQualifiedType ft =
            cc::ast_builder_type_function(c, void_type, &vpp, 1, false);
        OwnedBuffer name;
        common::buffer_string_append(name.get(), ".Lcxx_guard_abort");
        uint32_t f =
            cc::ast_builder_symbol(c, cc::AstSymbolFunction, name.data(),
                                   name.size(), ft, cc::AstStorageStatic, 0, 0);
        cc::ast_builder_toplevel(c, f);
        uint32_t g = c_local(c, vpp);
        cc::ast_builder_symbol_flags_add(c, g, cc::AstSymbolFlagParameter);
        uint32_t argument = dereference(c_variable(c, g, vpp), vp);
        uint32_t call = runtime_call(guard_abort, "__cxa_guard_abort",
                                     void_type, &vp, &argument, 1);
        if (!call)
            return 0;
        uint32_t guarded =
            if_statement(truth(dereference(c_variable(c, g, vpp), vp)),
                         c_statement(c, call), 0);
        uint32_t body = block(&guarded, 1);
        struct cc::Node &b = cc::ast_builder_ast(c)->nodes[body];
        b.a = cc::ast_builder_list(c, &g, 1);
        b.aux = 1;
        cc::ast_builder_symbol_body(c, f, body);
        cc::ast_builder_symbol_flags_add(c, f, cc::AstSymbolFlagDefined);
        guard_abort_cleanup = f;
    }
    uint32_t held = c_local(c, vp);
    cc::ast_builder_symbol_cleanup(c, held, guard_abort_cleanup);
    out.append(c_declare(c, held,
                         cast(guard_address, vp, cc::AstCastPointerToPointer)));
    return held;
}

/* the function that destroys what a guard points to: void f(void **g) { if (*g) ~T(*g); }; with_vtt,
   *g points to the pair of the object and the sub-VTT its base object destructor takes */
uint32_t CLowering::unwind_function(EntityIndex destructor,
                                    QualifiedType object, TokenIndex at,
                                    bool with_vtt)
{
    QualifiedType element;
    element_destructor(object, element);
    uint64_t count = element_count(object, element);
    for (size_t i = 0; i < unwind_destructors.size(); i++)
        if (unwind_destructors[i] == destructor &&
            (unwind_with_vtt[i] != 0) == with_vtt && unwind_counts[i] == count)
            return unwind_functions[i];
    cc::AstQualifiedType vp = pointer_to(void_type), vpp = pointer_to(vp);
    cc::AstQualifiedType t = type(object, at), pointer = pointer_to(t);
    cc::AstQualifiedType ft =
        cc::ast_builder_type_function(c, void_type, &vpp, 1, false);
    OwnedBuffer name;
    common::buffer_string_append(name.get(), ".Lcxx_unwind");
    if (!unwind_functions.empty())
        print(name.get(), ".", static_cast<unsigned>(unwind_functions.size()));
    uint32_t f =
        cc::ast_builder_symbol(c, cc::AstSymbolFunction, name.data(),
                               name.size(), ft, cc::AstStorageStatic, 0, 0);
    cc::ast_builder_toplevel(c, f);
    unwind_function_nothrow(f, destructor);
    uint32_t g = c_local(c, vpp);
    cc::ast_builder_symbol_flags_add(c, g, cc::AstSymbolFlagParameter);
    uint32_t held = dereference(c_variable(c, g, vpp), vp);
    uint32_t self = held, vtt = 0;
    if (with_vtt) {
        uint32_t pair = cast(held, vpp, cc::AstCastPointerToPointer);
        self = dereference(pair, vp);
        uint32_t second = dereference(c_variable(c, g, vpp), vp);
        uint32_t table =
            make(cc::AstNodeIndex, vp,
                 cast(second, vpp, cc::AstCastPointerToPointer),
                 to_ptrdiff(cc::ast_builder_integer(
                     c, cc::ast_builder_type_basic(cc::AstTypeInt), 1)),
                 0, 0, cc::AstNodeFlagLvalue);
        vtt = cast(table, vpp, cc::AstCastPointerToPointer);
    }
    uint32_t destroyed = 0;
    if (count) {
        /* [class.dtor]/13: an array's elements, last first */
        cc::AstQualifiedType index_type =
            cc::ast_builder_type_basic(cc::AstTypeLong);
        cc::AstQualifiedType et = type(element, at), ep = pointer_to(et);
        uint32_t i = c_local(c, index_type);
        uint32_t one = make(
            cc::AstNodeIndex, et, cast(self, ep, cc::AstCastPointerToPointer),
            c_variable(c, i, index_type), 0, 0, cc::AstNodeFlagLvalue);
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
            destructor, cast(self, pointer, cc::AstCastPointerToPointer), {},
            at, vtt);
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
uint32_t CLowering::cleanup_body(uint32_t f, uint32_t g, uint32_t statement)
{
    cc::AstQualifiedType vp = pointer_to(void_type), vpp = pointer_to(vp);
    uint32_t guarded = if_statement(
        truth(dereference(c_variable(c, g, vpp), vp)), statement, 0);
    uint32_t body = block(&guarded, 1);
    struct cc::Node &b = cc::ast_builder_ast(c)->nodes[body];
    b.a = cc::ast_builder_list(c, &g, 1);
    b.aux = 1;
    cc::ast_builder_symbol_body(c, f, body);
    cc::ast_builder_symbol_flags_add(c, f, cc::AstSymbolFlagDefined);
    return f;
}

/* void f(void **g): *g is the pair {first element, elements built}, which
   are destroyed last first */
uint32_t CLowering::partial_unwind_function(EntityIndex destructor,
                                            QualifiedType element,
                                            TokenIndex at)
{
    for (size_t i = 0; i < unwind_destructors.size(); i++)
        if (unwind_destructors[i] == destructor &&
            unwind_counts[i] == counted_at_run_time)
            return unwind_functions[i];
    cc::AstQualifiedType vp = pointer_to(void_type), vpp = pointer_to(vp);
    cc::AstQualifiedType et = type(element, at), ep = pointer_to(et);
    cc::AstQualifiedType index_type =
        cc::ast_builder_type_basic(cc::AstTypeLong);
    cc::AstQualifiedType ft =
        cc::ast_builder_type_function(c, void_type, &vpp, 1, false);
    OwnedBuffer name;
    common::buffer_string_append(name.get(), ".Lcxx_unwind");
    if (!unwind_functions.empty())
        print(name.get(), ".", static_cast<unsigned>(unwind_functions.size()));
    uint32_t f =
        cc::ast_builder_symbol(c, cc::AstSymbolFunction, name.data(),
                               name.size(), ft, cc::AstStorageStatic, 0, 0);
    cc::ast_builder_toplevel(c, f);
    unwind_function_nothrow(f, destructor);
    uint32_t g = c_local(c, vpp);
    cc::ast_builder_symbol_flags_add(c, g, cc::AstSymbolFlagParameter);
    auto member = [&](int index) {
        uint32_t pair = cast(dereference(c_variable(c, g, vpp), vp), vpp,
                             cc::AstCastPointerToPointer);
        uint32_t offset = cc::ast_builder_integer(c, index_type, index);
        return make(cc::AstNodeIndex, vp, pair, offset, 0, 0,
                    cc::AstNodeFlagLvalue);
    };
    uint32_t i = c_local(c, index_type);
    uint32_t one = make(
        cc::AstNodeIndex, et, cast(member(0), ep, cc::AstCastPointerToPointer),
        c_variable(c, i, index_type), 0, 0, cc::AstNodeFlagLvalue);
    uint32_t call = special_call(destructor, address_of(one, ep), {}, at);
    if (!call)
        return 0;
    uint32_t items[2] = {
        c_declare(c, i),
        counted_loop(i, index_type,
                     cast(member(1), index_type, cc::AstCastPointerToInteger),
                     true, c_statement(c, call))};
    cleanup_body(f, g, block(items, 2));
    unwind_destructors.append(destructor);
    unwind_functions.append(f);
    unwind_with_vtt.append(0);
    unwind_counts.append(counted_at_run_time);
    return f;
}

CLowering::PartialArray
CLowering::partial_array_cleanup(QualifiedType element, TokenIndex at,
                                 OwnedArray<uint32_t> &declarations)
{
    PartialArray p;
    QualifiedType object;
    EntityIndex destructor = element_destructor(element, object);
    if (!destructor || !cc::ast_builder_exceptions_enabled(c) || !in_function)
        return p;
    uint32_t f = partial_unwind_function(destructor, object, at);
    if (!f)
        return p;
    cc::AstQualifiedType vp = pointer_to(void_type);
    p.array = cc::ast_builder_type_array(c, vp, 2, true);
    p.pair = c_local(c, p.array);
    declarations.append(c_declare(c, p.pair));
    p.guard = c_local(c, vp);
    cc::ast_builder_symbol_cleanup(c, p.guard, f);
    declarations.append(
        c_declare(c, p.guard,
                  cast(cc::ast_builder_integer(
                           c, cc::ast_builder_type_basic(cc::AstTypeLong), 0),
                       vp, cc::AstCastIntegerToPointer)));
    return p;
}

uint32_t CLowering::partial_array_set(const PartialArray &p, uint32_t first,
                                      uint32_t count)
{
    cc::AstQualifiedType vp = pointer_to(void_type);
    uint32_t set_first =
        assign(vp, dereference(element_address(p.pair, p.array, 0), vp),
               cast(first, vp, cc::AstCastPointerToPointer));
    uint32_t set_count =
        assign(vp, dereference(element_address(p.pair, p.array, 1), vp),
               cast(count, vp, cc::AstCastIntegerToPointer));
    uint32_t armed = assign(vp, c_variable(c, p.guard, vp),
                            cast(element_address(p.pair, p.array, 0), vp,
                                 cc::AstCastPointerToPointer));
    return comma(vp, comma(vp, set_first, set_count), armed);
}

/* [except.ctor]/1: "As control passes from the point where an exception is thrown to a handler, destructors
   are invoked for all automatic objects constructed since the try block was entered": the guard of the
   object in symbol s, declared (with the address as its value) in out after the object's construction */
uint32_t CLowering::guard_object(uint32_t s, QualifiedType object,
                                 EntityIndex destructor, TokenIndex at,
                                 OwnedArray<uint32_t> &out)
{
    return guard_subobject(c_variable(c, s, type(object, at)), object,
                           destructor, at, out);
}

/* the guard of the object the glvalue names, declared (with the address as its value) in out after the
   object's construction */
uint32_t CLowering::guard_subobject(uint32_t lvalue, QualifiedType object,
                                    EntityIndex destructor, TokenIndex at,
                                    OwnedArray<uint32_t> &out)
{
    if (!cc::ast_builder_exceptions_enabled(c) || !in_function)
        return 0;
    uint32_t f = unwind_function(destructor, object, at);
    if (!f)
        return 0;
    cc::AstQualifiedType vp = pointer_to(void_type), t = type(object, at);
    uint32_t address = cast(address_of(lvalue, pointer_to(t)), vp,
                            cc::AstCastPointerToPointer);
    uint32_t guard = c_local(c, vp);
    cc::ast_builder_symbol_cleanup(c, guard, f);
    out.append(c_declare(c, guard, address));
    return guard;
}

/* [except.ctor]/3 for a base class subobject with virtual bases: its base object destructor takes the
   sub-VTT the constructor gave its constructor ([abi:vtable-ctor-vtt]) */
uint32_t CLowering::guard_base_with_vtt(uint32_t lvalue, QualifiedType object,
                                        EntityIndex destructor, uint32_t vtt,
                                        TokenIndex at,
                                        OwnedArray<uint32_t> &out)
{
    if (!cc::ast_builder_exceptions_enabled(c) || !in_function)
        return 0;
    uint32_t f = unwind_function(destructor, object, at, true);
    if (!f)
        return 0;
    cc::AstQualifiedType vp = pointer_to(void_type);
    cc::AstQualifiedType t = type(object, at);
    cc::AstQualifiedType array = cc::ast_builder_type_array(c, vp, 2, true);
    uint32_t pair = c_local(c, array);
    out.append(c_declare(c, pair));
    std::array<uint32_t, 2> values = {
        cast(address_of(lvalue, pointer_to(t)), vp,
             cc::AstCastPointerToPointer),
        cast(vtt, vp, cc::AstCastPointerToPointer)};
    for (uint32_t i = 0; i < 2; i++)
        out.append(c_statement(
            c, assign(vp, dereference(element_address(pair, array, i), vp),
                      values[i])));
    uint32_t guard = c_local(c, vp);
    cc::ast_builder_symbol_cleanup(c, guard, f);
    out.append(c_declare(c, guard,
                         cast(element_address(pair, array, 0), vp,
                              cc::AstCastPointerToPointer)));
    return guard;
}

/* the statements of a block of semantic statements, or the one statement */
namespace
{
struct Statements {
    NodeList list;
    SemanticIndex single;
    uint32_t size() const
    {
        if (single)
            return 1;
        return list.size();
    }
    SemanticIndex operator[](size_t i) const
    {
        if (single)
            return single;
        return list[i];
    }
};
} // namespace

static Statements statements_of(const SemanticAnalysis &analysis,
                                SemanticIndex statement)
{
    const SemanticNode &group = analysis.semantics[statement];
    if (group.kind == SemanticNode::Kind::Block ||
        group.kind == SemanticNode::Kind::Declarations)
        return {.list = analysis.semantics.nodes(group.list_first())};
    return {.single = statement};
}

/* [except.ctor]/3: "If the compound-statement of the function-body of a constructor exits via an exception,
   ... the destructors for the fully constructed base classes and non-variant members ... are invoked"; the
   statements of block ([class.base.init]), a guard after each one that constructs a class-type base or
   member with a destructor.  A member array a loop constructs has one guard for the elements built so
   far, and then for all of them. */
uint32_t CLowering::member_initializations(SemanticIndex initializations,
                                           OwnedArray<uint32_t> &out)
{
    uint32_t guarded = 0;
    Statements items = statements_of(analysis, initializations);
    uint32_t count = items.size();
    for (uint32_t i = 0; i < count; i++) {
        const SemanticNode &s = node(items[i]);
        PartialArray elements;
        if (s.kind == SemanticNode::Kind::ArrayLoop &&
            !s.as<SemanticNode::Kind::ArrayLoop>().backwards()) {
            const SemanticNode &each =
                node(s.as<SemanticNode::Kind::ArrayLoop>().substatement());
            if (each.kind == SemanticNode::Kind::ExpressionStatement &&
                each.as<SemanticNode::Kind::ExpressionStatement>()
                    .expression() &&
                node(each.as<SemanticNode::Kind::ExpressionStatement>()
                         .expression())
                        .kind == SemanticNode::Kind::Construct &&
                node(each.as<SemanticNode::Kind::ExpressionStatement>()
                         .expression())
                    .as<SemanticNode::Kind::Construct>()
                    .object())
                elements = partial_array_cleanup(
                    node(each.as<SemanticNode::Kind::ExpressionStatement>()
                             .expression())
                        .type,
                    node(each.as<SemanticNode::Kind::ExpressionStatement>()
                             .expression())
                        .at,
                    out);
        }
        member_array = elements;
        uint32_t lowered = statement(items[i]);
        member_array = PartialArray();
        if (failure.what)
            return 0;
        out.append(lowered);
        if (elements.guard) {
            cc::AstQualifiedType vp = pointer_to(void_type);
            uint32_t all = cc::ast_builder_integer(
                c, cc::ast_builder_type_basic(cc::AstTypeLong),
                static_cast<int64_t>(s.value));
            out.append(c_statement(
                c, assign(vp,
                          dereference(
                              element_address(elements.pair, elements.array, 1),
                              vp),
                          cast(all, vp, cc::AstCastIntegerToPointer))));
            ScopeRecord r;
            r.kind = ScopeRecord::Kind::Constructed;
            r.guard = elements.guard;
            live.append(r);
            guarded++;
            continue;
        }
        if (s.kind != SemanticNode::Kind::ExpressionStatement ||
            !s.as<SemanticNode::Kind::ExpressionStatement>().expression() ||
            (s.as<SemanticNode::Kind::ExpressionStatement>().variant() ==
                 SemanticAnalysis::complete_object_only &&
             structor_variant == 2) ||
            (s.as<SemanticNode::Kind::ExpressionStatement>().variant() !=
                 SemanticAnalysis::complete_object_only &&
             structor_variant == 3))
            continue;
        const SemanticNode &x =
            node(s.as<SemanticNode::Kind::ExpressionStatement>().expression());
        /* a constructor's call on the subobject, or a member's store of
           its initialization (subobject_store) */
        if (!(x.kind == SemanticNode::Kind::Construct &&
              x.as<SemanticNode::Kind::Construct>().object()) &&
            !(x.kind == SemanticNode::Kind::Assignment &&
              x.as<SemanticNode::Kind::Assignment>().member_store()))
            continue;
        QualifiedType object;
        EntityIndex destructor = element_destructor(x.type, object);
        if (!destructor)
            continue;
        uint32_t lvalue = expression(x.children()[0]);
        if (!lvalue)
            return 0;
        /* (a base with virtual bases is destroyed by its base object
           destructor; a member is a complete object) */
        uint32_t vtt = subobject_vtt(x.children()[0], x.at);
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
        ScopeRecord r;
        r.kind = ScopeRecord::Kind::Constructed;
        r.guard = guard;
        live.append(r);
        guarded++;
    }
    return guarded;
}

/* [except.ctor]/3: "If the initialization or destruction of an object other than by delegating constructor
   is terminated by an exception, the destructor is invoked for each of the object's direct subobjects
   and, for a complete object, virtual base class subobjects, whose initialization has completed and whose
   destructor has not yet begun execution": a destructor's guard of each subobject the destructions
   (the function_body's c, in the order of destruction) destroy, declared in out in the order of
   construction (destruction_guards) */
void CLowering::guard_subobjects(SemanticIndex subobjects,
                                 OwnedArray<uint32_t> &out)
{
    if (!cc::ast_builder_exceptions_enabled(c) || !in_function)
        return;
    Statements items = statements_of(analysis, subobjects);
    for (size_t i = 0; i < items.size(); i++)
        destruction_guards.append(0);
    for (size_t i = items.size(); i-- > 0;) {
        const SemanticNode &s = node(items[i]);
        if (s.kind == SemanticNode::Kind::ArrayLoop) {
            /* a member array's elements (no virtual base) */
            SemanticIndex array = destroyed_array(items[i]);
            if (!array)
                continue;
            QualifiedType object = node(array).type, element;
            EntityIndex destructor = element_destructor(object, element);
            if (!destructor)
                continue;
            uint32_t lvalue = expression(array);
            if (!lvalue)
                return;
            destruction_guards[i] = guard_subobject(lvalue, object, destructor,
                                                    node(array).at, out);
            continue;
        }
        if (s.kind != SemanticNode::Kind::ExpressionStatement ||
            !s.as<SemanticNode::Kind::ExpressionStatement>().expression() ||
            (s.as<SemanticNode::Kind::ExpressionStatement>().variant() ==
                 SemanticAnalysis::complete_object_only &&
             structor_variant == 2) ||
            (s.as<SemanticNode::Kind::ExpressionStatement>().variant() !=
                 SemanticAnalysis::complete_object_only &&
             structor_variant == 3))
            continue;
        const SemanticNode &x =
            node(s.as<SemanticNode::Kind::ExpressionStatement>().expression());
        if (x.kind != SemanticNode::Kind::Destroy ||
            !x.as<SemanticNode::Kind::Destroy>().object())
            continue;
        QualifiedType object =
                          node(x.as<SemanticNode::Kind::Destroy>().object())
                              .type,
                      element;
        EntityIndex destructor = element_destructor(object, element);
        if (!destructor)
            continue;
        uint32_t lvalue =
            expression(x.as<SemanticNode::Kind::Destroy>().object());
        if (!lvalue)
            return;
        uint32_t vtt =
            subobject_vtt(x.as<SemanticNode::Kind::Destroy>().object(), x.at);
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
uint32_t CLowering::subobject_destructions(SemanticIndex subobjects)
{
    if (destruction_guards.empty())
        return statement(subobjects);
    Statements items = statements_of(analysis, subobjects);
    OwnedArray<uint32_t> out;
    for (size_t i = 0; i < items.size(); i++) {
        bool guarded = i < destruction_guards.size() && destruction_guards[i];
        if (guarded)
            out.append(c_statement(c, guard_clear(destruction_guards[i])));
        uint32_t lowered = 0;
        if (guarded)
            lowered = member_array_destruction(items[i]);
        if (failure.what)
            return 0;
        if (!lowered)
            lowered = statement(items[i]);
        if (!lowered)
            return 0;
        out.append(lowered);
    }
    return block(out);
}

/* [except.ctor]/3 for a member array whose destruction has begun: "the destructor is invoked for each of
   the object's direct subobjects ... whose initialization has completed and whose destructor has not yet
   begun execution", an element of the array as much as the array ([intro.object]/2): its elements, last
   first ([class.dtor]/13), each with a guard of the elements before it (a pair, the first element and
   how many are left, as for an array part way through its initialization).  0: s is not the
   destruction of an array */
SemanticIndex CLowering::destroyed_array(SemanticIndex s) const
{
    const SemanticNode &d = node(s);
    if (d.kind == SemanticNode::Kind::ArrayLoop &&
        d.as<SemanticNode::Kind::ArrayLoop>().substatement()) {
        /* an array_loop of the elements' destructions: destroy (a[i]) */
        const SemanticNode &each =
            node(d.as<SemanticNode::Kind::ArrayLoop>().substatement());
        if (each.kind != SemanticNode::Kind::ExpressionStatement ||
            !each.as<SemanticNode::Kind::ExpressionStatement>().expression() ||
            node(
                each.as<SemanticNode::Kind::ExpressionStatement>().expression())
                    .kind != SemanticNode::Kind::Destroy ||
            !node(each.as<SemanticNode::Kind::ExpressionStatement>()
                      .expression())
                 .as<SemanticNode::Kind::Destroy>()
                 .object())
            return {};
        const SemanticNode &element = node(
            node(
                each.as<SemanticNode::Kind::ExpressionStatement>().expression())
                .children()[0]);
        if (element.kind != SemanticNode::Kind::Subscript ||
            !element.as<SemanticNode::Kind::Subscript>().base())
            return {};
        SemanticIndex decayed =
            element.as<SemanticNode::Kind::Subscript>().base();
        if (node(decayed).kind != SemanticNode::Kind::Conversion ||
            !node(decayed).as<SemanticNode::Kind::Conversion>().operand())
            return {};
        SemanticIndex array =
            node(decayed).as<SemanticNode::Kind::Conversion>().operand();
        if (record(node(array).type).kind != Type::Kind::Array)
            return {};
        return array;
    }
    if (d.kind != SemanticNode::Kind::ExpressionStatement ||
        !d.as<SemanticNode::Kind::ExpressionStatement>().expression() ||
        node(d.as<SemanticNode::Kind::ExpressionStatement>().expression())
                .kind != SemanticNode::Kind::Destroy ||
        !node(d.as<SemanticNode::Kind::ExpressionStatement>().expression())
             .as<SemanticNode::Kind::Destroy>()
             .object())
        return {};
    SemanticIndex array =
        node(d.as<SemanticNode::Kind::ExpressionStatement>().expression())
            .as<SemanticNode::Kind::Destroy>()
            .object();
    if (record(node(array).type).kind != Type::Kind::Array)
        return {};
    return array;
}

uint32_t CLowering::member_array_destruction(SemanticIndex s)
{
    SemanticIndex array = destroyed_array(s);
    if (!array)
        return 0;
    const SemanticNode &x = node(array);
    QualifiedType element;
    if (!element_destructor(x.type, element) || !element_count(x.type, element))
        return 0;
    uint32_t lvalue = expression(array);
    if (!lvalue)
        return 0;
    return guarded_array_destruction(lvalue, x.type, x.at);
}

/* the unwind function f of a non-throwing destructor ([except.spec]/8) throws nothing either: its calls
   in a landing pad need no terminate pad, as clang's of the destructor (nounwind) */
void CLowering::unwind_function_nothrow(uint32_t f, EntityIndex destructor)
{
    if (record(analysis.entity_table[destructor].type).non_throwing)
        cc::ast_builder_symbol_flags_add(c, f, cc::AstSymbolFlagNothrow);
}

/* whether the destructor of object (of its elements, for an array) may throw ([except.spec]/8: a
   destructor without a noexcept-specifier is non-throwing unless a subobject's is not) */
bool CLowering::destructor_may_throw(QualifiedType object) const
{
    QualifiedType element;
    EntityIndex destructor = element_destructor(object, element);
    if (!destructor)
        return false;
    return !record(analysis.entity_table[destructor].type).non_throwing;
}

/* [except.ctor]/2-3, [class.dtor]/13: the destruction of the array lvalue of type object, last element
   first, each with a guard of the elements before it, so that an element's destructor that throws
   leaves none of the others alive.  0: no guard here (then nothing was lowered: lvalue is unused) */
uint32_t CLowering::guarded_array_destruction(uint32_t lvalue,
                                              QualifiedType object,
                                              TokenIndex at)
{
    QualifiedType element;
    EntityIndex destructor = element_destructor(object, element);
    uint64_t count = element_count(object, element);
    if (!destructor || !count)
        return 0;
    OwnedArray<uint32_t> items;
    PartialArray partial = partial_array_cleanup(element, at, items);
    if (!partial.guard)
        return 0;
    cc::AstQualifiedType t = type(object, at), et = type(element, at),
                         ep = pointer_to(et);
    cc::AstQualifiedType index_type =
        cc::ast_builder_type_basic(cc::AstTypeLong);
    uint32_t first = c_local(c, ep);
    items.append(c_declare(c, first,
                           cast(address_of(lvalue, pointer_to(t)), ep,
                                cc::AstCastPointerToPointer)));
    uint32_t i = c_local(c, index_type);
    items.append(c_declare(c, i));
    uint32_t one =
        make(cc::AstNodeIndex, et, c_variable(c, first, ep),
             c_variable(c, i, index_type), 0, 0, cc::AstNodeFlagLvalue);
    uint32_t call = special_call(destructor, address_of(one, ep), {}, at);
    if (!call)
        return 0;
    std::array<uint32_t, 2> body = {
        c_statement(c, partial_array_set(partial, c_variable(c, first, ep),
                                         c_variable(c, i, index_type))),
        c_statement(c, call)};
    items.append(counted_loop(
        i, index_type,
        cc::ast_builder_integer(c, index_type, static_cast<int64_t>(count)),
        true, block(body.data(), 2)));
    items.append(c_statement(c, guard_clear(partial.guard)));
    return block(items);
}

/* [except.ctor]/1 for a temporary of a full-expression: its guard, declared before the
   full-expression (null: nothing to destroy while unwinding), set by guard_set once the
   temporary is constructed and cleared by guard_clear before the lowering destroys it
   ([class.temporary]/4: "destroyed as the last step in evaluating the full-expression") */
uint32_t CLowering::guard_temporary(QualifiedType object,
                                    EntityIndex destructor, TokenIndex at)
{
    if (!cc::ast_builder_exceptions_enabled(c) || !in_function ||
        !temporaries_in_block)
        return 0;
    uint32_t f = unwind_function(destructor, object, at);
    if (!f)
        return 0;
    cc::AstQualifiedType vp = pointer_to(void_type);
    uint32_t guard = c_local(c, vp);
    cc::ast_builder_symbol_cleanup(c, guard, f);
    temporaries.append(
        c_declare(c, guard,
                  cast(cc::ast_builder_integer(
                           c, cc::ast_builder_type_basic(cc::AstTypeLong), 0),
                       vp, cc::AstCastIntegerToPointer)));
    return guard;
}

/* [expr.new]/28: "If a placement deallocation function is called, it is passed the same additional
   arguments as were passed to the placement allocation function": the allocation call's arguments
   after the size, each evaluated once into a record declared before the full-expression (a glvalue's
   address, a class prvalue's temporary's address, another prvalue's value), the call and the deallocation then reading them there */
bool CLowering::placement_arguments_save(const SemanticNode &n,
                                         cc::AstQualifiedType t,
                                         OwnedArray<uint32_t> &out)
{
    static const auto names = std::to_array<const char *const>(
        {"p", "a1", "a2", "a3", "a4", "a5", "a6", "a7", "a8", "a9", "a10",
         "a11", "a12", "a13", "a14", "a15"});
    saved_arguments.clear();
    saved_types.clear();
    saved_addresses.clear();
    saved_guards.clear();
    if (!cc::ast_builder_exceptions_enabled(c) || !in_function ||
        !n.as<SemanticNode::Kind::NewObject>().deallocation() ||
        !n.as<SemanticNode::Kind::NewObject>().initialization() ||
        !temporaries_in_block ||
        node(n.as<SemanticNode::Kind::NewObject>().allocation()).kind !=
            SemanticNode::Kind::Call)
        return true;
    NodeList passed = analysis.semantics.nodes(
        node(n.as<SemanticNode::Kind::NewObject>().allocation())
            .as<SemanticNode::Kind::Call>()
            .arguments_first());
    if (passed.size() <= 1)
        return true;
    if (passed.size() > sizeof names / sizeof names[0]) {
        fail("a placement new-expression of over 15 placement arguments", n.at);
        return false;
    }
    OwnedArray<uint32_t> values;
    OwnedArray<cc::AstQualifiedType> fields;
    OwnedArray<const char *> field_names;
    OwnedArray<size_t> lengths;
    OwnedArray<uint32_t> aligned;
    OwnedArray<uint8_t> packed;
    OwnedArray<int32_t> widths;
    fields.append(t);
    for (size_t i = 1; i < passed.size(); i++) {
        SemanticIndex kept = analysis.placement_argument_saved(passed[i]);
        bool address = is_glvalue(node(kept));
        uint32_t v = 0;
        size_t guarded = handed_guards.size();
        if (address) {
            v = object(kept);
        } else if (passed_indirectly(node(kept).type)) {
            /* [expr.new]/28 "the same additional arguments": a class prvalue passed by address
               ([abi:calls]) is the temporary both calls see, destroyed at the end of the
               full-expression ([class.temporary]/4), as clang */
            v = temporary_object(kept);
            address = true;
        } else if (nontrivial_object(node(kept).type)) {
            /* [impl.clang] trivial_abi: a class passed in registers whose copy or destruction is
               not trivial is built once and its bits handed to both calls, each callee destroying
               its parameter, as clang (the caller destroys nothing) */
            v = class_argument(kept, node(kept).type, node(kept).at);
        } else {
            v = expression(kept);
        }
        if (!v)
            return false;
        uint32_t guard = 0;
        if (handed_guards.size() > guarded) {
            guard = handed_guards[guarded];
            handed_guards.resize(guarded);
        }
        saved_guards.append(guard);
        cc::AstQualifiedType vt = type_of(v);
        saved_types.append(vt);
        if (address) {
            v = address_of(v, pointer_to(vt));
            vt = pointer_to(vt);
        }
        saved_addresses.append(static_cast<uint8_t>(address));
        values.append(v);
        fields.append(vt);
    }
    for (size_t i = 0; i < fields.size(); i++) {
        field_names.append(names[i]);
        lengths.append(strlen(names[i]));
        aligned.append(0);
        packed.append(0);
        widths.append(-1);
    }
    saved_frame_type = cc::ast_builder_type_record(c, "", 0, false);
    cc::ast_builder_type_record_complete(
        c, saved_frame_type, fields.data(), field_names.data(), lengths.data(),
        aligned.data(), packed.data(), widths.data(), fields.size());
    saved_frame = c_local(c, saved_frame_type);
    temporaries.append(c_declare(c, saved_frame));
    for (size_t i = 0; i < values.size(); i++)
        out.append(c_statement(
            c, assign(fields[i + 1],
                      cc::ast_builder_member(
                          c, c_variable(c, saved_frame, saved_frame_type),
                          static_cast<uint32_t>(i + 1), fields[i + 1]),
                      values[i])));
    for (size_t i = 1; i < passed.size(); i++)
        saved_arguments.append(analysis.placement_argument_saved(passed[i]));
    return true;
}

uint32_t CLowering::saved_argument(size_t i)
{
    uint32_t frame = 0;
    if (saved_frame_pointer)
        frame = dereference(
            c_variable(c, saved_frame_pointer, pointer_to(saved_frame_type)),
            saved_frame_type);
    else
        frame = c_variable(c, saved_frame, saved_frame_type);
    cc::AstQualifiedType vt = saved_types[i];
    if (!saved_addresses[i])
        return cc::ast_builder_member(c, frame, static_cast<uint32_t>(i + 1),
                                      vt);
    return dereference(cc::ast_builder_member(c, frame,
                                              static_cast<uint32_t>(i + 1),
                                              pointer_to(vt)),
                       vt);
}

/* [expr.new]/25: "If any part of the object initialization described above terminates by throwing an
   exception, storage has been obtained for the object, and a suitable deallocation function can be
   found, the deallocation function is called to free the storage": the guard of the pointer in symbol
   (of type t), declared before the full-expression, set in out to the pointer; its function void f(void **g) { T *p =
   *g; if (p) deallocation (p); } holds the node's deallocation call, lowered with the pointer bound.
   The new-expression clears the guard once the object is initialized. */
uint32_t CLowering::allocation_guard(const SemanticNode &n, uint32_t symbol,
                                     cc::AstQualifiedType t,
                                     OwnedArray<uint32_t> &out)
{
    return deallocation_guard(
        n.as<SemanticNode::Kind::NewObject>().deallocation(),
        n.as<SemanticNode::Kind::NewObject>().element_count() &&
            n.as<SemanticNode::Kind::NewObject>().cookie(),
        symbol, t, out);
}

/* the guard of allocation_guard for the deallocation call node deallocation; cookie: the storage
   starts with an array cookie, the elements' count */
uint32_t CLowering::deallocation_guard(SemanticIndex deallocation, bool cookie,
                                       uint32_t symbol, cc::AstQualifiedType t,
                                       OwnedArray<uint32_t> &out)
{
    if (!cc::ast_builder_exceptions_enabled(c) || !in_function ||
        !deallocation || !temporaries_in_block)
        return 0;
    cc::AstQualifiedType vp = pointer_to(void_type), vpp = pointer_to(vp);
    cc::AstQualifiedType ft =
        cc::ast_builder_type_function(c, void_type, &vpp, 1, false);
    OwnedBuffer name;
    common::buffer_string_append(name.get(), ".Lcxx_unwind");
    if (!unwind_functions.empty())
        print(name.get(), ".", static_cast<unsigned>(unwind_functions.size()));
    uint32_t f =
        cc::ast_builder_symbol(c, cc::AstSymbolFunction, name.data(),
                               name.size(), ft, cc::AstStorageStatic, 0, 0);
    cc::ast_builder_toplevel(c, f);
    uint32_t g = c_local(c, vpp);
    cc::ast_builder_symbol_flags_add(c, g, cc::AstSymbolFlagParameter);
    uint32_t p = c_local(c, t);
    OwnedArray<uint32_t> items;
    uint32_t frame_pointer = 0;
    if (!saved_arguments.empty()) {
        /* the guard points to the record of the saved arguments */
        cc::AstQualifiedType fp = pointer_to(saved_frame_type);
        frame_pointer = c_local(c, fp);
        items.append(c_declare(c, frame_pointer,
                               cast(dereference(c_variable(c, g, vpp), vp), fp,
                                    cc::AstCastPointerToPointer)));
        /* (null: the guard was cleared) */
        items.append(c_declare(
            c, p,
            cast(cc::ast_builder_integer(
                     c, cc::ast_builder_type_basic(cc::AstTypeLong), 0),
                 t, cc::AstCastIntegerToPointer)));
        items.append(if_statement(
            truth(c_variable(c, frame_pointer, fp)),
            c_statement(c,
                        assign(t, c_variable(c, p, t),
                               cc::ast_builder_member(
                                   c,
                                   dereference(c_variable(c, frame_pointer, fp),
                                               saved_frame_type),
                                   0, t))),
            0));
    } else
        items.append(c_declare(c, p,
                               cast(dereference(c_variable(c, g, vpp), vp), t,
                                    cc::AstCastPointerToPointer)));
    uint32_t count = count_symbol;
    if (cookie) {
        /* [abi:array-cookies]: the elements' count, "stored immediately
           before the first element", here at the start of the storage */
        cc::AstQualifiedType size =
            cc::ast_builder_type_basic(cc::AstTypeUnsignedLong);
        count = c_local(c, size);
        uint32_t stored =
            dereference(cast(c_variable(c, p, t), pointer_to(size),
                             cc::AstCastPointerToPointer),
                        size);
        items.append(c_declare(c, count));
        items.append(if_statement(
            truth(c_variable(c, p, t)),
            c_statement(c, assign(size, c_variable(c, count, size), stored)),
            0));
    }
    uint32_t call = 0;
    {
        Allocation bound(*this, p, t, count);
        saved_frame_pointer = frame_pointer;
        call = expression(deallocation);
        saved_frame_pointer = 0;
    }
    if (!call)
        return 0;
    items.append(
        if_statement(truth(c_variable(c, p, t)), c_statement(c, call), 0));
    uint32_t body = block(items);
    struct cc::Node &b = cc::ast_builder_ast(c)->nodes[body];
    b.a = cc::ast_builder_list(c, &g, 1);
    b.aux = 1;
    cc::ast_builder_symbol_body(c, f, body);
    cc::ast_builder_symbol_flags_add(c, f, cc::AstSymbolFlagDefined);
    unwind_destructors.append(EntityIndex());
    unwind_functions.append(f);
    unwind_with_vtt.append(0);
    unwind_counts.append(0);
    /* (declared before the full-expression, as a temporary's: it covers what follows the
       statement expression) */
    uint32_t guard = c_local(c, vp);
    cc::ast_builder_symbol_cleanup(c, guard, f);
    temporaries.append(
        c_declare(c, guard,
                  cast(cc::ast_builder_integer(
                           c, cc::ast_builder_type_basic(cc::AstTypeLong), 0),
                       vp, cc::AstCastIntegerToPointer)));
    if (!saved_arguments.empty()) {
        out.append(c_statement(
            c,
            assign(t,
                   cc::ast_builder_member(
                       c, c_variable(c, saved_frame, saved_frame_type), 0, t),
                   c_variable(c, symbol, t))));
        out.append(c_statement(
            c,
            assign(vp, c_variable(c, guard, vp),
                   cast(address_of(c_variable(c, saved_frame, saved_frame_type),
                                   pointer_to(saved_frame_type)),
                        vp, cc::AstCastPointerToPointer))));
        return guard;
    }
    out.append(c_statement(c, assign(vp, c_variable(c, guard, vp),
                                     cast(c_variable(c, symbol, t), vp,
                                          cc::AstCastPointerToPointer))));
    return guard;
}

uint32_t CLowering::guard_set(uint32_t guard, uint32_t temporary,
                              cc::AstQualifiedType t)
{
    cc::AstQualifiedType vp = pointer_to(void_type);
    return assign(vp, c_variable(c, guard, vp),
                  cast(address_of(c_variable(c, temporary, t), pointer_to(t)),
                       vp, cc::AstCastPointerToPointer));
}

uint32_t CLowering::guard_clear(uint32_t guard)
{
    cc::AstQualifiedType vp = pointer_to(void_type);
    return assign(vp, c_variable(c, guard, vp),
                  cast(cc::ast_builder_integer(
                           c, cc::ast_builder_type_basic(cc::AstTypeLong), 0),
                       vp, cc::AstCastIntegerToPointer));
}

} // namespace cplusplus::lowering
