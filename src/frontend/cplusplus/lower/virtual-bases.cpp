/* virtual-bases.cpp: virtual bases, this adjustments, thunks, deleting destructors, structor variants (lower-internal.h) */
#include <array>
#include "lower-internal.h"

namespace cplusplus::lowering
{

uint32_t CLowering::virtual_base_address(uint32_t p, uint32_t again,
                                         EntityIndex k, EntityIndex v,
                                         cc::AstQualifiedType t)
{
    uint32_t index = vtable_layout.vbase_offset_index(k, v);
    if (!index)
        return fail("a virtual base without a vbase offset", 0);
    /* the vbase offset: ((ptrdiff_t *)*(char **)p)[-index] */
    return table_adjusted(p, again, -static_cast<int64_t>(index), t);
}

/* &((char *)again)[((ptrdiff_t *)*(char **)p)[index]] as a t: p (and
   again, a second copy of it) moved by an offset in its virtual table */
uint32_t CLowering::table_adjusted(uint32_t p, uint32_t again, int64_t index,
                                   cc::AstQualifiedType t)
{
    cc::AstQualifiedType byte = cc::ast_builder_type_basic(cc::AstTypeChar);
    cc::AstQualifiedType bytes = pointer_to(byte);
    cc::AstQualifiedType ptrdiff = cc::ast_builder_type_ptrdiff(c);
    if (!p || !again)
        return 0;
    uint32_t table = dereference(
        cast(p, pointer_to(bytes), cc::AstCastPointerToPointer), bytes);
    uint32_t offset = make(
        cc::AstNodeIndex, ptrdiff,
        cast(table, pointer_to(ptrdiff), cc::AstCastPointerToPointer),
        cc::ast_builder_integer(
            c, ptrdiff, static_cast<int64_t>(static_cast<uint64_t>(index))),
        0, 0, cc::AstNodeFlagLvalue);
    uint32_t at = make(cc::AstNodeIndex, byte,
                       cast(again, bytes, cc::AstCastPointerToPointer), offset,
                       0, 0, cc::AstNodeFlagLvalue);
    return cast(make(cc::AstNodeAddress, bytes, at, 0, 0, 0, 0), t,
                cc::AstCastPointerToPointer);
}

bool CLowering::at_this(SemanticIndex n) const
{
    for (;;) {
        const SemanticNode &x = node(n);
        if (x.kind == SemanticNode::Kind::Entity)
            return structor_this && x.entity_a() == structor_this;
        if (x.kind == SemanticNode::Kind::Address ||
            x.kind == SemanticNode::Kind::Indirection ||
            (x.kind == SemanticNode::Kind::Conversion &&
             x.conversion() == ConversionKind::LvalueToRvalue))
            n = x.children()[0];
        else
            return false;
    }
}

EntityIndex CLowering::base_subobject_of(SemanticIndex n) const
{
    const SemanticNode &x = node(n);
    if (x.kind == SemanticNode::Kind::Member &&
        analysis.entity_table[x.entity_b()].base_subobject &&
        at_this(x.as<SemanticNode::Kind::Member>().object()))
        return x.entity_b();
    if (x.kind != SemanticNode::Kind::Indirection)
        return 0;
    const SemanticNode &p =
        node(x.as<SemanticNode::Kind::Indirection>().operand());
    if (p.kind == SemanticNode::Kind::Conversion &&
        p.conversion() == ConversionKind::DerivedToBase &&
        at_this(p.as<SemanticNode::Kind::Conversion>().operand()))
        return p.entity_b();
    return 0;
}

/* [abi:vtable-ctor-vtt]: a virtual base's is one of the virtual VTTs,
   which only the complete object variants pass */
bool CLowering::base_sub_vtt(EntityIndex k, EntityIndex b,
                             uint32_t &index) const
{
    const Entity &base = analysis.entity_table[b];
    EntityIndex of = record(base.type).entity;
    index = UINT32_MAX;
    if (!analysis.entity_table[of].details().virtual_base_count)
        return true;
    uint64_t offset = base.details().offset;
    if (base.virtual_base)
        offset = vtable_layout.virtual_base_offset(k, of);
    else if (base.enclosing != k)
        return true;
    index = vtable_layout.sub_vtt_index(k, of, offset);
    return index != UINT32_MAX;
}

uint32_t CLowering::vtt_group_index(EntityIndex k, uint32_t group) const
{
    VttLayout layout;
    vtable_layout.vtt_of(k, layout);
    for (uint32_t i = 0; i < layout.entries.size(); i++)
        if (!layout.entries[i].table && layout.entries[i].group == group)
            return i;
    return UINT32_MAX;
}

/* [abi:vtable-ctor-vtt]: the base object constructor or destructor of a
   base with virtual bases takes its sub-VTT: in the base object variant
   the VTT this one was given plus the sub-VTT's index, in the complete
   object one an element of the class's own VTT */
uint32_t CLowering::vtt_argument(EntityIndex b, TokenIndex at)
{
    if (!structor_variant)
        return 0;
    uint32_t index = UINT32_MAX;
    if (!base_sub_vtt(structor_class, b, index))
        return fail("a base without a sub-VTT", at);
    if (index == UINT32_MAX)
        return 0;
    cc::AstQualifiedType vpp =
        pointer_to(cc::ast_builder_type_pointer(c, void_type));
    if (structor_variant == 2) {
        uint32_t p = c_variable(c, vtt_parameter, vpp);
        uint32_t element =
            make(cc::AstNodeIndex, pointer_to(void_type), p,
                 to_ptrdiff(cc::ast_builder_integer(
                     c, cc::ast_builder_type_basic(cc::AstTypeInt), index)),
                 0, 0, cc::AstNodeFlagLvalue);
        return address_of(element, vpp);
    }
    uint32_t s = vtt(structor_class, at);
    if (!s)
        return 0;
    VttLayout layout;
    vtable_layout.vtt_of(structor_class, layout);
    cc::AstQualifiedType array = cc::ast_builder_type_array(
        c, pointer_to(void_type), layout.entries.size(), true);
    return element_address(s, array, index);
}

/* the VTT argument of the construction or destruction of the object at n,
   0 if it takes none: a base subobject's sub-VTT; [class.base.init]/6 in a
   base object constructor, *this itself (a delegation) takes the VTT this
   one was given, so that no virtual base is constructed again */
uint32_t CLowering::subobject_vtt(SemanticIndex n, TokenIndex at)
{
    if (EntityIndex b = base_subobject_of(n))
        return vtt_argument(b, at);
    if (structor_variant != 2 ||
        node(n).kind != SemanticNode::Kind::Indirection || !at_this(n))
        return 0;
    return c_variable(c, vtt_parameter,
                      pointer_to(cc::ast_builder_type_pointer(c, void_type)));
}

cc::AstQualifiedType CLowering::structor_type(EntityIndex e, TokenIndex at)
{
    const Entity &x = analysis.entity_table[e];
    const struct Type &f = record(x.type);
    OwnedArray<cc::AstQualifiedType> parameters;
    parameters.append(
        pointer_to(type(analysis.entity_table[x.enclosing].type, at)));
    parameters.append(pointer_to(cc::ast_builder_type_pointer(c, void_type)));
    CheckedSpan<const QualifiedType> p =
        analysis.type_table.parameters(x.type.unqualified());
    for (uint32_t i = 0; i < f.parameter_count; i++)
        parameters.append(parameter_type(p[i], at));
    return cc::ast_builder_type_function(c, type(f.operand, at),
                                         parameters.data(),
                                         f.parameter_count + 2, f.variadic);
}

/*
 * [class.cdtor]/4, [abi:vtable-ctor]: the virtual table pointers of the
 * class n.b stored in the object at n.a.  In a base object constructor or
 * destructor of a class with virtual bases, a pointer the VTT has an
 * entry for (the primary one first, so that the vbase offsets the others
 * are found with are the construction table's) is stored from the VTT it
 * was given, and one in a virtual base is found through its vbase offset;
 * otherwise each is the address point of the class's own table at its
 * subobject's offset.
 */
uint32_t CLowering::vtable_pointer_stores(const SemanticNode &n)
{
    EntityIndex k = n.entity_b();
    Optional<const DynamicClass &> d = analysis.dynamic_of(k);
    cc::AstQualifiedType vp = pointer_to(void_type);
    cc::AstQualifiedType vpp = pointer_to(vp);
    cc::AstQualifiedType vppp = pointer_to(vpp);
    bool from_vtt = structor_variant == 2 && k == structor_class &&
                    analysis.entity_table[k].details().virtual_base_count;
    uint32_t stores = 0;
    for (uint32_t g = 0; g < d->group_count; g++) {
        const VtableGroup &group = analysis.vtable_groups[d->first_group + g];
        uint32_t point = 0, index = UINT32_MAX;
        if (from_vtt)
            index = vtt_group_index(k, g);
        if (index != UINT32_MAX) {
            uint32_t p = c_variable(c, vtt_parameter, vpp);
            point =
                make(cc::AstNodeIndex, vp, p,
                     to_ptrdiff(cc::ast_builder_integer(
                         c, cc::ast_builder_type_basic(cc::AstTypeInt), index)),
                     0, 0, cc::AstNodeFlagLvalue);
            point = cast(point, vpp, cc::AstCastPointerToPointer);
        } else {
            point = address_point(k, g, n.at);
        }
        uint32_t where = 0;
        if (from_vtt && group.in_virtual_base) {
            where = virtual_base_address(
                expression(
                    n.as<SemanticNode::Kind::VtablePointerStore>().object()),
                expression(
                    n.as<SemanticNode::Kind::VtablePointerStore>().object()),
                k, group.in_virtual_base, vppp);
            if (where && group.offset_in_virtual)
                where = offset_pointer(
                    where, static_cast<int64_t>(group.offset_in_virtual), vppp);
        } else {
            uint32_t self = expression(
                n.as<SemanticNode::Kind::VtablePointerStore>().object());
            if (!self)
                return 0;
            where = cast(self, vppp, cc::AstCastPointerToPointer);
            if (group.offset)
                where = offset_pointer(self, static_cast<int64_t>(group.offset),
                                       vppp);
        }
        if (!where || !point)
            return 0;
        uint32_t slot = dereference(where, vpp);
        uint32_t store = assign(vpp, slot, point);
        if (stores)
            store = comma(vpp, stores, store);
        stores = store;
    }
    /* a primary virtual base's pointer, where another base claimed the
       virtual base in the object being constructed */
    uint32_t shared = UINT32_MAX;
    if (from_vtt)
        shared = vtable_layout.primary_virtual_vtt_index(k);
    if (shared != UINT32_MAX) {
        uint32_t entry =
            make(cc::AstNodeIndex, vp, c_variable(c, vtt_parameter, vpp),
                 to_ptrdiff(cc::ast_builder_integer(
                     c, cc::ast_builder_type_basic(cc::AstTypeInt), shared)),
                 0, 0, cc::AstNodeFlagLvalue);
        SemanticIndex object =
            n.as<SemanticNode::Kind::VtablePointerStore>().object();
        uint32_t where =
            virtual_base_address(expression(object), expression(object), k,
                                 vtable_layout.primary_virtual_class(k), vppp);
        if (!where || !entry)
            return 0;
        uint32_t store = assign(vpp, dereference(where, vpp),
                                cast(entry, vpp, cc::AstCastPointerToPointer));
        if (stores)
            store = comma(vpp, stores, store);
        stores = store;
    }
    return stores;
}

/* [conv.ptr]/3, [expr.static.cast]/11: "The null pointer value is
   converted to the null pointer value of the destination type": p ? p +
   offset : 0, p read twice; an object's address (never null, e.g. to an
   empty base the layout moved, [abi:class-types] II) without the check.
   The non-virtual base conversions n's operand is made of add their
   offsets to the one check */
uint32_t CLowering::null_checked_offset(const SemanticNode &n, int64_t offset,
                                        cc::AstQualifiedType t)
{
    SemanticIndex operand = n.as<SemanticNode::Kind::Conversion>().operand();
    for (;;) {
        const SemanticNode &x = node(operand);
        if (x.kind != SemanticNode::Kind::Conversion)
            break;
        auto k = x.conversion();
        auto by = static_cast<int64_t>(
            analysis.entity_table[x.entity_b()].details().offset);
        if (k == ConversionKind::BaseToDerived)
            by = -by;
        else if (k != ConversionKind::DerivedToBase ||
                 analysis.entity_table[x.entity_b()].virtual_base)
            break;
        offset += by;
        operand = x.as<SemanticNode::Kind::Conversion>().operand();
    }
    if (node(operand).kind == SemanticNode::Kind::Address) {
        uint32_t p = expression(operand);
        if (!p)
            return 0;
        return offset_pointer(p, offset, t);
    }
    /* (e.g. a pointer to the virtual base it is in, read from the virtual
       table, is held in a temporary) */
    Reread r;
    uint32_t p =
        read_first(operand, r, "a pointer to a base at a nonzero offset");
    if (!p)
        return 0;
    uint32_t again = read_again(r);
    uint32_t null = cast(cc::ast_builder_integer(
                             c, cc::ast_builder_type_basic(cc::AstTypeInt), 0),
                         t, cc::AstCastNullPointer);
    return make(cc::AstNodeConditional, ast_unqualified_type(t), truth(p),
                offset_pointer(again, offset, t), null, 0, 0);
}

uint32_t CLowering::offset_pointer(uint32_t p, int64_t offset,
                                   cc::AstQualifiedType t)
{
    cc::AstQualifiedType byte = cc::ast_builder_type_basic(cc::AstTypeChar);
    cc::AstQualifiedType bytes = pointer_to(byte);
    uint32_t by = cc::ast_builder_integer(
        c, cc::ast_builder_type_ptrdiff(c),
        static_cast<int64_t>(static_cast<uint64_t>(offset)));
    uint32_t at = make(cc::AstNodeIndex, byte,
                       cast(p, bytes, cc::AstCastPointerToPointer), by, 0, 0,
                       cc::AstNodeFlagLvalue);
    return cast(make(cc::AstNodeAddress, bytes, at, 0, 0, 0, 0), t,
                cc::AstCastPointerToPointer);
}

/*
 * [abi:mangling-special-thunks]: a thunk of f.  A non-virtual one "adjusts
 * the this pointer by a constant offset" and calls f, named _ZThn <offset>
 * _ <f's encoding>; a virtual one adjusts it by the vcall offset its
 * virtual table has ([abi:vtable-components]: "the vcall offset ... is
 * used to adjust this"), named _ZTv 0 _ n<vcall offset's offset> _ <f's
 * encoding>; a destructor's for its complete object (D1) or deleting (D0)
 * variant.  It is defined where f is (with f's linkage), declared
 * elsewhere.
 */
uint32_t CLowering::thunk(EntityIndex f, int64_t adjustment, TokenIndex at,
                          int64_t vcall, int variant)
{
    for (const ThunkRecord &t : thunks)
        if (t.f == f && t.adjustment == adjustment && t.vcall == vcall &&
            t.variant == variant)
            return t.symbol;
    OwnedBuffer name;
    if (!itanium_thunk_name(analysis, tokens.pp, f, variant, adjustment, vcall,
                            name.get()))
        return fail("a thunk whose function's symbol is not mangled", at);
    /* f's linkage, as symbol() gives it */
    int storage = cc::AstStorageNone;
    uint32_t flags = cc::AstSymbolFlagGlobal;
    symbol_linkage(f, storage, flags);
    uint32_t s = cc::ast_builder_symbol(c, cc::AstSymbolFunction, name.data(),
                                        name.size(), entity_type(f, at),
                                        storage, flags, 0);
    symbol_visibility(f, s);
    cc::ast_builder_toplevel(c, s);
    ThunkRecord r;
    r.f = f;
    r.adjustment = adjustment;
    r.vcall = vcall;
    r.variant = variant;
    r.symbol = s;
    thunks.append(r);
    return s;
}

/* where virtual function f is defined: its thunks, one per adjustment
   its class's virtual table group has for it (a destructor's slot pair
   two, D1's and D0's) */
bool CLowering::thunk_definitions(EntityIndex f, TokenIndex at)
{
    const Entity &x = analysis.entity_table[f];
    Optional<const DynamicClass &> d = analysis.dynamic_of(x.enclosing);
    if (!d)
        return true;
    for (uint32_t g = 0; g < d->group_count; g++) {
        /* a copy: thunk() and the definitions below do not touch the
           analysis, but keep no reference across them */
        const VtableGroup group = analysis.vtable_groups[d->first_group + g];
        for (uint32_t i = 0; i < group.slot_count; i++) {
            uint32_t slot = group.first_slot + i;
            int64_t adjustment = analysis.vtable_adjustments[slot];
            int64_t vcall = vtable_layout.vcall_offset_offset(group, i);
            if (analysis.vtable_slots[slot] != f || (!adjustment && !vcall))
                continue;
            int variant = 2;
            if (x.special == Entity::SpecialMember::Destructor) {
                variant = 1;
                if (i && analysis.vtable_slots[slot - 1] == f)
                    variant = 0;
            }
            if (!variant && !deleting_destructor(f, at, false))
                return false;
            uint32_t s = thunk(f, adjustment, at, vcall, variant);
            if (!s)
                return false;
            ThunkRecord r;
            bool done = false;
            for (ThunkRecord &t : thunks)
                if (t.symbol == s) {
                    done = t.defined;
                    t.defined = true;
                    r = t;
                }
            if (!done && !thunk_body(r, at))
                return false;
        }
    }
    return true;
}

/* the thunk's definition: return f(adjusted this, arguments...), this
   adjusted by ((char *)this + adjustment) and then by the vcall offset
   *(ptrdiff_t *)(*(char **)this + vcall) */
bool CLowering::thunk_body(const ThunkRecord &r, TokenIndex at)
{
    EntityIndex f = r.f;
    const Entity &x = analysis.entity_table[f];
    const struct Type &ft = record(x.type);
    if (ft.variadic)
        return fail("a thunk of a variadic function", at);
    if (direct_only()) {
        /* the direct builder alone: no C body, only the symbol of the
           function it calls */
        uint32_t callee = 0;
        if (x.special == Entity::SpecialMember::Destructor && r.variant == 1)
            callee = special_callee(f, at);
        else
            callee = symbol(f, at, r.variant);
        if (!callee)
            return false;
        cc::ast_builder_symbol_flags_add(c, callee, cc::AstSymbolFlagUsed);
        cc::ast_builder_symbol_body(c, r.symbol, block());
        cc::ast_builder_symbol_flags_add(c, r.symbol, cc::AstSymbolFlagDefined);
        return direct_function(
            f, r.symbol, at, 0,
            {.kind = codegen::Synthesis::Kind::Thunk,
             .returns_this = x.special == Entity::SpecialMember::Destructor &&
                             r.variant != 0,
             .adjustment = r.adjustment,
             .vcall = r.vcall,
             .target = callee});
    }
    cc::AstQualifiedType function = entity_type(f, at);
    CheckedSpan<const QualifiedType> types =
        analysis.type_table.parameters(x.type.unqualified());
    OwnedArray<cc::AstQualifiedType> parameter_types;
    parameter_types.append(pointer_to(
        type(QualifiedType::make(
                 analysis.entity_table[x.enclosing].type.unqualified(),
                 object_cv(x.member_cv)),
             at)));
    for (uint32_t k = 0; k < ft.parameter_count; k++)
        parameter_types.append(parameter_type(types[k], at));
    uint32_t count = ft.parameter_count + 1;
    OwnedArray<uint32_t> forwarded, arguments;
    for (uint32_t k = 0; k < count; k++) {
        cc::AstQualifiedType t = parameter_types[k];
        uint32_t p = c_local(c, t);
        cc::ast_builder_symbol_flags_add(c, p, cc::AstSymbolFlagParameter);
        forwarded.append(p);
        auto read = [&] { return c_variable(c, p, t); };
        uint32_t value = read();
        if (!k && r.adjustment)
            value = offset_pointer(value, r.adjustment, t);
        if (!k && r.vcall)
            /* the vcall offset at r.vcall bytes from the address point */
            value = table_adjusted(
                read(), value,
                r.vcall / static_cast<int64_t>(analysis.pointer_size()), t);
        arguments.append(value);
    }
    uint32_t target = 0;
    if (x.special == Entity::SpecialMember::Destructor && r.variant == 1)
        /* the complete object destructor its calls use: D2 where no D1
           is made (special_callee) */
        target = special_callee(f, at);
    else
        target = symbol(f, at, r.variant);
    if (!target)
        return false;
    cc::ast_builder_symbol_flags_add(c, target, cc::AstSymbolFlagUsed);
    uint32_t callee =
        cast(make(cc::AstNodeVariable, function, target, 0, 0, 0, 0),
             pointer_to(function), cc::AstCastFunctionDecay);
    cc::AstQualifiedType result = type(ft.operand, at);
    uint32_t call =
        make(cc::AstNodeCall, result, callee,
             cc::ast_builder_list(c, arguments.data(), count), count, 0, 0);
    uint32_t statement_node = 0;
    if (result_in_memory(analysis, ft.operand)) {
        /* [class.copy.elision]/1, [abi:calls]: the function builds its
           result where the thunk's caller wants it */
        uint32_t into = store(result, ft.operand, result_node(result), call);
        if (!into)
            return false;
        std::array<uint32_t, 2> held = {
            c_statement(c, into),
            cc::ast_builder_node(c, cc::AstNodeExpression, result,
                                 result_node(result), 0, 0, 0, 0)};
        uint32_t value = statement_expression(result, block(held.data(), 2));
        if (!value)
            return false;
        statement_node = cc::ast_builder_node(c, cc::AstNodeReturn, void_type,
                                              value, 0, 0, 0, 0);
        cc::ast_builder_symbol_flags_add(c, r.symbol,
                                         cc::AstSymbolFlagNoinline);
    } else if (record(ft.operand).kind == Type::Kind::Fundamental &&
               ast_unqualified_type(result) == void_type)
        statement_node = c_statement(c, call);
    else
        statement_node = cc::ast_builder_node(c, cc::AstNodeReturn, void_type,
                                              call, 0, 0, 0, 0);
    uint32_t body = block(&statement_node, 1);
    struct cc::Node &b = cc::ast_builder_ast(c)->nodes[body];
    b.a = cc::ast_builder_list(c, forwarded.data(), count);
    b.aux = static_cast<uint16_t>(count);
    cc::ast_builder_symbol_body(c, r.symbol, body);
    cc::ast_builder_symbol_flags_add(c, r.symbol, cc::AstSymbolFlagDefined);
    return direct_function(
        f, r.symbol, at, 0,
        {.kind = codegen::Synthesis::Kind::Thunk,
         .returns_this =
             x.special == Entity::SpecialMember::Destructor && r.variant != 0,
         .adjustment = r.adjustment,
         .vcall = r.vcall,
         .target = target});
}

/*
 * [abi:mangling-special-ctor-dtor] D0, the deleting destructor of virtual
 * destructor e: its symbol, and
 * when define its definition (where e is defined): D1(this), then the
 * deallocation function of [class.dtor]/12 given this
 * (and the class's size when it takes one, [expr.delete]/11).
 */
bool CLowering::deleting_destructor(EntityIndex e, TokenIndex at, bool define)
{
    const Entity &x = analysis.entity_table[e];
    uint32_t s = symbol(e, at, 0);
    if (!s)
        return false;
    if (!define)
        return true;
    EntityIndex k = x.enclosing;
    Optional<const DynamicClass &> d = analysis.dynamic_of(k);
    if (!d || !d->deallocation) {
        fail("a deleting destructor without a deallocation function", at);
        return false;
    }
    if (direct_only()) {
        /* no C body: the symbols of the destructor and the deallocation
           function, which the direct builder calls */
        uint32_t freeing = symbol(d->deallocation, at);
        uint32_t destroying = special_callee(e, at);
        if (!freeing || !destroying)
            return false;
        cc::ast_builder_symbol_flags_add(c, freeing, cc::AstSymbolFlagUsed);
        cc::ast_builder_symbol_flags_add(c, destroying, cc::AstSymbolFlagUsed);
        cc::ast_builder_symbol_body(c, s, block());
        cc::ast_builder_symbol_flags_add(c, s, cc::AstSymbolFlagDefined);
        return direct_function(
            e, s, at, 0,
            {.kind = codegen::Synthesis::Kind::Deleting,
             .target = destroying,
             .deallocation = freeing,
             .sized = d->deallocation_sized,
             .size = analysis.entity_table[k].details().size});
    }
    cc::AstQualifiedType self =
        pointer_to(type(analysis.entity_table[k].type, at));
    uint32_t p = c_local(c, self);
    cc::ast_builder_symbol_flags_add(c, p, cc::AstSymbolFlagParameter);
    auto self_value = [&] { return c_variable(c, p, self); };
    std::array<uint32_t, 2> statements;
    statements[0] = special_call(e, self_value(), {}, at);
    if (!statements[0])
        return false;
    statements[0] = c_statement(c, statements[0]);
    EntityIndex f = d->deallocation;
    uint32_t target = symbol(f, at);
    if (!target)
        return false;
    cc::ast_builder_symbol_flags_add(c, target, cc::AstSymbolFlagUsed);
    cc::AstQualifiedType function = entity_type(f, at);
    CheckedSpan<const QualifiedType> types = analysis.type_table.parameters(
        analysis.entity_table[f].type.unqualified());
    std::array<uint32_t, 2> arguments;
    uint32_t count = 1;
    arguments[0] = cast(self_value(), parameter_type(types[0], at),
                        cc::AstCastPointerToPointer);
    if (d->deallocation_sized) {
        arguments[1] = cc::ast_builder_integer(
            c, ast_unqualified_type(parameter_type(types[1], at)),
            static_cast<int64_t>(analysis.entity_table[k].details().size));
        count = 2;
    }
    uint32_t callee =
        cast(make(cc::AstNodeVariable, function, target, 0, 0, 0, 0),
             pointer_to(function), cc::AstCastFunctionDecay);
    uint32_t call =
        make(cc::AstNodeCall, void_type, callee,
             cc::ast_builder_list(c, arguments.data(), count), count, 0, 0);
    statements[1] = c_statement(c, call);
    uint32_t body = block(statements.data(), 2);
    struct cc::Node &b = cc::ast_builder_ast(c)->nodes[body];
    b.a = cc::ast_builder_list(c, &p, 1);
    b.aux = 1;
    cc::ast_builder_symbol_body(c, s, body);
    cc::ast_builder_symbol_flags_add(c, s, cc::AstSymbolFlagDefined);
    uint32_t destructor = special_callee(e, at);
    if (!destructor)
        return false;
    return direct_function(e, s, at, 0,
                           {.kind = codegen::Synthesis::Kind::Deleting,
                            .target = destructor,
                            .deallocation = target,
                            .sized = d->deallocation_sized,
                            .size = analysis.entity_table[k].details().size});
}

/* the final overrider of virtual function f for the object at the address
   object: (F *)(*(void ***)object)[slot] */
uint32_t CLowering::virtual_function(EntityIndex f, uint32_t object,
                                     TokenIndex at, uint32_t next)
{
    cc::AstQualifiedType vp = pointer_to(void_type);
    cc::AstQualifiedType vpp = pointer_to(vp);
    uint32_t table = dereference(
        cast(object, pointer_to(vpp), cc::AstCastPointerToPointer), vpp);
    uint32_t slot =
        make(cc::AstNodeIndex, vp, table,
             to_ptrdiff(cc::ast_builder_integer(
                 c, cc::ast_builder_type_basic(cc::AstTypeInt),
                 analysis.entity_table[f].details().vtable_slot + next)),
             0, 0, cc::AstNodeFlagLvalue);
    cc::AstQualifiedType ft = entity_type(f, at);
    return cast(slot, pointer_to(ft), cc::AstCastPointerToPointer);
}

/* whether evaluating the lowered expression twice is evaluating it once:
   variables, their addresses, members, casts and reads through them */
bool CLowering::side_effect_free(uint32_t lowered) const
{
    const struct cc::Node &n = cc::ast_builder_ast(c)->nodes[lowered];
    switch (n.op) {
    case cc::AstNodeVariable:
    case cc::AstNodeNumber:
        return true;
    case cc::AstNodeIndex:
    case cc::AstNodeBinary:
        return side_effect_free(n.a) && side_effect_free(n.b);
    case cc::AstNodeAddress:
    case cc::AstNodeDereference:
    case cc::AstNodeCast:
    case cc::AstNodeMember:
        return side_effect_free(n.a);
    default:
        return false;
    }
}

/*
 * The complete object variant of a constructor or destructor of a class
 * with virtual bases.  A constructor's is its body with the virtual bases'
 * initialization; [impl.clang] a destructor's calls the base object
 * destructor with the class's own VTT, then destroys the virtual bases.
 */
bool CLowering::complete_variant(EntityIndex e)
{
    const Entity &x = analysis.entity_table[e];
    const SemanticNode &body = node(x.definition);
    uint32_t complete = symbol(e, body.at, 1);
    if (!complete)
        return false;
    if (x.special != Entity::SpecialMember::Destructor)
        return definition_body(e, complete, 1);
    if (direct_only()) {
        /* no C body: the class's VTT and the base object destructor, which
           the direct builder calls */
        uint32_t table = vtt(x.enclosing, body.at);
        uint32_t base = symbol(e, body.at, 2);
        if (!table || !base)
            return false;
        cc::ast_builder_symbol_flags_add(c, base, cc::AstSymbolFlagUsed);
        cc::ast_builder_symbol_body(c, complete, block());
        cc::ast_builder_symbol_flags_add(c, complete, cc::AstSymbolFlagDefined);
        return direct_function(e, complete, body.at, 3);
    }
    CheckedSpan<const uint32_t> items = analysis.semantics.items(
        body.as<SemanticNode::Kind::FunctionBody>().parameters_first());
    uint32_t self = symbol(entity_index_in(items[0]), body.at);
    if (!self)
        return false;
    cc::ast_builder_symbol_flags_add(c, self, cc::AstSymbolFlagParameter);
    EntityIndex k = x.enclosing;
    uint32_t table = vtt(k, body.at);
    if (!table)
        return false;
    VttLayout layout;
    vtable_layout.vtt_of(k, layout);
    cc::AstQualifiedType array = cc::ast_builder_type_array(
        c, pointer_to(void_type), layout.entries.size(), true);
    cc::AstQualifiedType pointer =
        pointer_to(type(analysis.entity_table[k].type, body.at));
    uint32_t call = special_call(e, c_variable(c, self, pointer), {}, body.at,
                                 element_address(table, array, 0));
    if (!call)
        return false;
    labels.clear();
    live.clear();
    in_function = true;
    structor_variant = 3;
    structor_class = k;
    structor_this = entity_index_in(items[0]);
    std::array<uint32_t, 2> statements = {
        c_statement(c, call),
        statement(body.as<SemanticNode::Kind::FunctionBody>().destructions())};
    in_function = false;
    structor_variant = 0;
    structor_class = 0;
    structor_this = 0;
    if (*failure.what)
        return false;
    uint32_t block_node = block(statements.data(), 2);
    struct cc::Node &b = cc::ast_builder_ast(c)->nodes[block_node];
    b.a = cc::ast_builder_list(c, &self, 1);
    b.aux = 1;
    cc::ast_builder_symbol_body(c, complete, block_node);
    cc::ast_builder_symbol_flags_add(c, complete, cc::AstSymbolFlagDefined);
    return direct_function(e, complete, body.at, 3);
}

bool CLowering::complete_variants()
{
    return worklist.drain_variants(
        [&](EntityIndex e) { return complete_variant(e); });
}

bool CLowering::with_virtual_bases(EntityIndex e) const
{
    return structor_with_virtual_bases(analysis, e);
}

} // namespace cplusplus::lowering
