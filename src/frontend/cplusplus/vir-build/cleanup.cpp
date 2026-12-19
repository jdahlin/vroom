/* cleanup: part of the emitter of one function (function-internal.h) */
#include "function-internal.h"

namespace cplusplus::codegen::virbuild
{

bool Emitter::destroy(Value object, sema::Function destructor, Value vtt)
{
    if (a.elided_destructor(destructor))
        return true;
    SymbolIndex symbol;
    if (vtt.id)
        symbol = r.unit.base_symbol_of(destructor);
    else
        symbol = r.unit.special_symbol_of(destructor);
    if (!symbol)
        return refuse("a destructor without a symbol");
    const Entity &f = a.entity_table[destructor];
    /* (a destructor is noexcept unless declared otherwise,
       [except.spec]/8; a subobject's that is not would need the others'
       destruction on a pad: not built yet) */
    bool non_throwing = function_cannot_throw(f);
    if (r.exceptions && !non_throwing && destroying_subobjects)
        return refuse("a destructor that may throw");
    pending_structor = true;
    call_symbol(b->symbol_address(symbol.index), f.type, non_throwing, object,
                {}, none_value, vtt);
    return !*why;
}

bool Emitter::cleanup_of(QualifiedType t, Value object, Cleanup &c) const
{
    QualifiedType element;
    Optional<sema::Function> d = a.emitted_destructor(t, element);
    if (!d)
        return false;
    c = {.object = object, .destructor = d};
    if (record(t).kind == Type::Kind::Array) {
        c.step = a.size_of_type(element);
        if (c.step)
            c.count = a.size_of_type(t) / c.step;
    }
    return true;
}

void Emitter::built_element(QualifiedType t, Value object)
{
    Cleanup c;
    if (!cleanup_of(t, object, c))
        return;
    c.eh_only = true;
    c.list = lists;
    cleanups.append(c);
}

/* the code of one cleanup */
bool Emitter::run(const Cleanup &c)
{
    if (c.handed_on)
        return true;
    if (c.stack) {
        b->stack_restore(c.object);
        return true;
    }
    if (c.abort) {
        Signature one;
        one.parameter(Scalar::Ptr);
        b->call(b->symbol_address(c.abort), one, &c.object, 1, Scalar::Ptr,
                false);
        return true;
    }
    if (c.function) {
        Signature one;
        one.parameter(Scalar::Ptr);
        if (cleanup_pad_set)
            b->unwind_to(cleanup_pad);
        cleanup_pad_set = false;
        b->call(b->symbol_address(c.function), one, &c.object, 1, Scalar::Ptr,
                false);
        b->unwind_to({});
        return true;
    }
    if (c.deallocation) {
        allocated = c.object;
        Value outer = array_count;
        array_count = c.elements;
        uint32_t first = saved_first, count = saved_count;
        saved_first = c.saved_first;
        saved_count = c.saved_count;
        bool ok = discard(c.deallocation);
        saved_first = first;
        saved_count = count;
        array_count = outer;
        return ok;
    }
    Label done;
    Place flag = {.address = c.flag, .scalar = Scalar::U8, .align = 1};
    if (c.flag) {
        Label set = b->label();
        done = b->label();
        b->branch_if(truth(b->load(flag), Scalar::U8), set, done);
        b->place(set);
        b->store(flag, b->integer(vir::Type::I32, 0));
    }
    if (!c.step) {
        if (!destroy(c.object, c.destructor.value(), c.vtt))
            return false;
    } else {
        /* where a throwing element's destructor unwinds to; without it the
           other elements would be left */
        bool padded = cleanup_pad_set;
        Label to = cleanup_pad;
        if (r.exceptions && may_throw(c) && !padded)
            return refuse("a destructor that may throw");
        Value slot = elements_left;
        elements_left = {};
        if (!slot)
            slot = b->slot(8, 8);
        Place left = {.address = slot, .scalar = Scalar::I64, .align = 8};
        Value count = b->integer(vir::Type::I64, static_cast<int64_t>(c.count));
        if (c.built)
            count = b->load(
                {.address = c.built, .scalar = Scalar::I64, .align = 8});
        b->store(left, count);
        Label head = b->label(), body = b->label(), end = b->label();
        b->place(head);
        b->branch_if(b->compare(Compare::Ne, b->load(left),
                                b->integer(vir::Type::I64, 0), true),
                     body, end);
        b->place(body);
        Value i = b->binary(::codegen::gen::Binary::Sub, b->load(left),
                            b->integer(vir::Type::I64, 1), false, false);
        b->store(left, i);
        Value offset =
            b->binary(::codegen::gen::Binary::Mul, i,
                      b->integer(vir::Type::I64, static_cast<int64_t>(c.step)),
                      false, false);
        cleanup_pad = to;
        cleanup_pad_set = padded;
        if (!destroy(b->offset(c.object, offset), c.destructor.value(), {}))
            return false;
        b->branch(head);
        b->place(end);
    }
    if (c.flag)
        b->place(done);
    return true;
}

bool Emitter::leave(uint32_t mark, bool pop)
{
    if (!b->is_terminated())
        for (auto i = cleanups.size(); i-- > mark;)
            if (!cleanups[i].eh_only && !exit_cleanup(i))
                return false;
    if (pop)
        cleanups.resize(mark);
    return true;
}

bool Emitter::may_throw(const Cleanup &c) const
{
    if (c.function)
        return c.function_throws;
    if (c.deallocation || !c.destructor)
        return false;
    return !function_cannot_throw(a.entity_table[c.destructor.value()]);
}

bool Emitter::exit_cleanup(size_t i)
{
    Cleanup c = cleanups[i];
    if (!r.exceptions || !may_throw(c))
        return run(c);
    OwnedArray<Cleanup> above;
    for (size_t j = i; j < cleanups.size(); j++)
        above.append(cleanups[j]);
    cleanups.resize(i);
    for (size_t j = 1; j < above.size(); j++)
        if (above[j].extended)
            cleanups.append(above[j]);
    /* [except.ctor]/3: an array's elements before the one that threw */
    if (c.step) {
        elements_left = b->slot(8, 8);
        cleanups.append({.object = c.object,
                         .destructor = c.destructor,
                         .step = c.step,
                         .built = elements_left});
    }
    Label pad;
    bool ok = unwind_pad(pad);
    cleanups.resize(i);
    for (const Cleanup &x : above)
        cleanups.append(x);
    if (!ok)
        return refuse("a landing pad for the call of a cleanup here");
    cleanup_pad = pad;
    cleanup_pad_set = true;
    ok = run(c);
    cleanup_pad_set = false;
    return ok;
}

/* whether no exception from inside try i leaves the function: a handler
   catch (...) there or around it, or the function is non-throwing */
bool Emitter::stays_inside(size_t i) const
{
    if (!filtered() && function_cannot_throw(a.entity_table[r.function]))
        return true;
    for (size_t j = 0; j <= i; j++) {
        if (tries[j].coroutine_catch_all)
            return true;
        const SemanticNode &n = *tries[j].handlers;
        NodeList items = a.semantics.nodes(
            n.as<SemanticNode::Kind::TryStatement>().handlers_first());
        for (uint32_t k = 0;
             k < n.as<SemanticNode::Kind::TryStatement>().handlers_count(); k++)
            if (node(items[k]).as<SemanticNode::Kind::Handler>().caught() ==
                QualifiedType())
                return true;
    }
    return false;
}

/* (as the C lowering's definition_body) */
bool has_filter(const Entity &x)
{
    return x.exceptions.allows == ExceptionSpecification::Allowance::Types ||
           x.exceptions.unexpected_on_violation;
}

bool Emitter::filtered() const
{
    return r.exceptions && has_filter(a.entity_table[r.function]);
}

/* whether pad p runs the cleanups there are from mark on */
bool Emitter::pad_runs(const Pad &p, uint32_t mark) const
{
    if (p.count != cleanups.size() - mark)
        return false;
    for (uint32_t i = 0; i < p.count; i++) {
        const Cleanup &x = pad_cleanups[p.first + i];
        const Cleanup &y = cleanups[mark + i];
        if (x.object.id != y.object.id || x.destructor != y.destructor ||
            x.deallocation != y.deallocation || x.abort != y.abort ||
            x.saved_first != y.saved_first || x.function != y.function ||
            x.count != y.count || x.built.id != y.built.id ||
            x.flag.id != y.flag.id || x.handed_on != y.handed_on)
            return false;
    }
    return true;
}

bool Emitter::unwind_pad(Label &pad)
{
    store_homes();
    /* [except.terminate] an exception leaving an inlined noexcept function
       ends the program: from a call of its body that no try block of the
       body is around, the pad is the terminate pad */
    for (size_t k = inlined.size(); k-- > 0;) {
        if (!function_cannot_throw(a.entity_table[inlined[k].function]))
            continue;
        if (tries.size() > inlined[k].tries)
            break;
        uint32_t personality = 0;
        if (!r.unit.eh_symbols(&personality, &begin_catch_symbol,
                               &terminate_symbol, &end_catch_symbol,
                               &rethrow_symbol))
            return false;
        b->personality(personality);
        if (!terminate_pad.id)
            terminate_pad = b->label();
        pad = terminate_pad;
        return true;
    }
    /* the innermost try block this point is in (a return's cleanups of
       what was made before a try are outside it) */
    for (size_t i = tries.size(); i-- > 0;) {
        const TryScope &t = tries[i];
        if (cleanups.size() < t.mark)
            continue;
        if (allocations || partial)
            return false;
        /* a constructor's or destructor's subobjects are not destroyed by
           a pad yet: no exception from here may leave the body */
        if ((constructed_members || (has_epilogue && !epilogue_cleaned)) &&
            !stays_inside(i))
            return false;
        for (const Inlined &x : inlined)
            if (function_cannot_throw(a.entity_table[x.function]))
                return false;
        uint32_t personality = 0;
        if (!r.unit.eh_symbols(&personality, &begin_catch_symbol,
                               &terminate_symbol, &end_catch_symbol,
                               &rethrow_symbol))
            return false;
        b->personality(personality);
        /* (a pad for each call would be too many for a long block) */
        if (try_pads.size() > t.first_pad && try_pads.back().scope == i &&
            pad_runs(try_pads.back(), t.mark)) {
            pad = try_pads.back().label;
            return true;
        }
        Pad made = {.label = b->label(),
                    .first = pad_cleanups.size(),
                    .count = cleanups.size() - t.mark,
                    .scope = static_cast<uint32_t>(i)};
        for (size_t j = t.mark; j < cleanups.size(); j++)
            pad_cleanups.append(cleanups[j]);
        try_pads.append(made);
        pad = made.label;
        return true;
    }
    bool cannot_throw =
        !filtered() && function_cannot_throw(a.entity_table[r.function]);
    if (!cannot_throw) {
        /* [except.terminate] the exception may not leave an inlined
           noexcept function: no terminate scope inside a function that can
           throw yet */
        for (const Inlined &x : inlined)
            if (function_cannot_throw(a.entity_table[x.function]))
                return false;
        /* a constructor's, placement new-expression's and some arrays'
           partial destruction: not built yet */
        if (constructed_members || allocations ||
            (has_epilogue && !epilogue_cleaned) || partial)
            return false;
        if (!filtered() &&
            std::all_of(cleanups.begin(), cleanups.end(),
                        [](const Cleanup &c) { return c.stack; }))
            return true;
    }
    uint32_t personality = 0;
    if (!r.unit.eh_symbols(&personality, &begin_catch_symbol, &terminate_symbol,
                           &end_catch_symbol, &rethrow_symbol))
        return false;
    b->personality(personality);
    if (filtered() && !unexpected_symbol &&
        !r.unit.filter_symbols(a.function_of(r.function), filter_types.data(),
                               static_cast<uint32_t>(filter_types.size()),
                               &filter_count, &unexpected_symbol))
        return false;
    if (cannot_throw) {
        if (!terminate_pad.id)
            terminate_pad = b->label();
        pad = terminate_pad;
        return true;
    }
    auto count = cleanups.size();
    if (!pads.empty() && pad_runs(pads.back(), 0)) {
        pad = pads.back().label;
        return true;
    }
    Pad made = {
        .label = b->label(), .first = pad_cleanups.size(), .count = count};
    for (const Cleanup &c : cleanups)
        pad_cleanups.append(c);
    pads.append(made);
    pad = made.label;
    return true;
}

void Emitter::store_home(Value v)
{
    if (!homeable(v) || b->is_constant(v))
        return;
    Value slot;
    for (const Home &h : homes)
        if (h.id == v.id)
            slot = h.slot;
    if (!slot.id) {
        slot = b->slot(8, 8);
        homes.append({.id = v.id, .slot = slot});
    }
    b->store({.address = slot, .scalar = home_scalar(v.type), .align = 8}, v);
}

void Emitter::store_homes()
{
    for (const Cleanup &c : cleanups) {
        store_home(c.object);
        store_home(c.vtt);
        store_home(c.elements);
        store_home(c.built);
        store_home(c.flag);
    }
}

Value Emitter::pad_value(Value v)
{
    if (!homeable(v) || b->is_constant(v))
        return v;
    for (const Home &h : homes)
        if (h.id == v.id)
            return b->load(
                {.address = h.slot, .scalar = home_scalar(v.type), .align = 8});
    return v;
}

void Emitter::clear_pad_flag(Value normal)
{
    if (!normal)
        return;
    for (const PadFlag &f : pad_flags)
        if (f.normal == normal.id)
            b->store({.address = f.pad, .scalar = Scalar::U8, .align = 1},
                     b->integer(vir::Type::I32, 0));
}

bool Emitter::run_pad_cleanups(const Pad &p, bool handled)
{
    /* a pad's cleanups may be built after their blocks, whose objects live
       until they run ([except.ctor]): its temporaries share no storage */
    ScopedValue<bool> unshared(pad_storage, true);
    for (uint32_t i = p.count; i-- > 0;) {
        Cleanup c = pad_cleanups[p.first + i];
        for (const PadFlag &f : pad_flags)
            if (c.flag.id && f.normal == c.flag.id)
                c.flag = f.pad;
        c.object = pad_value(c.object);
        c.vtt = pad_value(c.vtt);
        c.elements = pad_value(c.elements);
        c.built = pad_value(c.built);
        c.flag = pad_value(c.flag);
        if (c.stack && !handled)
            continue;
        /* [except.throw]/7: a second exception on the way ends the
           program */
        if (may_throw(c)) {
            if (!terminate_pad.id)
                terminate_pad = b->label();
            cleanup_pad = terminate_pad;
            cleanup_pad_set = true;
        }
        bool ok = run(c);
        cleanup_pad_set = false;
        if (!ok)
            return false;
    }
    return true;
}

void Emitter::begin_try(const SemanticNode &handlers)
{
    tries.append({.mark = cleanups.size(),
                  .first_pad = try_pads.size(),
                  .handlers = handlers,
                  .dispatch = b->label(),
                  .exception = {.address = b->slot(8, 8),
                                .scalar = Scalar::Ptr,
                                .align = 8},
                  .selector = {.address = b->slot(4, 4),
                               .scalar = Scalar::I32,
                               .align = 4}});
}

bool Emitter::catch_clauses(size_t innermost, OwnedArray<uint32_t> &clauses)
{
    for (size_t i = innermost + 1; i-- > 0;) {
        if (tries[i].coroutine_catch_all) {
            clauses.append(0);
            return true;
        }
        const SemanticNode &n = *tries[i].handlers;
        NodeList items = a.semantics.nodes(
            n.as<SemanticNode::Kind::TryStatement>().handlers_first());
        for (uint32_t k = 0;
             k < n.as<SemanticNode::Kind::TryStatement>().handlers_count();
             k++) {
            const SemanticNode &h = node(items[k]);
            SymbolIndex type;
            if (h.as<SemanticNode::Kind::Handler>().caught() !=
                QualifiedType()) {
                type = r.unit.typeinfo_symbol(
                    h.as<SemanticNode::Kind::Handler>().caught().unqualified(),
                    h.at);
                if (!type)
                    return refuse("a handler's std::type_info object");
            }
            clauses.append(type.index);
            if (!type)
                return true;
        }
    }
    /* (no handler takes every exception: one that leaves would need the
       exception specification's filter in these pads) */
    if (filtered())
        return refuse("typed handlers under a dynamic exception "
                      "specification");
    /* [except.spec]/5: nothing leaves a non-throwing function */
    if (function_cannot_throw(a.entity_table[r.function]))
        clauses.append(0);
    return true;
}

bool Emitter::rethrow()
{
    ThrowSymbols symbols;
    Label pad;
    if (!r.exceptions || !r.unit.throw_symbols(none_value, &symbols) ||
        !unwind_pad(pad))
        return refuse("a rethrow where an exception needs a landing pad");
    Signature none;
    b->unwind_to(pad);
    b->call(b->symbol_address(symbols.rethrow), none, Scalar::Ptr, false);
    b->unwind_to({});
    b->trap();
    return true;
}

bool Emitter::throw_expression(const SemanticNode &n)
{
    auto throw_exception_node = n.as<SemanticNode::Kind::ThrowException>();
    if (!throw_exception_node.initialization())
        return rethrow();
    ThrowSymbols symbols;
    if (!r.exceptions || !r.unit.throw_symbols(n, &symbols))
        return refuse("a throw-expression's runtime symbols");
    Signature allocate;
    allocate.parameter(Scalar::U64);
    allocate.result(Scalar::Ptr);
    Value size = b->integer(
        vir::Type::I64,
        static_cast<int64_t>(a.size_of_type(throw_exception_node.thrown())));
    Value object = b->call(b->symbol_address(symbols.allocate), allocate, &size,
                           1, Scalar::Ptr, true);
    /* an exception from the initialization frees the exception object */
    auto mark = cleanups.size();
    cleanups.append(
        {.object = object, .destructor = {}, .function = symbols.free});
    /* a constructor's call names the object (the tree's Allocated) */
    Value outer = allocated;
    allocated = object;
    const SemanticNode &x = node(throw_exception_node.initialization());
    bool made = false;
    if (x.kind == SemanticNode::Kind::Construct &&
        x.as<SemanticNode::Kind::Construct>().object())
        made = discard(throw_exception_node.initialization());
    else
        made = initialize({.at = object, .align = 16},
                          throw_exception_node.thrown(),
                          throw_exception_node.initialization());
    allocated = outer;
    if (!made)
        return false;
    uint32_t free = symbols.free;
    forget(mark, [free](const Cleanup &c) { return c.function == free; });
    Label pad;
    if (!unwind_pad(pad))
        return refuse("a throw where an exception needs a landing pad");
    Signature thrown;
    for (int i = 0; i < 3; i++)
        thrown.parameter(Scalar::Ptr);
    Value destructor = b->integer(vir::Type::Ptr, 0);
    if (symbols.destructor)
        destructor = b->symbol_address(symbols.destructor);
    const std::array<Value, 3> arguments = {
        object, b->symbol_address(symbols.type), destructor};
    b->unwind_to(pad);
    b->call(b->symbol_address(symbols.thrown), thrown, arguments.data(), 3,
            Scalar::Ptr, false);
    b->unwind_to({});
    b->trap();
    return true;
}

bool Emitter::handler(const SemanticNode &h, Value exception, bool rethrown)
{
    auto handler_node = h.as<SemanticNode::Kind::Handler>();
    Signature begin;
    begin.parameter(Scalar::Ptr);
    begin.result(Scalar::Ptr);
    Value outer = caught;
    caught = b->call(b->symbol_address(begin_catch_symbol), begin, &exception,
                     1, Scalar::Ptr, true);
    /* __cxa_end_catch when the handler is left, by any way (it ignores the
       argument a cleanup function is given) */
    auto mark = cleanups.size();
    cleanups.append({.object = b->integer(vir::Type::Ptr, 0),
                     .destructor = {},
                     .function = end_catch_symbol});
    bool ok = (!handler_node.declaration() ||
               statement(handler_node.declaration())) &&
              statement(handler_node.block());
    if (ok && rethrown && !b->is_terminated())
        ok = rethrow();
    caught = outer;
    return ok && leave(mark, true);
}

void Emitter::keep_handler_typeinfo(const SemanticNode &handlers)
{
    auto statement_node = handlers.as<SemanticNode::Kind::TryStatement>();
    NodeList items = a.semantics.nodes(statement_node.handlers_first());
    for (uint32_t k = 0; k < statement_node.handlers_count(); k++) {
        const SemanticNode &h = node(items[k]);
        if (h.as<SemanticNode::Kind::Handler>().caught() == QualifiedType())
            continue;
        if (SymbolIndex type = r.unit.typeinfo_symbol(
                h.as<SemanticNode::Kind::Handler>().caught().unqualified(),
                h.at))
            r.unit.keep_symbol(type);
    }
}

bool Emitter::end_try(const SemanticNode &handlers, bool rethrown)
{
    auto try_statement_node = handlers.as<SemanticNode::Kind::TryStatement>();
    TryScope t = tries.back();
    /* nothing may throw into the handlers: they have no code */
    if (try_pads.size() == t.first_pad && !t.reached) {
        /* [impl.clang] their std::type_info objects are emitted all the
           same */
        if (r.unit.has_rtti() && a.entity_table[r.function].linkage_of_name ==
                                     Entity::Linkage::External)
            keep_handler_typeinfo(handlers);
        tries.resize(tries.size() - 1);
        return true;
    }
    Label done = b->label();
    if (!b->is_terminated())
        b->branch(done);
    for (size_t i = t.first_pad; i < try_pads.size(); i++) {
        const Pad p = try_pads[i];
        OwnedArray<uint32_t> clauses;
        if (!catch_clauses(p.scope, clauses))
            return false;
        Value selector;
        Value exception =
            b->landing_pad(p.label, clauses.data(), clauses.size(),
                           p.count || t.mark, selector);
        if (!run_pad_cleanups(p, true))
            return false;
        b->store(t.exception, exception);
        b->store(t.selector, selector);
        b->branch(t.dispatch);
    }
    try_pads.resize(t.first_pad);
    tries.resize(tries.size() - 1);
    /* what the try made is destroyed by now (a constructor's members,
       whose cleanups are still listed) */
    cleanups.resize(t.mark);
    b->place(t.dispatch);
    NodeList items = a.semantics.nodes(try_statement_node.handlers_first());
    bool all = false;
    for (uint32_t k = 0; k < try_statement_node.handlers_count() && !all; k++) {
        const SemanticNode &h = node(items[k]);
        Label next;
        if (h.as<SemanticNode::Kind::Handler>().caught() == QualifiedType()) {
            all = true;
        } else {
            SymbolIndex type = r.unit.typeinfo_symbol(
                h.as<SemanticNode::Kind::Handler>().caught().unqualified(),
                h.at);
            Label match = b->label();
            next = b->label();
            b->branch_if(b->selects(b->load(t.selector), type.index), match,
                         next);
            b->place(match);
        }
        if (!handler(h, b->load(t.exception), rethrown))
            return false;
        if (!b->is_terminated())
            b->branch(done);
        if (!all)
            b->place(next);
    }
    if (!all) {
        /* on to the try around this one, or out of the function */
        uint32_t outer_mark = 0;
        if (!tries.empty())
            outer_mark = tries.back().mark;
        Pad between = {.label = {},
                       .first = pad_cleanups.size(),
                       .count = t.mark - outer_mark};
        for (uint32_t i = outer_mark; i < t.mark; i++)
            pad_cleanups.append(cleanups[i]);
        Value exception = b->load(t.exception);
        if (!run_pad_cleanups(between, !tries.empty()))
            return false;
        if (!tries.empty()) {
            TryScope &outer = tries.back();
            outer.reached = true;
            b->store(outer.exception, exception);
            b->store(outer.selector, b->load(t.selector));
            b->branch(outer.dispatch);
        } else if (function_cannot_throw(a.entity_table[r.function])) {
            Signature one, none;
            one.parameter(Scalar::Ptr);
            b->call(b->symbol_address(begin_catch_symbol), one, &exception, 1,
                    Scalar::Ptr, false);
            b->call(b->symbol_address(terminate_symbol), none, Scalar::Ptr,
                    false);
            b->trap();
        } else {
            b->resume(exception);
        }
    }
    b->place(done);
    return true;
}

bool Emitter::emit_pads()
{
    for (const Pad &p : pads) {
        Value exception, selector;
        if (filtered())
            exception = b->filter_pad(p.label, filter_types.data(),
                                      filter_count, &selector);
        else
            exception = b->landing_pad(p.label, false);
        /* (a named return object is destroyed here alone, so a destructor
           that may throw is first refused here) */
        if (!run_pad_cleanups(p, false))
            return false;
        if (selector.id) {
            /* (a filter's selector is negative) */
            Label refused_type = b->label(), onward = b->label();
            b->branch_if(b->compare(Compare::Lt, selector,
                                    b->integer(vir::Type::I32, 0), true),
                         refused_type, onward);
            b->place(refused_type);
            Signature one;
            one.parameter(Scalar::Ptr);
            b->call(b->symbol_address(unexpected_symbol), one, &exception, 1,
                    Scalar::Ptr, false);
            b->trap();
            b->place(onward);
        }
        b->resume(exception);
    }
    if (!terminate_pad.id)
        return true;
    Value exception = b->landing_pad(terminate_pad, true);
    Signature one, none;
    one.parameter(Scalar::Ptr);
    b->call(b->symbol_address(begin_catch_symbol), one, &exception, 1,
            Scalar::Ptr, false);
    b->call(b->symbol_address(terminate_symbol), none, Scalar::Ptr, false);
    b->trap();
    return true;
}

} // namespace cplusplus::codegen::virbuild
