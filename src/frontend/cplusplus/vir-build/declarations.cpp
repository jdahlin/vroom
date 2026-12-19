/* declarations: part of the emitter of one function (function-internal.h) */
#include "function-internal.h"

namespace cplusplus::codegen::virbuild
{

/* [ext:clang_vla] an array whose bound is evaluated here, on the stack
   until its scope is left */
bool Emitter::variable_array(sema::Variable e, QualifiedType t)
{
    if (!inlined.empty())
        return refuse("an asm or variable length array in an always_inline "
                      "function");
    const Type &k = record(t);
    QualifiedType destructible;
    if ((!a.has_variable_bound(k.operand) && !a.size_of_type(k.operand)) ||
        a.emitted_destructor(k.operand, destructible))
        return refuse("a variable length array of these elements");
    if (!evaluate_bounds(t))
        return false;
    Value bytes = bytes_of(t);
    uint32_t align =
        std::max(align_of(k.operand), a.entity_table[e].details().alignment);
    cleanups.append(
        {.object = b->stack_save(), .destructor = {}, .stack = true});
    Value room = bytes;
    if (align > 16)
        room = op(Binary::Add, bytes, word(align));
    Value at = b->stack_allocate(room);
    if (align > 16) {
        Value address = b->convert(at, Scalar::Ptr, Scalar::U64);
        at = b->offset(at, op(Binary::And, op(Binary::Sub, word(0), address),
                              word(align - 1)));
    }
    if (auto_zeroed(a.entity_table[e])) {
        Signature three;
        three.parameter(Scalar::Ptr);
        three.parameter(Scalar::I32);
        three.parameter(Scalar::U64);
        std::array<Value, 3> arguments = {
            at, b->to_piece(b->integer(vir::Type::I32, 0), Scalar::I32), bytes};
        b->call(b->symbol_address(r.unit.memset_symbol().index), three,
                arguments.data(), 3, Scalar::Ptr, false);
    }
    Local l;
    l.entity = e;
    l.object = true;
    l.referee = t;
    l.place = {.address = at, .scalar = Scalar::I8, .align = align};
    locals.append(l);
    describe_indirect(e, at);
    return true;
}

/* the bytes of an object of type t: of a variable length array type, as
   its bounds made them where they were evaluated; no value: not met */
Value Emitter::bytes_of(QualifiedType t)
{
    if (!a.has_variable_bound(t) || record(t).kind != Type::Kind::Array)
        return word(a.size_of_type(t));
    for (size_t i = variable_arrays.size(); i-- > 0;)
        if (variable_arrays[i].type == t.unqualified())
            return b->load({.address = variable_arrays[i].bytes,
                            .scalar = Scalar::U64,
                            .align = 8});
    return {};
}

/* [ext:clang_vla] the bounds of the variably modified type t, evaluated
   here, outermost first, and the bytes of each array type in it kept; one
   met before (named again through a typedef) keeps its own */
bool Emitter::evaluate_bounds(QualifiedType t)
{
    const Type &k = record(t);
    switch (k.kind) {
    case Type::Kind::Pointer:
    case Type::Kind::LvalueReference:
    case Type::Kind::RvalueReference:
    case Type::Kind::PointerToMember:
        return evaluate_bounds(k.operand);
    case Type::Kind::Array:
        break;
    default:
        return true;
    }
    if (!a.has_variable_bound(t) || bytes_of(t))
        return true;
    Value count = word(k.bound);
    if (k.variable_bound) {
        Scalar s = Scalar::I64;
        if (!scalar_of(node(k.variable_bound).type, s))
            return refuse("a variable length array's bound");
        /* (a cleanup of the stack around it is not the bound's) */
        FullExpression bound(*this);
        Value v = value(k.variable_bound);
        if (!v)
            return false;
        count = b->convert(v, s, Scalar::U64);
        if (!bound.end())
            return false;
    }
    /* (kept: the element's bounds may branch) */
    Value counted = b->slot(8, 8);
    Place kept_count = {.address = counted, .scalar = Scalar::U64, .align = 8};
    b->store(kept_count, count);
    if (!evaluate_bounds(k.operand))
        return false;
    Value element = bytes_of(k.operand);
    if (!element)
        return refuse("a variably modified type of these elements");
    Value kept = b->slot(8, 8);
    b->store({.address = kept, .scalar = Scalar::U64, .align = 8},
             op(Binary::Mul, b->load(kept_count), element));
    variable_arrays.append({.type = t.unqualified(), .bytes = kept});
    return true;
}

Value Emitter::variable_size(const SemanticNode &n)
{
    auto variable_size_node = n.as<SemanticNode::Kind::VariableSize>();
    /* (sizeof a type-id that writes the bounds evaluates them) */
    if (!evaluate_bounds(variable_size_node.array()))
        return {};
    Value bytes = bytes_of(variable_size_node.array());
    if (!bytes)
        return refused("the size of a variably modified type not declared "
                       "here");
    return bytes;
}

void Emitter::extend_members(SemanticIndex list)
{
    const SemanticNode &x = node(list);
    /* (op 1: from parentheses, which extend nothing) */
    if (x.kind != SemanticNode::Kind::InitializerList || x.op)
        return;
    NodeList items = a.semantics.nodes(
        x.as<SemanticNode::Kind::InitializerList>().elements_first());
    for (uint32_t i = 0;
         i < x.as<SemanticNode::Kind::InitializerList>().elements_count();
         i++) {
        if (node(items[i]).kind != SemanticNode::Kind::BindReference) {
            extend_members(items[i]);
            continue;
        }
        SemanticIndex target =
            node(items[i]).as<SemanticNode::Kind::BindReference>().operand();
        SemanticIndex whole = bound_temporary(target);
        if (node(whole).category == ValueCategory::Prvalue)
            target = whole;
        extended_members.append(target);
    }
}

bool Emitter::take_extended(SemanticIndex index)
{
    if (index == extending) {
        extending = {};
        return true;
    }
    for (SemanticIndex i : extended_members)
        if (i == index)
            return true;
    return false;
}

/* a slot for e, a scalar or a reference, in scope from now */
void Emitter::debug_event(uint32_t kind, uint32_t payload)
{
    /* (an inlined body's are not the function's) */
    if (r.has_locations && !nodebug_inline && inlined.empty())
        r.named_blocks.debug_events.push(kind << 28 | payload);
}

void Emitter::describe(const Local &l)
{
    /* (an inlined body's are not the function's) */
    if (!l.entity || !inlined.empty())
        return;
    uint32_t symbol = 0;
    if (r.has_variables)
        symbol = r.unit.variable_of(l.entity.value());
    if (symbol)
        debug_event(::codegen::gen::DebugEvent::Local, symbol);
    b->describe(l.place.address, symbol, r.keep_variables);
}

void Emitter::describe_indirect(EntityIndex e, Value address)
{
    /* (above -O0 it has no location, as the walker's) */
    if (!e)
        return;
    uint32_t symbol = 0;
    if (r.has_variables)
        symbol = r.unit.variable_of(a.declared_of(e));
    if (symbol)
        debug_event(::codegen::gen::DebugEvent::Local, symbol);
    if (!r.keep_variables)
        return;
    Place held = {.address = b->slot(8, 8), .scalar = Scalar::Ptr, .align = 8};
    b->describe(held.address, symbol, true, true);
    b->store(held, address);
}

/* the bytes, alignment and kind (an object, or a scalar piece s) of the slot
   of a variable e of type t; the coroutine's destroy function finds its
   parameter copies by them */
bool Emitter::local_footprint(Optional<sema::Declared> e, QualifiedType t,
                              uint64_t &size, uint32_t &align, bool &object,
                              Scalar &s)
{
    s = Scalar::I64;
    Type::Kind k = record(t).kind;
    /* [dcl.align]: an alignment-specifier (or aligned attribute) of the
       variable's own, never below its type's */
    uint32_t requested = 0;
    if (e)
        requested = a.entity_table[*e].details().alignment;
    object = in_memory(t) || k == Type::Kind::Array;
    if (object) {
        size = a.size_of_type(t);
        /* [ext:gnu_zero_length_array] an object of no bytes */
        /* (also a class, complete here, of only such arrays) */
        if (!size && (k == Type::Kind::ClassType ||
                      (k == Type::Kind::Array && record(t).bound_known)))
            size = 1;
        if (!size)
            return refuse("an object of an incomplete or variable size");
        align = align_of(t);
        common::keep_max(align, requested);
        return true;
    }
    if (!piece_of(t, s) && !atomic_of(t, s))
        return refuse("a variable that is not a scalar");
    size = ::codegen::gen::scalar_size(s);
    align = static_cast<uint32_t>(size);
    common::keep_max(align, requested);
    return true;
}

bool Emitter::add_local(Optional<sema::Declared> e, QualifiedType t, Local &l)
{
    uint64_t size = 0;
    uint32_t align = 1;
    bool object = false;
    Scalar s = Scalar::I64;
    if (!local_footprint(e, t, size, align, object, s))
        return false;
    if (object) {
        l.entity = e;
        l.object = true;
        l.referee = t;
        stack_object = true;
        l.place = {.address = local_slot(size, align),
                   .scalar = Scalar::I8,
                   .align = align};
        locals.append(l);
        describe(l);
        return true;
    }
    l.entity = e;
    l.reference = referee_of(t, l.referee);
    l.place = {.address = local_slot(size, align),
               .scalar = s,
               .align = align,
               .is_volatile = !l.reference && t.cv().has(cv_volatile)};
    locals.append(l);
    describe(l);
    return true;
}

void Emitter::register_destructor(const StaticGuard &g, uint32_t destroyer,
                                  Value object)
{
    Signature registration;
    registration.result(Scalar::I32);
    for (int i = 0; i < 3; i++)
        registration.parameter(Scalar::Ptr);
    const std::array<Value, 3> arguments = {
        b->symbol_address(destroyer), object, b->symbol_address(g.dso_handle)};
    b->call(b->symbol_address(g.atexit), registration, arguments.data(), 3,
            Scalar::I32, true);
}

/* [class.temporary]/6: the reference bindings of a static's initializer
   whose temporaries live as long as it: the initializer itself, or a
   reference member's in its braced list */
void Emitter::static_extensions(SemanticIndex index)
{
    if (!index)
        return;
    const SemanticNode &n = node(index);
    if (n.kind == SemanticNode::Kind::BindReference) {
        static_bindings.append(index);
        return;
    }
    /* (op 1: from parentheses, which extend nothing) */
    if (n.kind != SemanticNode::Kind::InitializerList)
        return;
    auto list = n.as<SemanticNode::Kind::InitializerList>();
    if (list.parenthesized())
        return;
    NodeList items = a.semantics.nodes(list.elements_first());
    for (uint32_t i = 0; i < list.elements_count(); i++)
        static_extensions(items[i]);
}

/* [dcl.init.list]/6: the compound literal that is the backing array of a
   std::initializer_list initialized by init, or 0 */
SemanticIndex Emitter::static_backing_literal(SemanticIndex init) const
{
    if (!init)
        return {};
    if (node(init).kind == SemanticNode::Kind::BindReference)
        init = node(init).as<SemanticNode::Kind::BindReference>().operand();
    const SemanticNode &list = node(init);
    if (list.kind != SemanticNode::Kind::InitializerList ||
        list.as<SemanticNode::Kind::InitializerList>().elements_count() != 2 ||
        record(list.type).kind != Type::Kind::ClassType)
        return {};
    const SemanticNode &first = node(a.semantics.nodes(
        list.as<SemanticNode::Kind::InitializerList>().elements_first())[0]);
    if (first.kind != SemanticNode::Kind::Conversion ||
        node(first.as<SemanticNode::Kind::Conversion>().operand()).kind !=
            SemanticNode::Kind::CompoundLiteral)
        return {};
    return first.as<SemanticNode::Kind::Conversion>().operand();
}

/* the next object of static storage the initialization makes, in the order
   the C lowering made their symbols */
Value Emitter::next_static_temporary(uint32_t &destroyer, SemanticIndex n,
                                     bool backing)
{
    const StaticGuard &g = *static_context;
    StaticTemporary made;
    if (r.static_temporaries) {
        if (!r.unit.static_temporary(static_variable.value(), n, backing,
                                     static_taken, &made))
            return refused("a static's temporary without a symbol");
        static_taken++;
    } else if (static_taken >= g.temporaries.size()) {
        return refused("a static's temporary without a symbol");
    } else {
        made = g.temporaries[static_taken++];
    }
    const StaticTemporary &t = made;
    destroyer = t.destroyer;
    if (g.temporary_per_thread)
        return b->thread_address(t.symbol, g.temporary_model);
    return b->symbol_address(t.symbol);
}

/* [class.temporary]/6: the prvalue bound, made in a static temporary */
Value Emitter::static_bound(SemanticIndex bound)
{
    const StaticGuard &g = *static_context;
    const SemanticNode &o = node(bound);
    /* (its destructor comes from its type, below) */
    uint32_t made_destroyer = 0;
    Value address = next_static_temporary(made_destroyer, bound, false);
    if (!address)
        return {};
    Scalar s = Scalar::I64;
    uint32_t align = align_of(o.type);
    if (in_memory(o.type) || record(o.type).kind == Type::Kind::Array) {
        if (!initialize({.at = address, .align = align}, o.type, bound))
            return {};
    } else if (scalar_of(o.type, s)) {
        Value v = value(bound);
        if (!v)
            return {};
        b->store({.address = address, .scalar = s, .align = align}, v);
    } else {
        return refused("a guarded static reference");
    }
    QualifiedType element;
    if (EntityIndex d = a.index_of(a.emitted_destructor(o.type, element))) {
        SymbolIndex destroyer = r.unit.special_symbol_of(a.function_of(d));
        if (record(o.type).kind != Type::Kind::ClassType || !destroyer ||
            !g.atexit || !g.dso_handle)
            return refused("a static's destructor without a registration");
        register_destructor(g, destroyer.index, address);
    }
    return address;
}

/* [dcl.init.ref], [class.temporary]/6: the reference at object bound, a
   prvalue in the static temporary the symbol names */
bool Emitter::static_reference(SemanticIndex init, Value object)
{
    SemanticIndex bound = init;
    if (node(bound).kind == SemanticNode::Kind::BindReference)
        bound = node(bound).as<SemanticNode::Kind::BindReference>().operand();
    Value address;
    if (node(bound).category != ValueCategory::Prvalue) {
        /* [class.temporary]/6: a temporary extended through a member lives
           as the static does, which a frame slot would not */
        SemanticIndex root = bound;
        bool member = false;
        for (;;) {
            SemanticNode::Kind k = node(root).kind;
            if (k == SemanticNode::Kind::Member ||
                k == SemanticNode::Kind::Conversion) {
                member = member || k == SemanticNode::Kind::Member;
                if (k == SemanticNode::Kind::Member)
                    root = node(root).as<SemanticNode::Kind::Member>().object();
                else
                    root = node(root)
                               .as<SemanticNode::Kind::Conversion>()
                               .operand();
                continue;
            }
            /* a cast of the temporary to a reference: *(T *)&prvalue */
            if (k == SemanticNode::Kind::Indirection) {
                SemanticIndex p =
                    node(root).as<SemanticNode::Kind::Indirection>().operand();
                while (node(p).kind == SemanticNode::Kind::Conversion) {
                    SemanticIndex of =
                        node(p).as<SemanticNode::Kind::Conversion>().operand();
                    if (!of)
                        break;
                    p = of;
                }
                SemanticIndex taken = {};
                if (node(p).kind == SemanticNode::Kind::Address)
                    taken = node(p).as<SemanticNode::Kind::Address>().operand();
                if (taken) {
                    root = taken;
                    continue;
                }
            }
            break;
        }
        if (member && node(root).category == ValueCategory::Prvalue &&
            record(node(root).type).kind == Type::Kind::ClassType)
            return refuse(
                "a temporary extended through a member at static storage");
        address = reference(init);
    } else {
        address = static_bound(bound);
    }
    if (!address)
        return false;
    b->store({.address = object, .scalar = Scalar::Ptr, .align = 8}, address);
    return true;
}

/* the backing arrays of the std::initializer_lists init initializes, the
   lists of a list too: they live as the static does ([class.temporary]/6) */
void Emitter::collect_static_literals(SemanticIndex init)
{
    if (SemanticIndex own = static_backing_literal(init))
        static_literals.append(own);
    while (init && (node(init).kind == SemanticNode::Kind::Conversion ||
                    node(init).kind == SemanticNode::Kind::BindReference))
        init = node(init).children()[0];
    if (!init || node(init).kind != SemanticNode::Kind::InitializerList)
        return;
    auto list = node(init).as<SemanticNode::Kind::InitializerList>();
    uint32_t count = list.elements_count();
    NodeList items = a.semantics.nodes(list.elements_first());
    for (uint32_t i = 0; i < count; i++)
        collect_static_literals(items[i]);
}

/* the initialization of static variable n at object, its guard aborted by an
   exception (aborted: none if 0), and its destructor's registration */
bool Emitter::static_object(sema::Variable variable, SemanticIndex init,
                            const StaticGuard &g, Value object, Value aborted,
                            bool constant, Optional<sema::Function> destructor,
                            Scalar s)
{
    const Entity &x = a.entity_table[variable];
    if (!constant) {
        bool aborting = aborted.id != 0;
        /* (below the initializer's temporaries, which unwind first) */
        auto mark = cleanups.size();
        if (aborting)
            cleanups.append({.object = aborted, .abort = g.abort});
        FullExpression initializer(*this);
        uint32_t align = align_of(x.type);
        common::keep_max(align, x.details().alignment);
        QualifiedType referee;
        /* (a static in this one's initializer has its own) */
        Optional<const StaticGuard &> outer_context = static_context;
        uint32_t outer_taken = static_taken;
        OwnedArray<SemanticIndex> outer_literals(std::move(static_literals));
        OwnedArray<SemanticIndex> outer_bindings(std::move(static_bindings));
        Optional<sema::Variable> outer_variable = static_variable;
        static_variable = variable;
        static_context = g;
        static_taken = 0;
        static_literals.clear();
        collect_static_literals(init);
        static_bindings.clear();
        static_extensions(static_root);
        if (referee_of(x.type, referee)) {
            if (!static_reference(init, object))
                return false;
        } else if (in_memory(x.type) ||
                   record(x.type).kind == Type::Kind::Array) {
            if (!initialize({.at = object, .align = align}, x.type, init))
                return false;
        } else {
            Value v = value(init);
            if (!v)
                return false;
            b->store({.address = object,
                      .scalar = s,
                      .align = align,
                      .is_volatile = x.type.cv().has(cv_volatile)},
                     v);
        }
        uint32_t taken = static_taken;
        static_variable = outer_variable;
        static_context = outer_context;
        static_taken = outer_taken;
        static_literals = std::move(outer_literals);
        static_bindings = std::move(outer_bindings);
        if (!r.static_temporaries && taken != g.temporaries.size())
            return refuse("a static class initialized by a list");
        if (!initializer.end())
            return false;
        if (aborting) {
            if (cleanups.size() != mark + 1)
                return refuse("a static's initializer that leaves an object");
            cleanups.resize(mark);
        }
    }
    if (destructor && !x.gnu_flags.has(GnuFlag::NoDestroy)) {
        uint32_t destroyer = g.array_destroyer;
        Value destroyed = b->integer(vir::Type::Ptr, 0);
        if (record(x.type).kind == Type::Kind::ClassType) {
            destroyer = r.unit.special_symbol_of(destructor.value()).index;
            destroyed = object;
        }
        if (!destroyer || !g.atexit || !g.dso_handle)
            return refuse("a static's destructor without a registration");
        register_destructor(g, destroyer, destroyed);
    }
    return true;
}

/* [stmt.dcl]/3 of one thread's object: no concurrent initialization, a
   thread-local guard set once the object is made, as clang */
bool Emitter::thread_static(const SemanticNode &n, const StaticGuard &g,
                            uint32_t object_symbol, bool constant,
                            Optional<sema::Function> destructor, Scalar s)
{
    auto declared = n.as<SemanticNode::Kind::DeclarationStatement>();
    /* (the guard is this unit's own: local-exec unless the output needs
       more, as the object) */
    ThreadAccess access;
    if (!r.unit.thread_access(n.declared_a(), &access) || access.wrapper)
        return refuse("a thread-local static without a symbol");
    Place guard = {.address = b->thread_address(g.guard, access.model),
                   .scalar = Scalar::U8,
                   .align = 1};
    Label unmade = b->label(), done = b->label();
    b->branch_if(truth(b->load(guard), Scalar::U8), done, unmade);
    b->place(unmade);
    Value object = b->thread_address(object_symbol, access.model);
    if (!static_object(n.variable_a(), declared.initializer(), g, object, {},
                       constant, destructor, s))
        return false;
    b->store(guard, b->integer(vir::Type::I32, 1));
    b->branch(done);
    b->place(done);
    return true;
}

/* [stmt.dcl]/3, [abi:guards]: initialized once, the first time control
   passes: the guard's first byte read with acquire semantics, then
   __cxa_guard_acquire, the initialization, the destructor's registration
   ([basic.start.term]/3) and __cxa_guard_release; an exception leaving the
   initialization calls __cxa_guard_abort ([stmt.dcl]/3) */
bool Emitter::guarded_static(const SemanticNode &n)
{
    auto declared = n.as<SemanticNode::Kind::DeclarationStatement>();
    const Entity &x = a.entity_table[n.declared_a()];
    QualifiedType element, referee;
    Optional<sema::Function> destructor = a.emitted_destructor(x.type, element);
    /* [impl.clang] no_destroy: no registration of the destructor */
    if (x.gnu_flags.has(GnuFlag::NoDestroy))
        destructor = {};
    bool constant =
        constants.static_initialized(n.declared_a(), declared.initializer());
    Type::Kind k = record(x.type).kind;
    Scalar s = Scalar::I64;
    bool reference = referee_of(x.type, referee);
    bool object_like = in_memory(x.type) || k == Type::Kind::Array;
    if (!constant && !reference && !object_like && !scalar_of(x.type, s))
        return refuse("a static of this type with dynamic initialization");
    StaticGuard g;
    bool per_thread = x.c11_thread_local || x.cxx_thread_local;
    if (!guard_of(n.declared_a(), &g))
        return refuse("a static local without a guard");
    SymbolIndex object_symbol = r.unit.symbol_of(n.declared_a());
    if (!object_symbol)
        return refuse("a static local without a symbol");
    /* (a local static's reference members extend nothing) */
    static_root = {};
    if (reference)
        static_root = declared.initializer();
    if (per_thread)
        return thread_static(n, g, object_symbol.index, constant, destructor,
                             s);
    Value guard = b->symbol_address(g.guard);
    /* (the four bytes the first is in: this little-endian) */
    Value seen =
        b->atomic_load({.address = guard, .scalar = Scalar::I32, .align = 4});
    Value first = b->binary(Binary::And, seen, b->integer(vir::Type::I32, 0xff),
                            false, false);
    Label unmade = b->label(), mine = b->label(), done = b->label();
    b->branch_if(first, done, unmade);
    b->place(unmade);
    Signature acquire;
    acquire.result(Scalar::I32);
    acquire.parameter(Scalar::Ptr);
    Value acquired = b->call(b->symbol_address(g.acquire), acquire, &guard, 1,
                             Scalar::I32, true);
    b->branch_if(acquired, mine, done);
    b->place(mine);
    Value object = b->symbol_address(object_symbol.index);
    Value aborted;
    if (r.exceptions && g.abort)
        aborted = guard;
    if (!static_object(n.variable_a(), declared.initializer(), g, object,
                       aborted, constant, destructor, s))
        return false;
    Signature release;
    release.parameter(Scalar::Ptr);
    b->call(b->symbol_address(g.release), release, &guard, 1, Scalar::Ptr,
            false);
    b->branch(done);
    b->place(done);
    return true;
}

/* [ext:gnu_attributes] cleanup: the function is called with the variable's
   address when its scope is left, before its destructor */
bool Emitter::attribute_cleanup(sema::Variable variable,
                                sema::Function function)
{
    if ((variable == named_return && named_return) ||
        (!inlined.empty() && inlined.back().named == variable))
        return refuse("a cleanup attribute on a named return object");
    const Entity &f = a.entity_table[function];
    if (!tries.empty() && !function_cannot_throw(f))
        return refuse("a cleanup function that may throw");
    SymbolIndex symbol = r.unit.symbol_of(function);
    if (!symbol)
        return refuse("a cleanup function without a symbol");
    Value object;
    for (size_t i = locals.size(); i-- > 0 && !object;)
        if (locals[i].entity == variable)
            object = locals[i].place.address;
    if (!object)
        return refuse("a variable with a cleanup attribute");
    cleanups.append({.object = object,
                     .destructor = {},
                     .function_throws = !function_cannot_throw(f),
                     .function = symbol.index});
    return true;
}

bool Emitter::declaration(const SemanticNode &n)
{
    if (!declared_variable(n))
        return false;
    const Entity &x = a.entity_table[n.declared_a()];
    if (!x.automatic_variable() || !x.details().gnu_cleanup)
        return true;
    return attribute_cleanup(n.variable_a(),
                             a.function_of(x.details().gnu_cleanup));
}

bool Emitter::declared_variable(const SemanticNode &n)
{
    auto declared = n.as<SemanticNode::Kind::DeclarationStatement>();
    const Entity &x = a.entity_table[n.declared_a()];
    /* [ext:clang_vla] a typedef or alias of a variably modified type
       evaluates its bounds here */
    if (x.kind == Entity::Kind::TypedefName)
        return evaluate_bounds(x.type);
    if (x.kind != Entity::Kind::Variable)
        return refuse("a declaration that is not of a variable");
    if (!x.automatic) {
        /* [stmt.dcl]/3: a static initialized before the program runs and
           never destroyed has no code: its symbol holds its value */
        QualifiedType element;
        bool destroyed = a.emitted_destructor(x.type, element).has_value();
        /* [impl.clang] no_destroy: no registration of the destructor */
        if (x.gnu_flags.has(GnuFlag::NoDestroy))
            destroyed = false;
        bool needs_code =
            destroyed || !constants.static_initialized(n.declared_a(),
                                                       declared.initializer());
        /* (one no path reaches has no guard, as clang makes none) */
        return !needs_code || b->is_terminated() || guarded_static(n);
    }
    if (a.variable_length_array(x.type)) {
        if (x.details().gnu_cleanup)
            return refuse("a variable with a cleanup attribute");
        if (declared.initializer())
            return refuse("an initialized variable length array");
        return variable_array(n.variable_a(), x.type);
    }
    if (a.has_variable_bound(x.type) && !evaluate_bounds(x.type))
        return false;
    /* [basic.scope.pdecl]/1: the variable is in scope in its own
       initializer */
    Local l;
    if (!add_local(n.declared_a(), x.type, l))
        return false;
    bool inline_named =
        !inlined.empty() && inlined.back().named == n.declared_a();
    bool named =
        inline_named || (named_return && n.variable_a() == named_return);
    QualifiedType returned;
    /* destroyed if an exception leaves, not on return */
    EntityIndex unwound;
    if (named && r.exceptions)
        unwound = a.index_of(a.emitted_destructor(x.type, returned));
    if (unwound && record(x.type).kind != Type::Kind::ClassType)
        return refuse("a named return object an exception would destroy");
    if (inline_named ||
        (named && result_argument.passing.kind == Passing::Kind::Result)) {
        Value object = result_object;
        if (inline_named)
            object = inlined.back().result.address;
        /* (the caller's buffer has the type's alignment alone) */
        if (l.place.align > align_of(x.type))
            return refuse("an over-aligned named return object");
        locals.back().place.address = object;
        l.place.address = object;
    }
    if (named)
        named_object = {.at = l.place.address, .align = l.place.align};
    /* (an object is zeros before its constructor too, as clang) */
    bool zeroed = auto_zeroed(x);
    if (zeroed && l.object) {
        uint64_t size = a.size_of_type(x.type);
        if (size)
            b->fill(l.place.address, l.place.align, 0, size);
    } else if (zeroed && !declared.initializer()) {
        b->store(l.place, b->convert(b->integer(vir::Type::I32, 0), Scalar::I32,
                                     l.place.scalar));
    }
    if (l.object) {
        Address at = {.at = l.place.address, .align = l.place.align};
        if (declared.initializer()) {
            FullExpression initializer(*this);
            extended_members.clear();
            extend_members(declared.initializer());
            extend_arrays = true;
            bool ok = initialize(at, x.type, declared.initializer());
            extend_arrays = false;
            extended_members.clear();
            if (!ok || !initializer.end())
                return false;
        }
        /* (no initializer: [dcl.init]/7.3, nothing is done; a constructor
           that runs is a construct node) */
        QualifiedType element;
        Optional<sema::Function> d = a.emitted_destructor(x.type, element);
        if (d && named && !named_inner) {
            named_destroyed = true;
            named_destructor = d;
        }
        Cleanup c;
        if (d && named && named_inner && cleanup_of(x.type, at.at, c)) {
            /* (not on the return, which has built it in the result) */
            named_flag = b->slot(1, 1);
            temporary_flags.append(named_flag);
            b->store({.address = named_flag, .scalar = Scalar::U8, .align = 1},
                     b->integer(vir::Type::I32, 1));
            c.flag = named_flag;
            named_pad_flag = b->slot(1, 1);
            temporary_flags.append(named_pad_flag);
            b->store(
                {.address = named_pad_flag, .scalar = Scalar::U8, .align = 1},
                b->integer(vir::Type::I32, 1));
            pad_flags.append({.normal = named_flag.id, .pad = named_pad_flag});
            cleanups.append(c);
        } else if ((unwound || !named) && cleanup_of(x.type, at.at, c)) {
            c.eh_only = named;
            cleanups.append(c);
        }
        return true;
    }
    if (!declared.initializer())
        return true;
    /* ([class.temporary]/6: a temporary a reference binds to lives on: no
       full-expression for one) */
    if (l.reference) {
        SemanticIndex target = declared.initializer();
        if (node(target).kind == SemanticNode::Kind::BindReference)
            target =
                node(target).as<SemanticNode::Kind::BindReference>().operand();
        /* (a subobject bound extends the whole temporary) */
        SemanticIndex whole = bound_temporary(target);
        if (node(whole).category == ValueCategory::Prvalue)
            target = whole;
        const SemanticNode &o = node(target);
        /* the temporary bound is extended and the others of the
           initializer are not; a call's result extends none */
        if ((o.category == ValueCategory::Prvalue &&
             (in_memory(o.type) || record(o.type).kind == Type::Kind::Array)) ||
            o.kind == SemanticNode::Kind::Call) {
            FullExpression initializer(*this);
            extending = target;
            extend_arrays = o.kind != SemanticNode::Kind::Call;
            Value bound = reference(declared.initializer());
            extend_arrays = false;
            bool missed(extending);
            extending = {};
            if (!bound)
                return false;
            QualifiedType element;
            if (missed && o.category == ValueCategory::Prvalue &&
                a.emitted_destructor(o.type, element))
                return refuse("a temporary with a destructor");
            b->store(l.place, bound);
            return initializer.end();
        }
        /* (what is bound is no temporary of its own: those of the
           initializer end with it) */
        FullExpression initializer(*this);
        Value bound = reference(declared.initializer());
        if (!bound)
            return false;
        b->store(l.place, bound);
        return initializer.end();
    }
    FullExpression initializer(*this);
    Value v = value(declared.initializer());
    if (!v)
        return false;
    b->store(l.place, v);
    return initializer.end();
}

bool Emitter::condition(SemanticIndex index, Label if_true, Label if_false)
{
    if (node(index).kind == SemanticNode::Kind::ConditionDeclaration) {
        /* [stmt.pre]/5: the variable, then the condition on it */
        const SemanticNode &d = node(index);
        auto declared = d.as<SemanticNode::Kind::ConditionDeclaration>();
        if (!declaration(node(declared.declaration())))
            return false;
        index = declared.condition();
    }
    const SemanticNode &n = node(index);
    Scalar s = Scalar::I64;
    if (!scalar_of(n.type, s))
        return refuse("a condition that is not a scalar");
    uint64_t folded = 0;
    if (folded_comparison(index, folded)) {
        if (folded)
            b->branch(if_true);
        else
            b->branch(if_false);
        return true;
    }
    if (node(index).kind == SemanticNode::Kind::LogicalAnd ||
        node(index).kind == SemanticNode::Kind::LogicalOr)
        return logical_condition(index, if_true, if_false);
    /* (a condition inside an expression is part of that one) */
    if (full_expression) {
        Value part = value(index);
        if (!part)
            return false;
        b->branch_if(truth(part, s), if_true, if_false);
        return true;
    }
    FullExpression whole(*this);
    Value v = value(index);
    if (!v)
        return false;
    v = truth(v, s);
    if (!whole.end())
        return false;
    b->branch_if(v, if_true, if_false);
    return true;
}

/* a && b or a || b as a condition: each operand branches to the targets, as clang, instead of
   a bool temporary tested after (heapsort's j < ir && ra[j] < ra[j + 1]); temporaries the
   operands made are destroyed once, where the two paths meet on that bool */
bool Emitter::logical_condition(SemanticIndex index, Label if_true,
                                Label if_false)
{
    if (full_expression)
        return branch_on(index, if_true, if_false);
    FullExpression whole(*this);
    const size_t mark = cleanups.size();
    Label yes = b->label(), no = b->label();
    if (!branch_on(index, yes, no))
        return false;
    if (cleanups.size() == mark) {
        b->place(yes);
        b->branch(if_true);
        b->place(no);
        b->branch(if_false);
        return whole.end();
    }
    Label done;
    Place slot;
    temporary(Scalar::Bool, done, slot);
    b->place(yes);
    b->store(slot, b->integer(vir::Type::I32, 1));
    b->branch(done);
    b->place(no);
    b->store(slot, b->integer(vir::Type::I32, 0));
    b->branch(done);
    b->place(done);
    Value v = b->load(slot);
    if (!whole.end())
        return false;
    b->branch_if(v, if_true, if_false);
    return true;
}

/* operand n of a condition, inside its full-expression: && and || branch on each operand
   ([expr.log.and], [expr.log.or]: the second only when the first does not decide) */
bool Emitter::branch_on(SemanticIndex index, Label if_true, Label if_false)
{
    const SemanticNode &n = node(index);
    if (n.kind == SemanticNode::Kind::LogicalAnd ||
        n.kind == SemanticNode::Kind::LogicalOr) {
        Counted conditionally(branches);
        /* (read before the operands: folding can add semantic nodes and move n) */
        SemanticIndex lhs = {}, rhs = {};
        if (n.kind == SemanticNode::Kind::LogicalAnd) {
            auto both = n.as<SemanticNode::Kind::LogicalAnd>();
            lhs = both.left();
            rhs = both.right();
        } else {
            auto either = n.as<SemanticNode::Kind::LogicalOr>();
            lhs = either.left();
            rhs = either.right();
        }
        Label second = b->label();
        bool first = false;
        if (n.kind == SemanticNode::Kind::LogicalAnd)
            first = branch_on(lhs, second, if_false);
        else
            first = branch_on(lhs, if_true, second);
        if (!first)
            return false;
        b->place(second);
        return branch_on(rhs, if_true, if_false);
    }
    Scalar s = Scalar::I64;
    if (!scalar_of(n.type, s))
        return refuse("a condition that is not a scalar");
    if (uint64_t folded = 0; folded_comparison(index, folded)) {
        if (folded)
            b->branch(if_true);
        else
            b->branch(if_false);
        return true;
    }
    Value v = value(index);
    if (!v)
        return false;
    b->branch_if(truth(v, s), if_true, if_false);
    return true;
}

/* ---- expressions ---- */

/* v as an i32 0 or 1: [conv.bool], a bool already is */
Value Emitter::truth(Value v, Scalar s)
{
    if (s == Scalar::Bool)
        return v;
    Value zero;
    if (s == Scalar::Ptr)
        zero = b->integer(vir::Type::Ptr, 0);
    else if (s == Scalar::F32 || s == Scalar::F64)
        zero = b->floating(v.type, 0);
    else
        zero = b->integer(v.type, 0);
    /* (a NaN is true: fcmp une) */
    return b->compare(Compare::Ne, v, zero, false);
}

bool Emitter::vtable_pointer_stores(const SemanticNode &n)
{
    auto stored = n.as<SemanticNode::Kind::VtablePointerStore>();
    sema::Class k = n.class_b();
    Optional<const DynamicClass &> d = a.dynamic_of(k);
    bool virtual_bases = a.entity_table[k].details().virtual_base_count != 0;
    if (!d || (virtual_bases && !r.variant))
        return refuse("virtual table pointers of a class with virtual bases");
    /* [abi:vtable-ctor]: a base object variant stores what its VTT has,
       the primary pointer first, and finds a group in a virtual base
       through that table's vbase offset */
    bool from_vtt = r.variant == 2 && virtual_bases &&
                    k == a.entity_table[r.function].enclosing;
    Value self = value(stored.object());
    if (!self)
        return false;
    for (uint32_t g = 0; g < d->group_count; g++) {
        const VtableGroup &group = a.vtable_groups[d->first_group + g];
        uint32_t index = UINT32_MAX;
        if (from_vtt)
            index = r.unit.vtt_group(k, g);
        Value point;
        if (index != UINT32_MAX) {
            point = b->load(
                {.address = b->offset(vtt_parameter, int64_t{index} * 8),
                 .scalar = Scalar::Ptr,
                 .align = 8});
        } else {
            int64_t offset = 0;
            SymbolIndex symbol = r.unit.address_point(k, g, &offset);
            if (!symbol)
                return refuse("a virtual table not emitted");
            point = b->offset(b->symbol_address(symbol.index), offset);
        }
        Value where;
        if (from_vtt && group.in_virtual_base) {
            where = vbase_adjusted(self, k, group.in_virtual_base.value());
            if (!where)
                return false;
            where =
                b->offset(where, static_cast<int64_t>(group.offset_in_virtual));
        } else {
            where = b->offset(self, static_cast<int64_t>(group.offset));
        }
        b->store({.address = where, .scalar = Scalar::Ptr, .align = 8}, point);
    }
    uint32_t shared = UINT32_MAX;
    if (from_vtt)
        shared = VtableLayout{a}.primary_virtual_vtt_index(k);
    if (shared != UINT32_MAX) {
        Value point =
            b->load({.address = b->offset(vtt_parameter, int64_t{shared} * 8),
                     .scalar = Scalar::Ptr,
                     .align = 8});
        Value where = vbase_adjusted(
            self, k, VtableLayout{a}.primary_virtual_class(k).value());
        if (!where)
            return false;
        b->store({.address = where, .scalar = Scalar::Ptr, .align = 8}, point);
    }
    return true;
}

} // namespace cplusplus::codegen::virbuild
