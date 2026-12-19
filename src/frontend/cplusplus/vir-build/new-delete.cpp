/* new-delete: part of the emitter of one function (function-internal.h) */
#include "function-internal.h"

namespace cplusplus::codegen::virbuild
{

bool Emitter::save_placement(const SemanticNode &call)
{
    auto arguments = call.as<SemanticNode::Kind::Call>();
    NodeList passed = a.semantics.nodes(arguments.arguments_first());
    OwnedArray<Saved> kept;
    auto mark = cleanups.size();
    /* (every argument's form first: none may be evaluated if one cannot be
       kept, or the call would evaluate it again) */
    for (size_t i = 1; i < passed.size(); i++) {
        const SemanticNode &item = node(a.placement_argument_saved(passed[i]));
        Scalar s = Scalar::I64;
        if (item.category == ValueCategory::Prvalue &&
            !scalar_of(item.type, s) &&
            record(item.type).kind != Type::Kind::ClassType)
            return false;
    }
    for (size_t i = 1; i < passed.size(); i++) {
        Saved x = {.node = a.placement_argument_saved(passed[i])};
        const SemanticNode &item = node(x.node);
        Scalar s = Scalar::I64;
        if (item.category != ValueCategory::Prvalue) {
            if (!address_of(x.node, x.address))
                return false;
        } else if (record(item.type).kind == Type::Kind::ClassType &&
                   !scalar_of(item.type, s)) {
            /* a class by value: made once into a temporary, which the
               call and the pad copy from */
            x.address = temporary_object(item.type);
            if (!initialize(x.address, item.type, x.node))
                return false;
            /* (destroyed if a later argument throws; the call's own
               arguments are copies of it) */
            if (a.destroyed_by_callee(item.type)) {
                Cleanup c;
                if (cleanup_of(item.type, x.address.at, c)) {
                    c.eh_only = true;
                    cleanups.append(c);
                }
            } else {
                /* ([expr.new]/28: the same object goes to both calls,
                   destroyed with the full-expression) */
                if (!can_destroy_temporary(item.type))
                    return false;
                temporary_made(item.type, x.address.at);
            }
        } else {
            scalar_of(item.type, s);
            x.value = value(x.node);
            if (!x.value)
                return false;
        }
        kept.append(x);
    }
    forget(mark, [](const Cleanup &c) { return c.eh_only; });
    saved_first = saved.size();
    saved_count = kept.size();
    for (const Saved &x : kept)
        saved.append(x);
    return true;
}

Value Emitter::new_object(const SemanticNode &n)
{
    auto created = n.as<SemanticNode::Kind::NewObject>();
    Counted conditionally(branches);
    if (created.element_count())
        return new_array(n);
    /* [expr.new]/28: with exceptions, the arguments a placement
       deallocation function is passed too, kept first */
    uint32_t first = saved_first, count = saved_count;
    bool kept = false;
    if (r.exceptions && created.deallocation() && created.initialization() &&
        node(created.allocation()).kind == SemanticNode::Kind::Call &&
        a.semantics
                .items(node(created.allocation())
                           .as<SemanticNode::Kind::Call>()
                           .arguments_first())
                .size() > 1) {
        kept = save_placement(node(created.allocation()));
        if (!kept && *why)
            return {};
    }
    uint32_t own_first = saved_first, own_count = saved_count;
    Value memory = value(created.allocation());
    saved_first = first;
    saved_count = count;
    if (!kept)
        own_count = 0;
    if (!memory)
        return {};
    if (!created.initialization())
        return memory;
    QualifiedType object = record(n.type).operand;
    Label done = b->label();
    if (created.may_return_null()) {
        Label initialize_label = b->label();
        b->branch_if(truth(memory, Scalar::Ptr), initialize_label, done);
        b->place(initialize_label);
    }
    Value outer = allocated;
    allocated = memory;
    /* without a deallocation function nothing is freed; one that takes
       placement arguments: not built yet */
    bool freed(created.deallocation()), placed = false;
    if (freed) {
        const SemanticNode &call = node(created.allocation());
        placed =
            call.kind != SemanticNode::Kind::Call ||
            a.semantics
                    .nodes(
                        call.as<SemanticNode::Kind::Call>().arguments_first())
                    .size() > 1;
    }
    if (kept)
        placed = false;
    if (placed)
        allocations++;
    auto mark = cleanups.size();
    if (freed && !placed)
        cleanups.append({.object = memory,
                         .destructor = {},
                         .deallocation = created.deallocation(),
                         .saved_first = own_first,
                         .saved_count = own_count,
                         .eh_only = true});
    bool built = false;
    const SemanticNode &init = node(created.initialization());
    if (init.kind == SemanticNode::Kind::Construct &&
        init.as<SemanticNode::Kind::Construct>().object())
        built = discard(created.initialization());
    else
        built = initialize({.at = memory, .align = align_of(object)}, object,
                           created.initialization());
    if (placed)
        allocations--;
    forget(mark, [](const Cleanup &c) { return c.eh_only; });
    allocated = outer;
    if (!built)
        return {};
    if (!b->is_terminated())
        b->branch(done);
    b->place(done);
    return memory;
}

/* [expr.delete]: nothing for a null pointer; else the destructor, then
   the deallocation function */
bool Emitter::delete_object(const SemanticNode &n)
{
    auto deleted = n.as<SemanticNode::Kind::DeleteObject>();
    if (deleted.cookie())
        return delete_array(n);
    Value p = value(deleted.operand());
    if (!p)
        return false;
    Label work = b->label(), done = b->label();
    b->branch_if(truth(p, Scalar::Ptr), work, done);
    b->place(work);
    Value outer = allocated;
    allocated = p;
    bool ok = true;
    if (deleted.virtual_destructor() == 1) {
        /* [expr.delete]/3, [abi:vtable-components]: the deleting destructor,
           in the slot after the complete object one, destroys and
           deallocates the most derived object */
        const Entity &d =
            a.entity_table[node(deleted.destruction()).declared_b()];
        auto slot = static_cast<int64_t>(d.details().vtable_slot) + 1;
        call_symbol(virtual_callee(p, slot), d.type, function_cannot_throw(d),
                    p, {});
        ok = !*why;
    } else if (deleted.virtual_destructor() == 2) {
        /* ::delete: the complete object destructor through the table, then
           the global deallocation function on the most derived object,
           whose offset to top is read first */
        const Entity &d =
            a.entity_table[node(deleted.destruction()).declared_b()];
        {
            Value table =
                b->load({.address = p, .scalar = Scalar::Ptr, .align = 8});
            Value top = b->load({.address = b->offset(table, -16),
                                 .scalar = Scalar::I64,
                                 .align = 8});
            Value whole = b->offset(p, top);
            auto slot = static_cast<int64_t>(d.details().vtable_slot);
            /* [expr.delete]/7: freed when the destructor throws too */
            auto mark = cleanups.size();
            if (deleted.deallocation() && !function_cannot_throw(d))
                cleanups.append({.object = whole,
                                 .destructor = {},
                                 .deallocation = deleted.deallocation(),
                                 .eh_only = true});
            call_symbol(virtual_callee(p, slot), d.type,
                        function_cannot_throw(d), p, {});
            cleanups.resize(mark);
            allocated = whole;
            ok = !*why &&
                 (!deleted.deallocation() || discard(deleted.deallocation()));
        }
    } else {
        auto mark = cleanups.size();
        if (deleted.destruction() && deleted.deallocation())
            cleanups.append({.object = p,
                             .destructor = {},
                             .deallocation = deleted.deallocation(),
                             .eh_only = true});
        ok = !deleted.destruction() || discard(deleted.destruction());
        cleanups.resize(mark);
        ok = ok && (!deleted.deallocation() || discard(deleted.deallocation()));
    }
    allocated = outer;
    if (!ok)
        return false;
    if (!b->is_terminated())
        b->branch(done);
    b->place(done);
    return true;
}

/* [expr.delete]/6-7, [abi:array-cookies]: the count read from the cookie
   before the elements, which are destroyed last first, then the
   deallocation of the whole (a destructor that may throw is refused: no
   pad for the other elements yet) */
bool Emitter::delete_array(const SemanticNode &n)
{
    auto deleted = n.as<SemanticNode::Kind::DeleteObject>();
    QualifiedType element = record(deleted.allocated()).operand;
    QualifiedType destroyed;
    Optional<sema::Function> destructor =
        a.emitted_destructor(element, destroyed);
    bool throwing = r.exceptions && destructor &&
                    !function_cannot_throw(a.entity_table[destructor.value()]);
    Value p = value(deleted.operand());
    if (!p)
        return false;
    Label work = b->label(), done = b->label();
    b->branch_if(truth(p, Scalar::Ptr), work, done);
    b->place(work);
    Value raw = b->offset(p, -static_cast<int64_t>(deleted.cookie()));
    /* (Apple's: the element's size first) */
    Value at_count = raw;
    if (r.target == vir::Target::A64Darwin)
        at_count = b->offset(raw, 8);
    Value count =
        b->load({.address = at_count, .scalar = Scalar::I64, .align = 8});
    Value outer = allocated, outer_count = array_count;
    if (throwing) {
        /* [except.ctor]/3, [expr.delete]/7: the elements before the one
           that threw are destroyed, and the storage freed, by a pad */
        uint64_t step = a.size_of_type(destroyed);
        Value left = b->slot(8, 8);
        Place counter = {.address = left, .scalar = Scalar::I64, .align = 8};
        b->store(counter, count);
        auto mark = cleanups.size();
        if (deleted.deallocation())
            cleanups.append({.object = raw,
                             .destructor = {},
                             .deallocation = deleted.deallocation(),
                             .elements = count,
                             .eh_only = true});
        cleanups.append({.object = p,
                         .destructor = destructor,
                         .step = step,
                         .built = left,
                         .eh_only = true});
        Label pad;
        bool padded = unwind_pad(pad);
        Label head = b->label(), body = b->label(), end = b->label();
        b->place(head);
        b->branch_if(b->compare(Compare::Ne, b->load(counter), word(0), false),
                     body, end);
        b->place(body);
        Value i = op(Binary::Sub, b->load(counter), word(1));
        b->store(counter, i);
        if (!padded) {
            cleanups.resize(mark);
            return refuse("a destructor that may throw");
        }
        cleanup_pad = pad;
        cleanup_pad_set = true;
        bool ok = destroy(b->offset(p, op(Binary::Mul, i, word(step))),
                          destructor.value(), {});
        cleanup_pad_set = false;
        cleanups.resize(mark);
        if (!ok)
            return false;
        b->branch(head);
        b->place(end);
    } else if (deleted.destruction() &&
               !each_element(p, count, a.size_of_type(element), true,
                             [&](Value at) {
                                 allocated = at;
                                 return discard(deleted.destruction());
                             }))
        return false;
    allocated = raw;
    array_count = count;
    bool ok = !deleted.deallocation() || discard(deleted.deallocation());
    allocated = outer;
    array_count = outer_count;
    if (!ok)
        return false;
    if (!b->is_terminated())
        b->branch(done);
    b->place(done);
    return true;
}

/* [expr.new]/9: the elements' bytes and the cookie's, all ones when they do
   not fit, as clang passes */
Value Emitter::array_size(const SemanticNode &n)
{
    auto sized = n.as<SemanticNode::Kind::ArraySize>();
    Scalar s = Scalar::I64;
    if (!scalar_of(node(sized.elements()).type, s))
        return refused("an array size of what is not an integer");
    Value count = value(sized.elements());
    if (!count)
        return {};
    count = b->convert(count, s, Scalar::U64);
    if (sized.element_size() == 1 && !sized.cookie())
        return count;
    Place size = {.address = b->slot(8, 8), .scalar = Scalar::U64, .align = 8};
    b->store(size, word(UINT64_MAX));
    Label fits = b->label(), done = b->label();
    b->branch_if(
        b->compare(Compare::Gt, count,
                   word((UINT64_MAX - sized.cookie()) / sized.element_size()),
                   false),
        done, fits);
    b->place(fits);
    Value bytes = op(Binary::Mul, count, word(sized.element_size()));
    b->store(size, op(Binary::Add, bytes, word(sized.cookie())));
    b->branch(done);
    b->place(done);
    return b->load(size);
}

/* [dcl.init] of the count elements of a new-expression's array */
bool Emitter::new_elements(const SemanticNode &n, QualifiedType element,
                           Value first, Value count)
{
    auto created = n.as<SemanticNode::Kind::NewObject>();
    const SemanticNode &init = node(created.initialization());
    uint64_t size = a.size_of_type(element);
    uint32_t align = align_of(element);
    if (init.kind == SemanticNode::Kind::Zero ||
        init.kind == SemanticNode::Kind::InitializerList) {
        if (a.holds_data_member_pointer(element))
            return refuse("a zero-initialized pointer to data member");
        SymbolIndex memset_symbol = r.unit.memset_symbol();
        if (!memset_symbol)
            return refuse("no memset");
        Signature clear;
        clear.result(Scalar::Ptr);
        clear.parameter(Scalar::Ptr);
        clear.parameter(Scalar::I32);
        clear.parameter(Scalar::U64);
        const std::array<Value, 3> arguments = {
            first, b->to_piece(b->integer(vir::Type::I32, 0), Scalar::I32),
            op(Binary::Mul, count, word(size))};
        b->call(b->symbol_address(memset_symbol.index), clear, arguments.data(),
                3, Scalar::Ptr, true);
        /* the listed elements in order, the rest zero */
        if (init.kind == SemanticNode::Kind::InitializerList)
            return initialize({.at = first, .align = align}, init.type,
                              created.initialization());
        return true;
    }
    if (init.kind != SemanticNode::Kind::Construct ||
        !init.as<SemanticNode::Kind::Construct>().object())
        return refuse("a new array's initializer of this form");
    /* the elements before the one being constructed, destroyed if it
       throws ([except.ctor]/3) */
    Cleanup so_far;
    bool destructible = cleanup_of(element, first, so_far);
    if (destructible) {
        /* (the front end refuses an allocated type that is an array) */
        if (so_far.step)
            return refuse("a new array of arrays");
        so_far.step = size;
        so_far.built = b->slot(8, 8);
        so_far.eh_only = true;
    }
    Place held = {.address = so_far.built, .scalar = Scalar::I64, .align = 8};
    if (destructible)
        b->store(held, word(0));
    return each_element(first, count, size, false, [&](Value at) {
        allocated = at;
        auto mark = cleanups.size();
        if (destructible) {
            cleanups.append(so_far);
        }
        FullExpression each(*this);
        bool ok = discard(created.initialization()) && each.end();
        forget(mark, [](const Cleanup &c) { return c.eh_only; });
        if (ok && destructible)
            b->store(held, op(Binary::Add, b->load(held), word(1)));
        return ok;
    });
}

/* [expr.new]/22, [abi:array-cookies]: the count, the allocation, the cookie
   before the elements, then their initialization (skipped for a null
   pointer, /20) */
Value Emitter::new_array(const SemanticNode &n)
{
    auto created = n.as<SemanticNode::Kind::NewObject>();
    QualifiedType element = record(n.type).operand;
    Scalar s = Scalar::I64;
    if (!scalar_of(node(created.element_count()).type, s))
        return refused("an array size of what is not an integer");
    Value count = value(created.element_count());
    if (!count)
        return {};
    count = b->convert(count, s, Scalar::U64);
    Value outer = allocated, outer_count = array_count;
    array_count = count;
    /* [expr.new]/28: a placement deallocation function's arguments, kept */
    uint32_t kept_first = saved_first, kept_count = saved_count;
    bool kept = false;
    if (r.exceptions && created.deallocation() && created.initialization() &&
        node(created.allocation()).kind == SemanticNode::Kind::Call &&
        a.semantics
                .items(node(created.allocation())
                           .as<SemanticNode::Kind::Call>()
                           .arguments_first())
                .size() > 1) {
        kept = save_placement(node(created.allocation()));
        if (!kept && *why)
            return {};
    }
    uint32_t own_first = saved_first, own_count = 0;
    if (kept)
        own_count = saved_count;
    Value raw = value(created.allocation());
    saved_first = kept_first;
    saved_count = kept_count;
    if (!raw)
        return {};
    Place result = {
        .address = b->slot(8, 8), .scalar = Scalar::Ptr, .align = 8};
    b->store(result, raw);
    Label done = b->label();
    if (created.may_return_null()) {
        Label made = b->label();
        b->branch_if(truth(raw, Scalar::Ptr), made, done);
        b->place(made);
    }
    Value first = raw;
    if (created.cookie()) {
        Value at_count = raw;
        if (r.target == vir::Target::A64Darwin) {
            b->store({.address = raw, .scalar = Scalar::I64, .align = 8},
                     word(a.size_of_type(element)));
            at_count = b->offset(raw, 8);
        }
        b->store({.address = at_count, .scalar = Scalar::I64, .align = 8},
                 count);
        first = b->offset(raw, static_cast<int64_t>(created.cookie()));
        b->store(result, first);
    }
    if (created.initialization()) {
        /* [expr.new]/25: the elements built are destroyed and the storage
           freed if one's construction throws; with a placement
           deallocation function: not built yet */
        bool freed(created.deallocation()), simple = false;
        if (freed) {
            const SemanticNode &call = node(created.allocation());
            simple = call.kind == SemanticNode::Kind::Call &&
                     a.semantics
                             .nodes(call.as<SemanticNode::Kind::Call>()
                                        .arguments_first())
                             .size() == 1;
        }
        auto mark = cleanups.size();
        if (simple || (freed && kept))
            cleanups.append({.object = raw,
                             .destructor = {},
                             .deallocation = created.deallocation(),
                             .saved_first = own_first,
                             .saved_count = own_count,
                             .elements = count,
                             .eh_only = true});
        if (kept)
            simple = true;
        uint32_t spare = 0;
        uint32_t *unfreed = &spare;
        if (freed && !simple)
            unfreed = &allocations;
        Counted guarded(*unfreed);
        bool built = new_elements(n, element, first, count);
        forget(mark, [](const Cleanup &c) { return c.eh_only; });
        if (!built)
            return {};
    }
    allocated = outer;
    array_count = outer_count;
    if (!b->is_terminated())
        b->branch(done);
    b->place(done);
    return b->load(result);
}

} // namespace cplusplus::codegen::virbuild
