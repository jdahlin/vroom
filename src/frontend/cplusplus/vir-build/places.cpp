/* places: part of the emitter of one function (function-internal.h) */
#include "function-internal.h"

namespace cplusplus::codegen::virbuild
{

bool Emitter::discard(SemanticIndex index)
{
    const SemanticNode &n = node(index);
    if (n.kind == SemanticNode::Kind::ThrowException)
        return throw_expression(n);
    if (n.kind == SemanticNode::Kind::Await)
        return await_begin(n) &&
               discard(n.as<SemanticNode::Kind::Await>().resume());
    if (n.category != ValueCategory::Prvalue) {
        /* [impl.clang] a discarded name of a std::type_info object or of
           an internal variable refers to it: clang emits it */
        /* (not in an internal function, which may be dropped with its
           reference) */
        if (n.kind == SemanticNode::Kind::Entity &&
            a.entity_table[r.function].linkage_of_name ==
                Entity::Linkage::External) {
            const Entity &named = a.entity_table[n.declared_a()];
            if (named.kind == Entity::Kind::Variable && !named.automatic &&
                (named.details().typeinfo_of ||
                 named.linkage_of_name == Entity::Linkage::Internal)) {
                SymbolIndex symbol = r.unit.symbol_of(n.declared_a());
                if (symbol)
                    r.unit.keep_symbol(symbol);
            }
            /* (and a function template's specialization, used, is
               defined) */
            if (named.kind == Entity::Kind::Function && named.instantiation) {
                SymbolIndex symbol = r.unit.symbol_of(n.declared_a());
                if (symbol)
                    r.unit.keep_symbol(symbol);
            }
        }
        /* an object of class or array type: its address is evaluated */
        Scalar kept = Scalar::I64;
        if (!scalar_of(n.type, kept)) {
            Address x;
            return address_of(index, x);
        }
        Place p;
        if (!place(index, p))
            return false;
        /* [expr.context]/2: a discarded id-expression, subscript, member
           access or indirection of a volatile scalar is read (as clang) */
        Scalar s = Scalar::I64;
        SemanticIndex last = index;
        while (node(last).kind == SemanticNode::Kind::Binary &&
               static_cast<PreprocessingOpOrPunc>(node(last).op) ==
                   PreprocessingOpOrPunc::Comma)
            last = node(last).as<SemanticNode::Kind::Binary>().right();
        SemanticNode::Kind form = node(last).kind;
        bool read_form = form == SemanticNode::Kind::Indirection ||
                         form == SemanticNode::Kind::Entity ||
                         form == SemanticNode::Kind::Member ||
                         form == SemanticNode::Kind::Subscript;
        if (read_form && p.is_volatile && piece_of(n.type, s))
            b->load(p);
        return true;
    }
    if (n.kind == SemanticNode::Kind::VaArg) {
        /* the list moves past it */
        Address from;
        return va_argument(n, from);
    }
    if (n.kind == SemanticNode::Kind::Construct) {
        if (!n.as<SemanticNode::Kind::Construct>().object()) {
            Address made;
            return materialize(index, made);
        }
        Address x;
        if (!address_of(n.as<SemanticNode::Kind::Construct>().object(), x))
            return false;
        Value vtt =
            subobject_vtt(n.as<SemanticNode::Kind::Construct>().object());
        return !*why && construct(n, x.at, vtt);
    }
    if (n.kind == SemanticNode::Kind::Call && in_memory(n.type))
        return call(n).id != 0;
    if (n.kind == SemanticNode::Kind::DeleteObject)
        return delete_object(n);
    if (n.kind == SemanticNode::Kind::VtablePointerStore)
        return vtable_pointer_stores(n);
    if (n.kind == SemanticNode::Kind::Destroy) {
        Address x;
        if (!address_of(n.as<SemanticNode::Kind::Destroy>().object(), x))
            return false;
        Value vtt = subobject_vtt(n.as<SemanticNode::Kind::Destroy>().object());
        return !*why && destroy(x.at, n.function_b(), vtt);
    }
    if ((vector(n.type) || wide(n.type) ||
         record(n.type).kind == Type::Kind::Complex) &&
        n.kind != SemanticNode::Kind::Assignment &&
        n.kind != SemanticNode::Kind::Comma) {
        Address x;
        return materialize(index, x);
    }
    /* [conv.rval]/1: a discarded class prvalue's temporary */
    if (in_memory(n.type) && (n.kind == SemanticNode::Kind::MemberPointer ||
                              n.kind == SemanticNode::Kind::Conversion ||
                              n.kind == SemanticNode::Kind::InitializerList ||
                              n.kind == SemanticNode::Kind::Conditional)) {
        Address x;
        return materialize(index, x);
    }
    const Type &t = record(n.type);
    Scalar scalar = Scalar::I64;
    if (!scalar_of(n.type, scalar) &&
        (in_memory(n.type) || t.kind == Type::Kind::Array)) {
        /* [expr.comma]/1: both operands, in order */
        if (n.kind == SemanticNode::Kind::Comma)
            return discard(n.as<SemanticNode::Kind::Comma>().left()) &&
                   discard(n.as<SemanticNode::Kind::Comma>().right());
        if (n.kind == SemanticNode::Kind::Zero ||
            n.kind == SemanticNode::Kind::StatementExpression ||
            n.kind == SemanticNode::Kind::InitializerList) {
            Address x;
            return materialize(index, x);
        }
    }
    if (t.kind == Type::Kind::Fundamental &&
        t.fundamental == FundamentalType::Void) {
        if (n.kind == SemanticNode::Kind::Call)
            return call(n).id != 0 || !*why;
        if (n.kind == SemanticNode::Kind::Conversion &&
            n.conversion() == ConversionKind::ToVoid)
            return discard(n.as<SemanticNode::Kind::Conversion>().operand());
        if (n.kind == SemanticNode::Kind::StatementExpression)
            return statement_expression(n, [&] {
                return discard(
                    n.as<SemanticNode::Kind::StatementExpression>().result());
            });
        /* [expr.comma]/1 */
        if (n.kind == SemanticNode::Kind::Comma)
            return discard(n.as<SemanticNode::Kind::Comma>().left()) &&
                   discard(n.as<SemanticNode::Kind::Comma>().right());
        /* [expr.cond]/2: both operands void */
        if (n.kind == SemanticNode::Kind::Conditional &&
            n.as<SemanticNode::Kind::Conditional>().when_true()) {
            Counted conditionally(branches);
            Label then = b->label(), otherwise = b->label(), done = b->label();
            if (!condition(n.as<SemanticNode::Kind::Conditional>().condition(),
                           then, otherwise))
                return false;
            b->place(then);
            if (!discard(n.as<SemanticNode::Kind::Conditional>().when_true()))
                return false;
            b->branch(done);
            b->place(otherwise);
            if (!discard(n.as<SemanticNode::Kind::Conditional>().when_false()))
                return false;
            b->place(done);
            return true;
        }
        /* [expr.type.conv]/2: void() has no effect */
        if (n.kind == SemanticNode::Kind::Constant)
            return true;
        return refuse(semantic_kind_name(n.kind)); // TEMP
    }
    return value(index).id != 0;
}

bool Emitter::place(SemanticIndex index, Place &p)
{
    const SemanticNode &n = node(index);
    switch (n.kind) {
    case SemanticNode::Kind::Assignment:
        return assignment(n, p);
    case SemanticNode::Kind::Increment: {
        auto k = n.increment();
        if (k != IncrementKind::PreIncrement &&
            k != IncrementKind::PreDecrement)
            return refuse("a postfix increment as a glvalue");
        if (wide(n.type)) {
            Address object;
            if (!wide_increment(n, object, none_value))
                return false;
            p = {.address = object.at,
                 .scalar = Scalar::I8,
                 .align = object.align};
            return true;
        }
        return increment(n, p).id != 0;
    }
    default:
        break;
    }
    Scalar s = Scalar::I64;
    if (!scalar_of(n.type, s))
        return refuse("an object that is not a scalar");
    Address x;
    bool is_volatile = n.type.cv().has(cv_volatile);
    if (n.kind == SemanticNode::Kind::Member &&
        a.entity_table[n.declared_b()].bit_field) {
        bits_wanted = true;
        if (!member(n, x))
            return false;
        if (!bit_field_place(n.field_b(), x, s, is_volatile, p))
            return refuse("a bit-field of an odd shape");
        return true;
    }
    if (!address_of(index, x))
        return false;
    p = {.address = x.at,
         .scalar = s,
         .align = x.align,
         .is_volatile = is_volatile};
    return true;
}

/* [class.bit] the place of bit-field m, held as an s, at x, its first byte;
   false: a shape not built */
bool Emitter::bit_field_place(sema::Field m, const Address &x, Scalar s,
                              bool is_volatile, Place &p)
{
    const Entity &f = a.entity_table[m];
    uint64_t at = f.details().bit_offset;
    uint64_t bits = f.details().bit_width;
    uint64_t start = at / 8;
    /* (only the field's own bytes are accessed, [intro.memory]/3) */
    uint64_t bytes = (at % 8 + bits + 7) / 8;
    if (!bits || bits > ::codegen::gen::scalar_size(s) * 8 || bytes > 8)
        return false;
    uint32_t align = 1;
    if (is_volatile) {
        volatile_unit(m, s, start, bytes);
        if ((bytes == 2 || bytes == 4 || bytes == 8) && !(start % bytes) &&
            align_of(a.entity_table[f.enclosing].type) >= bytes)
            align = static_cast<uint32_t>(bytes);
    }
    Value address = x.at;
    if (start != at / 8)
        address = b->offset(x.at, static_cast<int64_t>(start) -
                                      static_cast<int64_t>(at / 8));
    p = {.address = address,
         .scalar = s,
         .align = align,
         .is_volatile = is_volatile,
         .shift = static_cast<uint8_t>(at - start * 8),
         .width = static_cast<uint8_t>(bits),
         .unit = static_cast<uint8_t>(bytes)};
    return true;
}

/* [impl.clang] the bytes [start, start + bytes) a volatile
   bit-field is accessed in: on AAPCS64 its declared type's aligned container
   where no member that is not a bit-field lies in it; else the run of
   adjacent bit-fields ([intro.memory]/3) if that is an integer's size */
void Emitter::volatile_unit(sema::Field m, Scalar s, uint64_t &start,
                            uint64_t &bytes) const
{
    const Entity &f = a.entity_table[m];
    const sema::Class cls = f.enclosing.to_class();
    const Entity &c = a.entity_table[cls];
    uint64_t at = f.details().bit_offset;
    uint64_t end = at + f.details().bit_width;
    if (r.target == vir::Target::A64Linux && !c.details().dynamic) {
        uint64_t size = ::codegen::gen::scalar_size(s);
        uint64_t first = at / (size * 8) * size;
        bool fits =
            end <= (first + size) * 8 && first + size <= a.size_of_type(c.type);
        for (sema::Field other : cls.members()) {
            const Entity &o = a.entity_table[other];
            if (!o.bit_field && o.details().offset < first + size &&
                o.details().offset + a.size_of_type(o.type) > first)
                fits = false;
            /* [intro.memory]/3: a zero-width one ends the location */
            if (o.bit_field && !o.details().bit_width &&
                o.details().bit_offset > first * 8 &&
                o.details().bit_offset < (first + size) * 8)
                fits = false;
        }
        if (fits) {
            start = first;
            bytes = size;
            return;
        }
    }
    /* a union's members overlap: no run; the field's bytes rounded up to
       an integer's size, where the union holds that */
    if (c.union_) {
        uint64_t whole = std::bit_ceil(bytes);
        if (start + whole <= a.size_of_type(c.type))
            bytes = whole;
        return;
    }
    uint64_t low = 0, high = 0;
    bool found = false;
    for (sema::Field other : cls.members()) {
        const Entity &o = a.entity_table[other];
        if (!o.bit_field || !o.details().bit_width) {
            if (found)
                break;
            high = 0;
            continue;
        }
        if (!high)
            low = o.details().bit_offset / 8;
        high = (o.details().bit_offset + o.details().bit_width + 7) / 8;
        found = found || other == m;
    }
    if (found && (high - low == 1 || high - low == 2 || high - low == 4 ||
                  high - low == 8)) {
        start = low;
        bytes = high - low;
    }
}

uint64_t Emitter::copy_size(QualifiedType t) const
{
    const Type &k = record(t);
    if (k.kind != Type::Kind::ClassType)
        return a.size_of_type(t);
    /* [intro.object]/8: an empty class's byte may be another object's;
       [abi:pod]: a base subobject's tail padding a derived class's member */
    if (a.empty_class(a.class_of(k.entity)))
        return 0;
    return a.entity_table[k.entity].details().data_size;
}

bool Emitter::thread_object(sema::Variable e, Value &at, bool &wrapped)
{
    ThreadAccess access;
    if (!r.unit.thread_access(a.declared_of(e), &access))
        return refuse("a thread-local variable without a symbol");
    wrapped = access.wrapper != 0;
    if (!access.wrapper) {
        at = b->thread_address(access.symbol, access.model);
        return true;
    }
    /* [basic.stc.thread]: the wrapper runs the initialization, which may
       throw */
    Signature wrapper;
    wrapper.result(Scalar::Ptr);
    Label pad;
    if (r.exceptions && !unwind_pad(pad))
        return refuse("a call that may throw where an exception needs a "
                      "landing pad");
    b->unwind_to(pad);
    at = b->call(b->symbol_address(access.wrapper), wrapper, Scalar::Ptr, true);
    b->unwind_to({});
    return true;
}

bool Emitter::address_of(SemanticIndex index, Address &x)
{
    if (Optional<const Saved &> kept = saved_node(index);
        kept && kept->address.at) {
        x = kept->address;
        return true;
    }
    const SemanticNode &n = node(index);
    /* [expr.await]: a glvalue await_resume gives; [dcl.fct.def.coroutine]/5:
       the promise */
    if (n.kind == SemanticNode::Kind::Await)
        return await_begin(n) &&
               address_of(n.as<SemanticNode::Kind::Await>().resume(), x);
    if (n.kind == SemanticNode::Kind::CoroutinePromise && in_coroutine) {
        x = {.at = promise_address, .align = align_of(n.type)};
        return true;
    }
    if (n.kind == SemanticNode::Kind::Conversion &&
        n.conversion() == ConversionKind::TypeIdentification) {
        /* [expr.typeid]/3, [abi:vtable-components]: the std::type_info of
           the most derived object is the virtual table's typeinfo pointer,
           the word before its first virtual function; (a null glvalue's
           std::bad_typeid is not thrown yet) */
        Address object;
        if (!address_of(n.as<SemanticNode::Kind::Conversion>().operand(),
                        object))
            return false;
        Value table =
            b->load({.address = object.at, .scalar = Scalar::Ptr, .align = 8});
        Value info = b->load({.address = b->offset(table, int64_t{-8}),
                              .scalar = Scalar::Ptr,
                              .align = 8});
        x = {.at = info, .align = 8};
        return true;
    }
    switch (n.kind) {
    case SemanticNode::Kind::Entity: {
        sema::Declared e = n.declared_a();
        for (size_t i = locals.size(); i-- > 0;) {
            const Local &l = locals[i];
            if (l.entity != e)
                continue;
            if (!l.reference || l.object) {
                x = {.at = l.place.address, .align = l.place.align};
                return true;
            }
            /* [expr.prim.id.unqual]/2: a reference names the object it
               refers to */
            x = {.at = b->load(l.place), .align = align_of(l.referee)};
            return true;
        }
        const Entity &v = a.entity_table[e];
        if (n.op || v.automatic ||
            (v.kind != Entity::Kind::Variable &&
             v.kind != Entity::Kind::Function))
            return refuse("a name of an object that is not a local scalar");
        /* [basic.def.odr]/4: a reference usable in constant expressions
           is not odr-used: its name is the object it is bound to */
        if (v.kind == Entity::Kind::Variable)
            if (SemanticIndex referent =
                    constants.constant_reference_referent(e))
                return address_of(referent, x);
        /* a wrapper returns what a reference refers to */
        bool wrapped = false;
        if (v.kind == Entity::Kind::Variable &&
            (v.c11_thread_local || v.cxx_thread_local)) {
            if (!thread_object(a.variable_of(e), x.at, wrapped))
                return false;
            x.align = std::max(align_of(v.type), v.details().alignment);
        } else {
            SymbolIndex symbol = r.unit.symbol_of(a.declared_of(e));
            if (!symbol)
                return refuse("a variable without a symbol");
            x = {.at = b->symbol_address(symbol.index),
                 .align = align_of(v.type)};
        }
        QualifiedType to;
        if (referee_of(v.type, to) && wrapped) {
            x.align = align_of(to);
        } else if (referee_of(v.type, to)) {
            Place held = {.address = x.at,
                          .scalar = Scalar::Ptr,
                          .align = align_of(v.type)};
            x = {.at = b->load(held), .align = align_of(to)};
        }
        return true;
    }
    case SemanticNode::Kind::Indirection: {
        auto indirection_node = n.as<SemanticNode::Kind::Indirection>();
        if (node(indirection_node.operand()).category ==
                ValueCategory::Prvalue &&
            in_memory(node(indirection_node.operand()).type)) {
            /* [conv.rval]: the temporary a base subobject is taken of */
            return materialize(indirection_node.operand(), x);
        }
        Value address = value(indirection_node.operand());
        if (!address)
            return false;
        x = {.at = address, .align = align_of(n.type)};
        return true;
    }
    case SemanticNode::Kind::ExceptionObject:
        /* [except.handle]/10; a pointer is what __cxa_begin_catch gave
           itself ([abi:eh-2.5.1]) */
        if (!caught)
            return refuse("an exception object outside a handler");
        x = {.at = caught, .align = align_of(n.type)};
        if (record(n.type).kind == Type::Kind::Pointer) {
            x = {.at = b->slot(8, 8), .align = 8};
            b->store({.address = x.at, .scalar = Scalar::Ptr, .align = 8},
                     caught);
        }
        return true;
    case SemanticNode::Kind::StringLiteral:
    case SemanticNode::Kind::PredefinedName: {
        uint32_t symbol = r.unit.string_of(index);
        x = {.at = b->symbol_address(symbol),
             .align = align_of(record(n.type).operand)};
        return true;
    }
    case SemanticNode::Kind::DefaultArgument: {
        auto default_argument_node =
            n.as<SemanticNode::Kind::DefaultArgument>();
        CallSite site(*this, n);
        return address_of(default_argument_node.initializer(), x);
    }
    case SemanticNode::Kind::ComplexPart: {
        auto complex_part_node = n.as<SemanticNode::Kind::ComplexPart>();
        if (n.op > 1 || !complex(node(complex_part_node.operand()).type))
            return refuse("a part of this complex");
        if (!address_of(complex_part_node.operand(), x))
            return false;
        uint64_t at = n.op * a.size_of_type(n.type);
        x = {.at = b->offset(x.at, static_cast<int64_t>(at)),
             .align = align_at(x.align, at)};
        return true;
    }
    case SemanticNode::Kind::Member:
        return member(n, x);
    case SemanticNode::Kind::MemberPointerAccess: {
        auto member_pointer_access_node =
            n.as<SemanticNode::Kind::MemberPointerAccess>();
        /* [expr.mptr.oper]: the object's address moved by the offset */
        if (record(n.type).kind == Type::Kind::Function)
            return refuse("a call through a pointer to member function");
        Value object = value(member_pointer_access_node.object());
        if (!object)
            return false;
        Value offset = value(member_pointer_access_node.pointer());
        if (!offset)
            return false;
        /* (Microsoft's offset is four bytes) */
        Scalar held = Scalar::I64;
        if (scalar_of(node(member_pointer_access_node.pointer()).type, held) &&
            held == Scalar::I32)
            offset = b->convert(offset, Scalar::I32, Scalar::I64);
        x = {.at = b->offset(object, offset), .align = align_of(n.type)};
        return true;
    }
    case SemanticNode::Kind::CompoundLiteral: {
        auto compound_literal_node =
            n.as<SemanticNode::Kind::CompoundLiteral>();
        /* [expr.type.conv]: the object of a braced list */
        size_t listed = static_literals.size();
        for (size_t i = 0; i < static_literals.size() && static_context; i++)
            if (static_literals[i] == index) {
                listed = i;
                break;
            }
        if (listed != static_literals.size()) {
            /* [class.temporary]/6: it lives as the static does */
            const StaticGuard &g = *static_context;
            static_literals[listed] = {};
            uint32_t destroyer = 0;
            Value at = next_static_temporary(destroyer, index, true);
            if (!at)
                return false;
            x = {.at = at, .align = align_of(n.type)};
            if (!initialize(x, n.type, compound_literal_node.initializer()))
                return false;
            if (destroyer) {
                if (!g.atexit || !g.dso_handle)
                    return refuse(
                        "a static's destructor without a registration");
                register_destructor(g, destroyer,
                                    b->integer(vir::Type::Ptr, 0));
            }
            return true;
        }
        bool extended = take_extended(index);
        if (!extended && !can_destroy_temporary(n.type))
            return refuse("a temporary with a destructor");
        x = temporary_object(n.type);
        if (!initialize(x, n.type, compound_literal_node.initializer()))
            return false;
        auto mark = cleanups.size();
        temporary_made(n.type, x.at);
        if ((extended ||
             (extend_arrays && record(n.type).kind == Type::Kind::Array)) &&
            cleanups.size() > mark)
            cleanups.back().extended = true;
        return true;
    }
    case SemanticNode::Kind::Conditional: {
        auto conditional_node = n.as<SemanticNode::Kind::Conditional>();
        Counted conditionally(branches);
        if (n.category == ValueCategory::Prvalue)
            return materialize(index, x);
        /* [expr.cond]/4: the object either operand names */
        Place held = {
            .address = b->slot(8, 8), .scalar = Scalar::Ptr, .align = 8};
        if (!conditional_node.when_true()) {
            /* [ext:gnu_conditional_omitted] the first operand's object,
               its address taken once, when its value is nonzero */
            Scalar s = Scalar::I64;
            if (!scalar_of(n.type, s))
                return refuse("a conditional without a second operand");
            Address first, second;
            if (!address_of(conditional_node.omitted_operand(), first))
                return false;
            b->store(held, first.at);
            Label otherwise = b->label(), done = b->label();
            Value tested =
                b->load({.address = first.at,
                         .scalar = s,
                         .align = first.align,
                         .is_volatile = n.type.cv().has(cv_volatile)});
            b->branch_if(truth(tested, s), done, otherwise);
            b->place(otherwise);
            if (!address_of(conditional_node.when_false(), second))
                return false;
            b->store(held, second.at);
            b->place(done);
            x = {.at = b->load(held),
                 .align = std::min(first.align, second.align)};
            return true;
        }
        Label then = b->label(), otherwise = b->label(), done = b->label();
        if (!condition(conditional_node.condition(), then, otherwise))
            return false;
        b->place(then);
        Address one, two;
        if (!address_of(conditional_node.when_true(), one))
            return false;
        b->store(held, one.at);
        b->branch(done);
        b->place(otherwise);
        if (!address_of(conditional_node.when_false(), two))
            return false;
        b->store(held, two.at);
        b->place(done);
        uint32_t align = one.align;
        common::keep_min(align, two.align);
        x = {.at = b->load(held), .align = align};
        return true;
    }
    case SemanticNode::Kind::Subscript:
        if (bool_vector(
                node(n.as<SemanticNode::Kind::Subscript>().base()).type))
            return refuse("an assignment to a lane of a boolean vector");
        return subscript(n, x);
    case SemanticNode::Kind::Comma:
        if (!discard(n.as<SemanticNode::Kind::Comma>().left()))
            return false;
        return address_of(n.as<SemanticNode::Kind::Comma>().right(), x);
    case SemanticNode::Kind::Call: {
        /* a prvalue's temporary ([class.temporary]/2; a scalar's where a
           reference binds to it, [dcl.init.ref]/5.3) */
        if (n.category == ValueCategory::Prvalue) {
            if (in_memory(n.type))
                return materialize(index, x);
            Value at = reference(index);
            if (!at)
                return false;
            x = {.at = at, .align = align_of(n.type)};
            return true;
        }
        /* a call of a function returning a reference */
        Value v = call(n);
        if (!v)
            return false;
        x = {.at = v, .align = align_of(n.type)};
        return true;
    }
    case SemanticNode::Kind::Assignment:
    case SemanticNode::Kind::Increment: {
        Place p;
        if (!place(index, p))
            return false;
        x = {.at = p.address, .align = p.align};
        return true;
    }
    default:
        /* a class prvalue whose address is taken (a member call's object):
           its temporary, [class.temporary]/2 */
        if (n.category == ValueCategory::Prvalue && in_memory(n.type))
            return materialize(index, x);
        /* a scalar prvalue a cast to a reference names
           ([expr.static.cast]/4) */
        if (Scalar held = Scalar::I64;
            n.category == ValueCategory::Prvalue && scalar_of(n.type, held)) {
            Value at = reference(index);
            if (!at)
                return false;
            x = {.at = at, .align = align_of(n.type)};
            return true;
        }
        return refuse(semantic_kind_name(n.kind));
    }
}

bool Emitter::member(const SemanticNode &n, Address &x)
{
    auto member_node = n.as<SemanticNode::Kind::Member>();
    const Entity &m = a.entity_table[n.declared_b()];
    if (m.bit_field && !bits_wanted)
        return refuse("a bit-field");
    bits_wanted = false;
    Address object;
    if (node(member_node.object()).category == ValueCategory::Prvalue) {
        if (!materialize(member_node.object(), object))
            return false;
    } else if (!address_of(member_node.object(), object)) {
        return false;
    }
    /* [class.mem]/19: the member's offset in its class */
    x = {.at = b->offset(object.at, static_cast<int64_t>(m.details().offset)),
         .align = align_at(object.align, m.details().offset)};
    QualifiedType to;
    if (referee_of(m.type, to)) {
        /* (a reference member being initialized is the pointer itself) */
        if (referee_of(n.type, to))
            return true;
        /* [expr.ref]/6.1: a reference member is the object it refers to */
        Place held = {.address = x.at, .scalar = Scalar::Ptr, .align = x.align};
        x = {.at = b->load(held), .align = align_of(to)};
    }
    return true;
}

/* E2's value; of an __int128, its low word (an address has 64 bits) */
Value Emitter::subscript_index(SemanticIndex node_index)
{
    if (!is_int128(wide_kind(node(node_index).type)))
        return value(node_index);
    Address x;
    if (!wide_operand(node_index, x))
        return {};
    return word_at(x, 0);
}

bool Emitter::subscript(const SemanticNode &n, Address &x)
{
    auto subscript_node = n.as<SemanticNode::Kind::Subscript>();
    /* [expr.sub]/2: E1[E2] is *((E1)+(E2)) */
    Scalar index = Scalar::I64;
    Wide wide_index = wide_kind(node(subscript_node.index()).type);
    if (is_int128(wide_index)) {
        index = Scalar::U64;
        if (wide_index == Wide::Signed128)
            index = Scalar::I64;
    } else if (!scalar_of(node(subscript_node.index()).type, index)) {
        return refuse("a subscript that is not an integer");
    }
    if (vector(node(subscript_node.base()).type)) {
        /* [ext:gnu_vector_size] a lane of the vector object */
        Address object;
        if (node(subscript_node.base()).category == ValueCategory::Prvalue) {
            if (!materialize(subscript_node.base(), object))
                return false;
        } else if (!address_of(subscript_node.base(), object)) {
            return false;
        }
        Value i = subscript_index(subscript_node.index());
        if (!i)
            return false;
        Scalar wide = Scalar::U64;
        if (::codegen::gen::scalar_is_signed(index))
            wide = Scalar::I64;
        uint64_t lane = a.size_of_type(n.type);
        Value bytes =
            b->binary(::codegen::gen::Binary::Mul, b->convert(i, index, wide),
                      b->integer(vir::Type::I64, static_cast<int64_t>(lane)),
                      false, false);
        x = {.at = b->offset(object.at, bytes),
             .align = align_at(object.align, lane)};
        return true;
    }
    Value p = value(subscript_node.base());
    if (!p)
        return false;
    Value i = subscript_index(subscript_node.index());
    if (!i)
        return false;
    Value at = advance(p, node(subscript_node.base()).type, i, index, false);
    if (!at)
        return false;
    x = {.at = at, .align = align_of(n.type)};
    return true;
}

Value Emitter::advance(Value p, QualifiedType t, Value count,
                       Scalar count_scalar, bool subtract)
{
    const Type &k = record(t);
    if (k.kind != Type::Kind::Pointer)
        return refused("arithmetic on what is not a pointer");
    uint64_t size = a.size_of_type(k.operand);
    Value bytes;
    if (a.has_variable_bound(k.operand))
        bytes = bytes_of(k.operand);
    if (!size && !bytes)
        return refused("arithmetic on a pointer to an incomplete type");
    Scalar wide = Scalar::U64;
    if (::codegen::gen::scalar_is_signed(count_scalar))
        wide = Scalar::I64;
    Value n = b->convert(count, count_scalar, wide);
    if (subtract)
        n = b->negate(n);
    if (!bytes && size != 1)
        bytes = b->integer(vir::Type::I64, static_cast<int64_t>(size));
    if (bytes)
        n = b->binary(::codegen::gen::Binary::Mul, n, bytes, true, false);
    return b->offset(p, n);
}

} // namespace cplusplus::codegen::virbuild
